#include "Cinematic.h"
#include "BannerWind.h"
#include "CinematicLattice.h"
#include "CinematicTrace.h"
#include "AnimGenerators.h"
#include <OgreMesh.h>
#include <OgreSubMesh.h>
#include <OgreHardwareVertexBuffer.h>
#include <cstring>
#include "CinematicLook.h"
#include "HDR/HdrBundledLibrary.h"
#include "HDR/HDREnvironmentManager.h"
#include "RTShaderHelper.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QPainter>
#include "RenderCore/OgreCapture.h"
#include "Core/SceneEvents.h"
#include "Core/ScenePresets.h"
#include "Core/AudioMix.h"
#include <OgreRTShaderSystem.h>
#include <QRandomGenerator>
#include <OgreManualObject.h>
#include <OgreMaterialManager.h>
#include <OgreTechnique.h>
#include <OgrePass.h>
#include <OgreLight.h>
#include <OgreSubEntity.h>
#include "SequenceCLI.h"
#include "CameraObjects.h"
#include "CLIPipeline.h"
#include "Manager.h"
#include "MapBakerCLI.h"
#include "ModelTurntableRenderer.h"
#include "SceneLightsIO.h"
#include <OgreAnimationState.h>
#include <OgreBone.h>
#include <OgreEntity.h>
#include <OgreRoot.h>
#include <OgreSceneManager.h>
#include <OgreSkeletonInstance.h>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QSet>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace Cinematic {
double clipTime(double seconds, double offset, double length, bool loop)
{
    const double local = std::max(0., seconds + offset);
    return loop && length > 0 ? std::fmod(local, length) : std::min(local, length);
}

namespace {
// A JSON number that is a whole value within [lo,hi] (toInt() would turn 2.5 into 0).
bool wholeIn(const QJsonValue &value, int lo, int hi)
{
    const double d=value.toDouble(-1e300);
    return value.isDouble() && d==std::floor(d) && d>=lo && d<=hi;
}

bool parseVolumeBox(const QJsonObject &v, float box[2][3])
{
    for (int side=0;side<2;++side) {
        const auto corner=v[side ? "max" : "min"].toArray();
        if (corner.size()!=3) return false;
        for (int a=0;a<3;++a) {
            if (!corner[a].isDouble() || std::abs(corner[a].toDouble())>10000) return false;
            box[side][a]=float(corner[a].toDouble());
        }
    }
    for (int a=0;a<3;++a)
        if (!(box[1][a]-box[0][a]>1e-4f)) return false;
    return true;
}

bool parseVolumeResolution(const QJsonValue &r, int res[3])
{
    constexpr int hi=RenderCore::VolumeGrid::kMaxResolution;
    if (r.isUndefined()) { res[0]=res[1]=res[2]=32; return true; }
    if (wholeIn(r,2,hi)) { res[0]=res[1]=res[2]=r.toInt(); return true; }
    const auto list=r.toArray();
    if (!r.isArray() || list.size()!=3) return false;
    for (int a=0;a<3;++a) {
        if (!wholeIn(list[a],2,hi)) return false;
        res[a]=list[a].toInt();
    }
    return true;
}
}

// look.traceVolume: a box of procedural fBm density on top of traceDensity.
// Validates every field; fills `grid` when given. Absent = no grid.
QString parseTraceVolume(const QJsonValue &value, RenderCore::VolumeGrid *grid)
{
    if (value.isUndefined()) return {};
    if (!value.isObject()) return "Invalid trace volume";
    const auto v=value.toObject();
    static const QStringList known{"min","max","resolution","density","frequency","octaves","coverage","seed","fadeEdges"};
    for (auto it=v.begin();it!=v.end();++it)
        if (!known.contains(it.key())) return "Unknown trace volume field: "+it.key();
    float box[2][3];
    if (!parseVolumeBox(v,box)) return "Invalid trace volume box";
    int res[3];
    if (!parseVolumeResolution(v["resolution"],res)) return "Invalid trace volume resolution";
    auto number=[&v](const char *key,double fallback,double lo,double hi,double &out) {
        out=v[key].toDouble(fallback);
        return (v[key].isUndefined() || v[key].isDouble()) && out>=lo && out<=hi;
    };
    double density;
    double frequency;
    double coverage;
    double seed;
    if (!number("density",1,0,20,density) || !number("frequency",2,.05,32,frequency)
        || !number("coverage",.4,0,.9,coverage) || !number("seed",1,0,1e9,seed)
        || (v.contains("octaves") && !wholeIn(v["octaves"],1,6))
        || (v.contains("fadeEdges") && !v["fadeEdges"].isBool())) return "Invalid trace volume setting";
    if (!grid) return {};
    for (int a=0;a<3;++a) { grid->min[a]=box[0][a]; grid->max[a]=box[1][a]; }
    grid->nx=res[0]; grid->ny=res[1]; grid->nz=res[2];
    grid->scale=float(density);
    RenderCore::VolumeNoise noise;
    noise.frequency=float(frequency); noise.octaves=v["octaves"].toInt(4); noise.coverage=float(coverage);
    noise.seed=uint32_t(seed); noise.fadeEdges=v["fadeEdges"].toBool(true);
    RenderCore::fillNoise(*grid,noise);
    return {};
}

namespace {
QString validateExpanded(const QJsonObject &scene, const QString &path, bool checkFiles);
}

QString validate(const QJsonObject &scene, const QString &path, bool checkFiles)
{
    if (scene["version"].toInt() != 1) return "Unsupported qmscene version";
    // Groups, shared tracks and presets are authoring shorthands for ordinary keys.
    QJsonObject expanded;
    if (const auto error = QtMesh::expandScene(scene, expanded); !error.isEmpty()) return error;
    return validateExpanded(expanded, path, checkFiles);
}

namespace {
bool orderedFrames(const QJsonValue &value, int &count)
{
    if (value.isUndefined()) return true;
    if (!value.isArray()) return false;
    int last = -1;
    for (const auto &entry : value.toArray()) {
        const int frame = entry.toObject()["frame"].toInt(-1);
        if (frame < last || frame < 0 || frame > 1000000) return false;
        last = frame;
        ++count;
    }
    return count <= 4096;
}

bool rgbArray(const QJsonValue &value, double lo, double hi)
{
    if (value.isUndefined()) return true;
    const auto a = value.toArray();
    if (a.size() != 3) return false;
    for (const auto &v : a) if (!v.isDouble() || v.toDouble() < lo || v.toDouble() > hi) return false;
    return true;
}

QString soundError(const QJsonObject &o, const QString &where, const QString &path, bool checkFiles)
{
    auto files = o["files"].toArray();
    if (o.contains("file")) files.append(o["file"]);
    if (files.isEmpty() || files.size() > 32) return where + ": list 1 to 32 sound files";
    for (const auto &f : files) {
        if (!f.isString() || f.toString().isEmpty()) return where + ": invalid sound file";
        if (checkFiles && !QFileInfo(QFileInfo(path).dir(), f.toString()).isFile())
            return where + ": missing sound " + f.toString();
    }
    const auto range = [&](const char *key, double lo, double hi) {
        return !o.contains(key) || (o[key].isDouble() && o[key].toDouble() >= lo && o[key].toDouble() <= hi);
    };
    if (!range("volume", 0, 4) || !range("volumeJitter", 0, 24) || !range("pitchJitter", 0, 12)
        || !range("reference", 0.01, 1000) || !range("duration", 0, 600) || !range("pitch", 0.25, 4))
        return where + ": invalid volume, jitter, pitch, duration or reference distance";
    return {};
}

QString validateExpanded(const QJsonObject &scene, const QString &path, bool checkFiles)
{
    if (scene.contains("look") && !scene["look"].isObject()) return "Expected scene look settings";
    const auto look = scene["look"].toObject();
    if (!QStringList{"raster","reflections","path"}.contains(look["tracing"].toString("raster"))
        || (look.contains("tracing") && !look["tracing"].isString())) return "Invalid tracing mode";
    if (look.contains("traceBackend") && !QStringList{"auto","cpu","metal","vulkan"}.contains(look["traceBackend"].toString()))
        return "Invalid trace backend";
    if (look.contains("traceDenoise") && !QStringList{"filter","auto","atrous","oidn","off"}.contains(look["traceDenoise"].toString()))
        return "Invalid trace denoiser";
    for (auto key : {"raySamples","rayBounces"}) {
        int limit=QString(key)=="raySamples" ? 256 : 8;
        if (look.contains(key) && (look[key].toInt()<1 || look[key].toInt()>limit)) return "Invalid ray budget";
    }
    if (look.contains("traceScatterSteps") && !wholeIn(look["traceScatterSteps"],1,16))
        return "Invalid scatter steps";
    if (look.contains("traceVolumeBounces") && !wholeIn(look["traceVolumeBounces"],0,8))
        return "Invalid volume bounces";
    if (const auto error=parseTraceVolume(look["traceVolume"],nullptr); !error.isEmpty()) return error;
    const QMap<QString,QPair<double,double>> ranges{
        {"exposure",{-3,3}}, {"warmth",{-1,1}}, {"saturation",{0,2}}, {"bloom",{0,3}},
        {"shadows",{0,1}}, {"occlusion",{0,1}}, {"fog",{0,.3}}, {"traceDensity",{0,1}}, {"aperture",{0,4}},
        {"contrast",{.5,1.5}}, {"bounce",{0,3}}, {"reflections",{0,2}}, {"focus",{0,10000}}, {"shutter",{0,1}}, {"fill",{0,2}}};
    for (auto it=ranges.cbegin();it!=ranges.cend();++it) {
        const auto value=look[it.key()];
        if (!value.isUndefined() && (!value.isDouble() || value.toDouble()<it->first ||
            value.toDouble()>it->second)) return "Invalid look setting: " + it.key();
    }
    if ((look.contains("curve") && !look["curve"].isString()) ||
        !QStringList{"Off","ACES","AgX","Reinhard"}.contains(look["curve"].toString("Off")))
        return "Invalid tone curve";
    if (look.contains("keyDirection")) {
        const auto value=look["keyDirection"].toArray();
        double length=0;
        for (auto v : value) {
            if (!v.isDouble() || std::abs(v.toDouble())>10000) return "Invalid key direction";
            length+=v.toDouble()*v.toDouble();
        }
        if (value.size()!=3 || length<1e-8) return "Invalid key direction";
    }
    if (!rgbArray(look["fogColor"],0,4)) return "Invalid fog color";
    if (look.contains("fogStart") && (look["fogStart"].toDouble(-1)<0 || look["fogStart"].toDouble()>100000))
        return "Invalid fog start";
    for (const auto *key : {"hdr","volumes","linearLight","ambientFill","adaptiveSampling","sampleEmitters","traceNormals"})
        if (look.contains(key) && !look[key].isBool()) return "Expected a boolean look switch";
    const auto lamps=scene["lightTracks"].toArray();
    int directionalLamps=0;
    for (auto track : lamps) if (track.toObject()["type"].toString("directional")=="directional") ++directionalLamps;
    if ((scene.contains("lightTracks") && !scene["lightTracks"].isArray()) || directionalLamps>4 || lamps.size()>12)
        return "Use up to four animated directional lights and twelve in total";
    for (auto track : lamps) {
        const auto lamp=track.toObject();
        const auto type=lamp["type"].toString("directional");
        if (type!="directional" && type!="point") return "A light track is directional or point";
        const auto flicker=lamp["flicker"].toObject();
        if (flicker["amount"].toDouble(0)<0 || flicker["amount"].toDouble()>1 || flicker["rate"].toDouble(8)<=0
            || flicker["rate"].toDouble(8)>60) return "Invalid light flicker";
        const auto keys=lamp["keys"].toArray();
        if (keys.isEmpty()) return "A light requires at least one key";
        if (type=="point") {
            int last=-1;
            for (auto key : keys) {
                const auto k=key.toObject();
                if (k["frame"].toInt(-1)<last || k["frame"].toInt(-1)>1000000) return "Light keys must be ordered";
                last=k["frame"].toInt();
                if (!rgbArray(k["position"],-1e6,1e6) || !rgbArray(k["color"],0,64)
                    || k["range"].toDouble(10)<=0 || k["range"].toDouble(10)>10000) return "Invalid point light key";
            }
            continue;
        }
        int last=-1;
        for (auto key : keys) {
            const auto k=key.toObject();
            const int frame=k["frame"].toInt(-1);
            if (frame<=last || frame>1000000) return "Light keys must be ordered";
            last=frame;
            for (const auto *field : {"direction","color"}) {
                auto values=k[field].toArray();
                if (values.size()!=3) return "Expected three light components";
                for (const auto v : values)
                    if (!v.isDouble() || std::abs(v.toDouble())>32) return "Invalid light key";
            }
            if (k["direction"].toArray()[1].toDouble()<=0) return "Light must be above the scene";
            for (auto v:k["color"].toArray()) if (v.toDouble()<0) return "Negative light intensity";
        }
    }
    const auto env = look["environment"].toString();
    if ((look.contains("environment") && !look["environment"].isString()) ||
        (!env.isEmpty() && !HdrBundledLibrary::catalogFileNames().contains(env)))
        return "Unknown HDR environment: " + env;
    const auto quality = scene["quality"].toString("standard");
    if (quality != "standard" && quality != "fine") return "Expected standard or fine quality";
    if (scene.contains("lights") && !scene["lights"].isObject()) return "Invalid light document";
    if (scene["fps"].toInt(24) < 1 || scene["fps"].toInt(24) > 240) return "Invalid scene rate";
    if (scene["frames"].toInt(120) < 1 || scene["frames"].toInt(120) > 10000) return "Invalid frame count";
    const QSet<QString> effects{"impact","sparks","embers","emberField","magic","fire","dust","smoke","trail","steam","shake"};
    if (scene["events"].toArray().size() > 256) return "Too many effects";
    int fieldParticles = 0;
    for (const auto v : scene["events"].toArray()) {
        const auto e = v.toObject();
        const int frame = e["frame"].toInt(-1);
        // A camera shake has no place in the world; every other effect needs one.
        const bool placed = e["type"] != "shake" || e.contains("position");
        if (!effects.contains(e["type"].toString()) || frame < 0 || frame > 1000000
            || (placed && e["position"].toArray().size() != 3))
            return "Invalid effect event";
        if (e["type"] == "emberField") {
            const int count = e.contains("count") ? e["count"].toInt(-1) : 164;
            if (count < 1 || count > 2048 || (fieldParticles += count) > 4096)
                return "Invalid ember field count";
            if (e.contains("fieldSize")) {
                const auto size = e["fieldSize"].toArray();
                if (size.size() != 3) return "Invalid ember field size";
                for (auto axis : size)
                    if (axis.toDouble() < .01 || axis.toDouble() > 10000)
                        return "Invalid ember field size";
            }
        }
        for (auto component : e["position"].toArray())
            if (!component.isDouble() || std::abs(component.toDouble()) > 1e7) return "Invalid effect position";
        if (e["duration"].toDouble(1)<=0 || e["duration"].toDouble(1)>600 || e["strength"].toDouble(1)<0
            || e["strength"].toDouble(1)>10 || e["scale"].toDouble(1)<=0 || e["scale"].toDouble(1)>100
            || !rgbArray(e["color"],0,16)) return "Invalid effect duration, strength, scale or color";
        if (e.contains("material") && (e["type"]!="impact"
            || !QtMesh::impactMaterials().contains(e["material"].toString())))
            return "Impact material must be one of: " + QtMesh::impactMaterials().join(", ");
        if (e.contains("volume") && (!e["volume"].isDouble() || e["volume"].toDouble()<0 || e["volume"].toDouble()>2))
            return "Impact volume must be between 0 and 2";
    }
    QSet<QString> objects, cameras;
    for (auto entry : scene["objects"].toArray()) {
        const auto o = entry.toObject();
        const auto id = o["id"].toString();
        const auto asset = o["asset"].toString();
        if (id.trimmed().isEmpty() || objects.contains(id)) return "Missing or duplicate object ID: " + id;
        if (o.contains("surfaceMode") && !QStringList{"original","albedo","packedPbr","packedPbrNormal"}.contains(o["surfaceMode"].toString()))
            return id + ": invalid surface mode";
        if (o.contains("reflections") && (o["reflections"].toDouble(-1)<0 || o["reflections"].toDouble()>2))
            return id + ": reflections must be between 0 and 2";
        if (o.contains("polish") && (o["polish"].toDouble(-1)<0 || o["polish"].toDouble()>1))
            return id + ": polish must be between 0 and 1";
        for (auto key : {"rayReflection","rayRoughness","scatterDistance"})
            if (o.contains(key) && (o[key].toDouble(-1)<0 || o[key].toDouble()>1)) return id + ": invalid ray material";
        if (o.contains("rayEmission") && (o["rayEmission"].toDouble(-1)<0 || o["rayEmission"].toDouble()>64))
            return id + ": invalid ray emission";
        if (auto error=validateLattice(o); !error.isEmpty()) return id + ": " + error;
        const auto mask=o["latticeMask"].toString();
        if (checkFiles && !mask.isEmpty() && !QFileInfo(QFileInfo(path).dir(),mask).isFile())
            return id + ": missing asset " + mask;
        const auto heightMap = o["heightMap"].toString();
        if (o.contains("displacement") && std::abs(o["displacement"].toDouble(2)) > .1)
            return id + ": displacement must be within 10% of mesh height";
        if (o["displacement"].toDouble()!=0 && heightMap.isEmpty())
            return id + ": displacement requires a height map";
        if (checkFiles && !heightMap.isEmpty() && !QFileInfo(QFileInfo(path).dir(),heightMap).isFile())
            return id + ": missing asset " + heightMap;
        if (o.contains("bannerWind") && (o["bannerWind"].toDouble(-1)<0 || o["bannerWind"].toDouble()>2))
            return id + ": banner wind must be between 0 and 2";
        if (asset.isEmpty() || (checkFiles && !QFileInfo(QFileInfo(path).dir(), asset).isFile()))
            return id + ": missing asset " + asset;
        if (o.contains("parent") && !objects.contains(o["parent"].toString()))
            return id + ": parent must precede the attachment";
        if (o.contains("bone") && !o.contains("parent")) return id + ": missing bone parent";
        if (o.contains("boneFollow") && o["boneFollow"] != "position" && o["boneFollow"] != "full")
            return id + ": boneFollow is position or full";
        for (const auto key : {"position", "rotation", "scale"}) {
            if (!o.contains(key)) continue;
            const auto a = o[key].toArray();
            if (a.size() != 3) return id + ": expected three values for " + key;
            for (auto v : a)
                if (!v.isDouble() || std::abs(v.toDouble()) > 1e7 || (QString(key) == "scale" && v.toDouble() <= 0))
                    return id + ": invalid " + key;
        }
        int previous = -1;
        for (auto key : o["keys"].toArray()) {
            const auto k = key.toObject();
            const int frame = k["frame"].toInt(-1);
            if (frame <= previous || frame > 1000000) return id + ": keyframes must increase";
            for (const auto name : {"position","rotation","scale"}) {
                const auto values = k[name].toArray();
                if (values.size() != 3) return id + ": incomplete transform key";
                for (auto value : values)
                    if (!value.isDouble() || std::abs(value.toDouble()) > 1e7
                        || (QString(name) == "scale" && value.toDouble() <= 0))
                        return id + ": invalid key value";
            }
            previous = frame;
        }
        if (o.contains("headTurns") && !o["headTurns"].isArray()) return id + ": invalid head turns";
        if (o.contains("lookLimit") && (!o["lookLimit"].isDouble() || o["lookLimit"].toDouble()<0
                                        || o["lookLimit"].toDouble()>180))
            return id + ": lookLimit must be between 0 and 180 degrees";
        if (o.contains("breathing") && (o["breathing"].toDouble(-1)<0 || o["breathing"].toDouble()>5))
            return id + ": invalid breathing amplitude";
        previous = -1;
        for (const auto entry : o["headTurns"].toArray()) {
            const auto k = entry.toObject();
            const int frame = k["frame"].toInt(-1);
            if (frame<=previous || frame>1000000) return id + ": head turns must be ordered";
            for (auto field : {"yaw","pitch","roll","twist"})
                if (k.contains(field) && std::abs(k[field].toDouble(181))>180)
                    return id + ": invalid head angle";
            previous = frame;
        }
        int keyCount = 0;
        for (const auto *field : {"materialKeys","visibility","speedKeys","lookAt","clips"})
            if (!orderedFrames(o[field],keyCount)) return id + ": " + field + " must be ordered by frame";
        for (const auto &entry : o["materialKeys"].toArray()) {
            const auto k = entry.toObject();
            if (!rgbArray(k["color"],0,8) || !rgbArray(k["emission"],0,64)
                || (k.contains("opacity") && (k["opacity"].toDouble(-1)<0 || k["opacity"].toDouble()>1)))
                return id + ": invalid material key";
        }
        if (o.contains("speed") && (o["speed"].toDouble(-1)<0 || o["speed"].toDouble()>8))
            return id + ": speed must be between 0 and 8";
        for (const auto &entry : o["speedKeys"].toArray())
            if (entry.toObject()["speed"].toDouble(-1)<0 || entry.toObject()["speed"].toDouble()>8)
                return id + ": invalid speed key";
        for (const auto &entry : o["clips"].toArray()) {
            const auto k = entry.toObject();
            if (k["clip"].toString().isEmpty()) return id + ": a clip sequence entry needs a clip";
            if (k["blend"].toDouble(0)<0 || k["blend"].toDouble()>10 || k["speed"].toDouble(1)<0 || k["speed"].toDouble(1)>8)
                return id + ": invalid clip blend or speed";
        }
        for (const auto &entry : o["lookAt"].toArray()) {
            const auto k = entry.toObject();
            if (k.contains("target") && !objects.contains(k["target"].toString()) && k["target"].toString()!=id)
                return id + ": look-at targets must precede the actor";
            if (!k.contains("target") && !rgbArray(k["position"],-1e6,1e6)) return id + ": a look-at key needs a target or position";
            if (k["weight"].toDouble(1)<0 || k["weight"].toDouble(1)>1) return id + ": look-at weight must be 0 to 1";
        }
        if (o.contains("footsteps")) {
            const auto steps = o["footsteps"].toObject();
            if (auto e = soundError(steps, id + " footsteps", path, checkFiles); !e.isEmpty()) return e;
            for (const auto &bone : steps["bones"].toArray())
                if (!bone.isString() || bone.toString().isEmpty()) return id + ": invalid footstep bone";
        }
        if (o["clipSounds"].toArray().size()>64) return id + ": too many clip sounds";
        for (const auto &entry : o["clipSounds"].toArray()) {
            const auto k = entry.toObject();
            if (k["clip"].toString().isEmpty() || k["time"].toDouble(-1)<0) return id + ": a clip sound needs a clip and a time";
            if (auto e = soundError(k, id + " clip sound", path, checkFiles); !e.isEmpty()) return e;
        }
        objects.insert(id);
    }
    for (auto entry : scene["events"].toArray()) {
        const auto e = entry.toObject();
        if (e.contains("emitter") && !objects.contains(e["emitter"].toString()))
            return "Unknown effect emitter: " + e["emitter"].toString();
        if (e["type"] == "trail" && !e.contains("emitter")) return "A trail requires an emitter";
    }
    for (auto entry : scene["cameras"].toArray()) {
        const auto camera = entry.toObject();
        const auto id = camera["id"].toString();
        if (id.trimmed().isEmpty() || cameras.contains(id)) return "Missing or duplicate camera ID: " + id;
        CameraObjects::Path track;
        CameraObjects::Lens lens;
        lens.fovYDeg = camera["fov"].toDouble(45);
        QString error;
        if (!CameraObjects::parsePath(camera["path"].toString(), &track, &error)
            || !CameraObjects::validateLens(lens, &error)) return id + ": " + error;
        if (camera.contains("track") && !objects.contains(camera["track"].toString()))
            return id + ": unknown tracking target";
        if (camera.contains("focusTarget") && !objects.contains(camera["focusTarget"].toString()))
            return id + ": unknown focus target";
        if (!rgbArray(camera["targetOffset"],-1e4,1e4)) return id + ": invalid target offset";
        const auto shake=camera["shake"].toObject();
        if (shake["amplitude"].toDouble(0)<0 || shake["amplitude"].toDouble()>10 || shake["frequency"].toDouble(1)<=0
            || shake["frequency"].toDouble(1)>30) return id + ": invalid camera shake";
        double lastTime=-1;
        for (const auto &entry : camera["fovKeys"].toArray()) {
            const auto k=entry.toObject();
            if (k["time"].toDouble(-1)<lastTime || k["fov"].toDouble()<5 || k["fov"].toDouble()>150)
                return id + ": field-of-view keys need ascending times and 5 to 150 degrees";
            lastTime=k["time"].toDouble();
        }
        lastTime=-1;
        for (const auto &entry : camera["focusKeys"].toArray()) {
            const auto k=entry.toObject();
            if (k["time"].toDouble(-1)<lastTime || k["distance"].toDouble()<=0 || k["distance"].toDouble()>10000)
                return id + ": focus keys need ascending times and positive distances";
            lastTime=k["time"].toDouble();
        }
        cameras.insert(id);
    }
    int previousCut = -1;
    for (auto entry : scene["cuts"].toArray()) {
        const auto cut = entry.toObject();
        if (!cameras.contains(cut["camera"].toString()) || cut["frame"].toInt(-1) <= previousCut)
            return "Cuts must be ordered and reference an existing camera";
        previousCut = cut["frame"].toInt();
    }
    if (objects.isEmpty() || !cameras.contains(scene["camera"].toString()))
        return "A scene requires objects and a valid active camera";
    for (const auto &entry : scene["sounds"].toArray()) {
        const auto sound = entry.toObject();
        if (sound["frame"].toInt(-1) < 0 || sound["frame"].toInt() > 1000000) return "Invalid sound frame";
        if (sound.contains("emitter") && !objects.contains(sound["emitter"].toString()))
            return "Unknown sound emitter: " + sound["emitter"].toString();
        if (auto e = soundError(sound, "Sound", path, checkFiles); !e.isEmpty()) return e;
    }
    if (scene["sounds"].toArray().size() > 2048) return "Too many scene sounds";
    return {};
}
}

static QString read(const QString &path, QJsonObject &scene, const QString &assetRoot)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return file.errorString();
    QJsonParseError parse;
    scene = QJsonDocument::fromJson(file.readAll(), &parse).object();
    if (parse.error) return parse.errorString();
    return validate(scene,QDir(assetRoot).filePath(QFileInfo(path).fileName()));
}

QString read(const QString &path, QJsonObject &scene)
{
    return read(path,scene,QFileInfo(path).absolutePath());
}

void rebaseAssets(QJsonObject &scene, const QDir &from, const QDir &to)
{
    QJsonArray objects;
    for (auto entry : scene["objects"].toArray()) {
        auto object = entry.toObject();
        for (auto key : assetKeys()) {
            // value(), not operator[]: a non-const lookup inserts a null field.
            const auto asset = object.value(key).toString();
            if (!asset.isEmpty()) object[key] = to.relativeFilePath(from.absoluteFilePath(asset));
        }
        objects.append(object);
    }
    scene["objects"] = objects;
}

QString save(const QString &path, const QJsonObject &scene)
{
    const auto error = validate(scene, path);
    if (!error.isEmpty()) return error;
    QSaveFile file(path);
    const auto bytes = QJsonDocument(scene).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return file.errorString();
    return {};
}

namespace {
class CancelWatchdog {
    std::atomic<bool> done{false};
    std::thread thread;
public:
    explicit CancelWatchdog(const QString &marker) {
        if (marker.isEmpty()) return;
        thread = std::thread([this, marker] {
            while (!done) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                if (!QFileInfo::exists(marker)) continue;
                for (int i = 0; i < 40 && !done; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(250));
                if (done) return;
                std::fputs("Cancelled (renderer did not return within 10 s)\n", stderr);
                std::_Exit(130);
            }
        });
    }
    ~CancelWatchdog() { done = true; if (thread.joinable()) thread.join(); }
    CancelWatchdog(const CancelWatchdog &) = delete;
    CancelWatchdog &operator=(const CancelWatchdog &) = delete;
};

Ogre::Vector3 vector(const QJsonValue &v, float fallback = 0)
{
    auto a = v.toArray();
    if (a.size() != 3) return Ogre::Vector3(fallback, fallback, fallback);
    return Ogre::Vector3(a[0].toDouble(), a[1].toDouble(), a[2].toDouble());
}

Ogre::Vector3 sample(const QJsonObject &o, const QString &field, double frame, float fallback = 0)
{
    const auto keys = o["keys"].toArray();
    if (keys.isEmpty()) return vector(o[field], fallback);
    auto left = keys.first().toObject();
    for (auto value : keys) {
        const auto right = value.toObject();
        if (frame <= right["frame"].toDouble()) {
            const double begin = left["frame"].toDouble();
            if (frame <= begin) return vector(left[field]);
            if (right["step"].toBool() && frame < right["frame"].toDouble()) return vector(left[field]);
            double u = (frame-begin)/(right["frame"].toDouble()-begin);
            if (!o["linear"].toBool()) u = u*u*(3-2*u);
            return vector(left[field])*float(1-u) + vector(right[field])*float(u);
        }
        left = right;
    }
    return vector(left[field]);
}

// Apply once in bind space. Skinning, shadows and depth passes then use the
// same geometry. Read each stream before writing (UVs can be interleaved).
bool displaceVertices(Ogre::VertexData *data, const QImage &map, float amount)
{
    const auto *decl = data->vertexDeclaration;
    const auto *pos = decl->findElementBySemantic(Ogre::VES_POSITION);
    const auto *normal = decl->findElementBySemantic(Ogre::VES_NORMAL);
    const auto *uv = decl->findElementBySemantic(Ogre::VES_TEXTURE_COORDINATES);
    if (!pos || !normal || !uv || pos->getType()!=Ogre::VET_FLOAT3 ||
        normal->getType()!=Ogre::VET_FLOAT3 || uv->getType()!=Ogre::VET_FLOAT2)
        return false;
    auto buffer = [&](const auto *e) { return data->vertexBufferBinding->getBuffer(e->getSource()); };
    auto read = [&](const auto *e) {
        auto b = buffer(e);
        std::vector<unsigned char> bytes(data->vertexCount*b->getVertexSize());
        b->readData(data->vertexStart*b->getVertexSize(),bytes.size(),bytes.data());
        return bytes;
    };
    auto positions = read(pos);
    const auto normals = read(normal);
    const auto coords = read(uv);
    auto offset = [&](const auto *e, size_t i) { return i*buffer(e)->getVertexSize()+e->getOffset(); };
    auto pixel = [](float u, int size) {
        return int(std::clamp(u,0.f,1.f)*(size-1)+.5f);
    };
    for (size_t i=0;i<data->vertexCount;++i) {
        float p[3], n[3], st[2];
        auto *dst = positions.data()+offset(pos,i);
        std::memcpy(p,dst,sizeof p);
        std::memcpy(n,normals.data()+offset(normal,i),sizeof n);
        std::memcpy(st,coords.data()+offset(uv,i),sizeof st);
        if (!std::isfinite(st[0]) || !std::isfinite(st[1])) return false;
        const float height = map.constScanLine(pixel(st[1],map.height()))[pixel(st[0],map.width())]/255.f;
        const auto delta = Ogre::Vector3(n).normalisedCopy()*(amount*height);
        for (int k=0;k<3;++k) p[k]+=delta[k];
        std::memcpy(dst,p,sizeof p);
    }
    auto b = buffer(pos);
    b->writeData(data->vertexStart*b->getVertexSize(),positions.size(),positions.data(),false);
    return true;
}

// Only touch private copies of the actor's buffers. Other instances can be rigid.
struct BannerBuffer {
    Ogre::HardwareVertexBufferSharedPtr buffer;
    std::vector<unsigned char> rest, scratch;
    size_t start, offset;
    int normalOffset=-1;
    Ogre::Vector3 center;
    float height;

    bool bind(Ogre::VertexData *data, const Ogre::AxisAlignedBox &bounds)
    {
        const auto *pos = data->vertexDeclaration->findElementBySemantic(Ogre::VES_POSITION);
        if (!pos || pos->getType()!=Ogre::VET_FLOAT3 || !data->vertexCount) return false;
        buffer = data->vertexBufferBinding->getBuffer(pos->getSource());
        offset = pos->getOffset();
        const auto *normal=data->vertexDeclaration->findElementBySemantic(Ogre::VES_NORMAL);
        if (normal && normal->getSource()==pos->getSource() && normal->getType()==Ogre::VET_FLOAT3)
            normalOffset=int(normal->getOffset());
        start = data->vertexStart*buffer->getVertexSize();
        rest.resize(data->vertexCount*buffer->getVertexSize());
        buffer->readData(start,rest.size(),rest.data());
        scratch = rest;
        center = bounds.getCenter();
        height = bounds.getSize().y;
        return height>1e-6f;
    }

    void pose(float time, float strength)
    {
        for (size_t i=offset;i<rest.size();i+=buffer->getVertexSize()) {
            float xyz[3];
            std::memcpy(xyz,rest.data()+i,sizeof xyz);
            const float x=(xyz[0]-center.x)/height, y=.5f+(xyz[1]-center.y)/height;
            const float displacement=bannerOffset(x,y,time,strength);
            xyz[2]+=height*displacement;
            // Inverse transpose of the height-field shear keeps moving folds lit.
            if (normalOffset>=0) {
                const size_t at=i-offset+normalOffset;
                float n[3];
                std::memcpy(n,rest.data()+at,sizeof n);
                constexpr float step=.001f;
                n[0]-=n[2]*(bannerOffset(x+step,y,time,strength)-displacement)/step;
                n[1]-=n[2]*(bannerOffset(x,y+step,time,strength)-displacement)/step;
                const float length=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
                if (length>0) for (float &c:n) c/=length;
                std::memcpy(scratch.data()+at,n,sizeof n);
            }
            std::memcpy(scratch.data()+i,xyz,sizeof xyz);
        }
        buffer->writeData(start,scratch.size(),scratch.data());
    }
};

struct HeadTurn {
    float yaw, pitch, roll, twist;
};

HeadTurn headTurnAt(const QJsonArray &keys, double frame)
{
    auto left = keys.first().toObject();
    auto right = left;
    for (const auto key : keys) {
        right = key.toObject();
        if (right["frame"].toInt() >= frame) break;
        left = right;
    }
    const int begin = left["frame"].toInt(), end = right["frame"].toInt();
    const double u = end == begin ? 0 : (frame-begin)/(end-begin);
    auto angle = [&](const char *field) {
        const double start = left[field].toDouble();
        return float(start + (right[field].toDouble()-start)*u*u*(3-2*u));
    };
    return {angle("yaw"),angle("pitch"),angle("roll"),angle("twist")};
}

// Sample the base animation afresh on every shutter subframe, as in
// ConstraintManager. Apply rig-space offsets from the head down so parent
// turns carry their children, independent of the bones' local rest axes.
void poseHead(Ogre::Entity *mesh, const HeadTurn &turn, float breath)
{
    auto *skeleton = mesh->getSkeleton();
    auto *states = mesh->getAllAnimationStates();
    skeleton->setAnimationState(*states);
    mesh->setSkipAnimationStateUpdate(true);
    auto rotate = [&](const char *name, float yaw, float pitch, float roll) {
        if (!skeleton->hasBone(name)) return;
        auto *bone = skeleton->getBone(name);
        const auto basis = bone->_getDerivedOrientation();
        const auto delta = Ogre::Quaternion(Ogre::Degree(yaw), Ogre::Vector3::UNIT_Y)
                         * Ogre::Quaternion(Ogre::Degree(pitch), Ogre::Vector3::UNIT_X)
                         * Ogre::Quaternion(Ogre::Degree(roll), Ogre::Vector3::UNIT_Z);
        bone->rotate(basis.Inverse()*delta*basis);
    };
    const float neck = skeleton->hasBone("Neck") ? .48f : 0.f;
    rotate("Head",turn.yaw*(1-neck),turn.pitch*(1-neck),turn.roll*(1-neck));
    rotate("Neck",turn.yaw*neck,turn.pitch*neck,turn.roll*neck);
    rotate("Spine2",turn.twist*.5f,breath*.35f,turn.roll*.35f);
    rotate("Spine1",turn.twist*.5f,breath*.65f,0);
    states->_notifyDirty();
}

struct Actor {
    QList<Ogre::Entity*> headRigs;
    std::vector<BannerBuffer> banners;
    std::vector<LatticeBuffer> lattices;
    QJsonObject spec;
    Ogre::SceneNode *root = nullptr;
    QList<Ogre::Entity*> meshes;
    QList<Ogre::AnimationState*> clips, blends;
    // Clip sequence: one list of states (one per mesh) for each "clips" entry.
    QList<QList<Ogre::AnimationState*>> sequence;
    // Private material copies whose passes take material keys; base values per pass.
    struct Tint {
        Ogre::MaterialPtr material;
        QList<Ogre::ColourValue> diffuse, emissive;
        // Authored blend state per pass, restored whenever the instance is opaque again.
        QList<Ogre::SceneBlendFactor> source, dest;
        QList<bool> depthWrite;
    };
    QList<Tint> tints;
    Ogre::Bone *bone = nullptr;
    Ogre::SceneNode *anchor = nullptr;
    // Clip time after the actor's playback speed and speed keys.
    double localTime(double t, int rate) const
    {
        if (!spec.contains("speedKeys") && !spec.contains("speed")) return t;
        return QtMesh::integratedSpeed(spec["speedKeys"].toArray(), spec["speed"].toDouble(1), t*rate, rate);
    }
};

struct Stage {
    QMap<Ogre::String,float> reflectionOverrides;
    QList<Actor> actors;
    QList<Ogre::Entity*> entities;
    QString load(const QJsonObject &scene, const QDir &dir)
    {
        QMap<QString, int> ids;
        for (auto entry : scene["objects"].toArray()) {
            Actor a;
            a.spec = entry.toObject();
            const auto id = a.spec["id"].toString();
            const auto clip = a.spec["clip"].toString();
            QString error;
            const float displacement = a.spec["displacement"].toDouble();
            QImage latticeMask;
            if (!a.spec["latticeMask"].toString().isEmpty() && a.spec.contains("lattice")) {
                latticeMask=QImage(dir.absoluteFilePath(a.spec["latticeMask"].toString())).convertToFormat(QImage::Format_Grayscale8);
                if (latticeMask.isNull()) return id + ": cannot decode lattice mask";
            }
            QImage heightMap;
            if (displacement != 0) {
                heightMap = QImage(dir.absoluteFilePath(a.spec["heightMap"].toString())).convertToFormat(QImage::Format_Grayscale8);
                if (heightMap.isNull()) return id + ": cannot decode height map";
            }
            auto meshes = MapBakerCLI::loadNewEntities(dir.absoluteFilePath(a.spec["asset"].toString()), &error);
            if (meshes.empty()) return id + ": " + error;
            auto *world = Manager::getSingleton()->getSceneMgr()->getRootSceneNode();
            a.root = world->createChildSceneNode();
            QSet<Ogre::SceneNode*> roots;
            for (auto *mesh : meshes) {
                auto *node = mesh->getParentSceneNode();
                if (!node || node == world) return id + ": missing model transform";
                while (node->getParentSceneNode() && node->getParentSceneNode() != world)
                    node = node->getParentSceneNode();
                roots.insert(node);
                const bool wind = a.spec["bannerWind"].toDouble()>0;
                const auto lattice=a.spec["lattice"].toObject();
                if (wind || displacement != 0 || !lattice.isEmpty()) {
                    if (wind && (mesh->hasSkeleton() || mesh->getMesh()->hasVertexAnimation() || !clip.isEmpty()))
                        return id + ": banner wind requires a static mesh";
                    if (mesh->getMesh()->hasVertexAnimation())
                        return id + ": displacement does not support morph animation";
                    auto copy = mesh->getMesh()->clone("Deformed/"+mesh->getName());
                    const auto bounds = copy->getBounds();
                    const float amount = displacement*bounds.getSize().y;
                    float extra=0;
                    auto bind = [&](Ogre::VertexData *data) {
                        if (!data) return true;
                        if (displacement != 0 && !displaceVertices(data,heightMap,amount)) return false;
                        if (!lattice.isEmpty() && !a.lattices.emplace_back().bind(data,bounds,lattice,latticeMask,extra)) return false;
                        return !wind || a.banners.emplace_back().bind(data,bounds);
                    };
                    if (!bind(copy->sharedVertexData)) return id + ": unsupported deformation vertices";
                    for (unsigned j=0;j<copy->getNumSubMeshes();++j)
                        if (!bind(copy->getSubMesh(j)->vertexData)) return id + ": unsupported deformation vertices";
                    Ogre::Vector3 pad = Ogre::Vector3::UNIT_SCALE*(std::abs(amount)+extra);
                    if (wind) pad.z+=.1f*bounds.getSize().y;
                    copy->_setBounds(Ogre::AxisAlignedBox(bounds.getMinimum()-pad,bounds.getMaximum()+pad));
                    copy->_setBoundingSphereRadius(copy->getBoundingSphereRadius()+pad.length());
                    auto *parent = mesh->getParentSceneNode();
                    auto *moving = parent->getCreator()->createEntity(copy);
                    for (unsigned j=0;j<mesh->getNumSubEntities();++j)
                        moving->getSubEntity(j)->setMaterial(mesh->getSubEntity(j)->getMaterial());
                    parent->detachObject(mesh);
                    parent->attachObject(moving);
                    mesh = moving;
                }
                // Manual levels are independent entities with separate buffers
                // and skeletons. Keep the prepared entity visible at every
                // distance. Generated levels already share its vertex data.
                if (mesh->getMesh()->hasManualLodLevel() &&
                    (wind || displacement != 0 || !lattice.isEmpty() || !a.spec["headTurns"].toArray().isEmpty()
                     || !a.spec["lookAt"].toArray().isEmpty()))
                    mesh->setMeshLodBias(1.f, 0, 0);
                if (a.spec["color"].toArray().size() == 3) {
                    const auto rgb = vector(a.spec["color"]);
                    for (unsigned j=0; j<mesh->getNumSubEntities(); ++j) {
                        auto *sub = mesh->getSubEntity(j);
                        auto mat = Ogre::MaterialManager::getSingleton().create(
                            "Cinematic/" + std::to_string(entities.size()) + "/" + std::to_string(j),
                            Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
                        mat->setLightingEnabled(true);
                        mat->setDiffuse(rgb.x,rgb.y,rgb.z,1);
                        mat->setAmbient(rgb.x,rgb.y,rgb.z);
                        const float glow = std::clamp(a.spec["emission"].toDouble(),0.,1.);
                        mat->setSelfIllumination(rgb.x*glow,rgb.y*glow,rgb.z*glow);
                        sub->setMaterial(mat);
                    }
                }
                const float polish=a.spec["polish"].toDouble();
                const auto mode=a.spec["surfaceMode"].toString("original");
                const bool packed=mode=="packedPbr" || mode=="packedPbrNormal";
                if (packed || mode=="albedo") {
                    for (unsigned j=0;j<mesh->getNumSubEntities();++j) {
                        auto *sub=mesh->getSubEntity(j);
                        const auto name="StudioSurface/"+mesh->getName()+"/"+std::to_string(j);
                        auto material=packed
                            ? RTShaderHelper::packedCopy(sub->getMaterial(),name,mode=="packedPbrNormal")
                            : RTShaderHelper::litAlbedoCopy(sub->getMaterial(),name);
                        if (material) {
                            sub->setMaterial(material);
                            if (packed && a.spec.contains("reflections"))
                                reflectionOverrides.insert(material->getName(),a.spec["reflections"].toDouble());
                        } else if (packed)
                            qWarning() << id << "has no compatible packed texture on part" << j
                                       << "- keeping imported material";
                    }
                } else if (polish>0) {
                    for (unsigned j=0;j<mesh->getNumSubEntities();++j) {
                        auto *sub=mesh->getSubEntity(j);
                        auto material=RTShaderHelper::polishedCopy(sub->getMaterial(),
                            "StudioGloss/"+mesh->getName()+"/"+std::to_string(j),polish);
                        if (material) sub->setMaterial(material);
                    }
                }
                a.meshes.append(mesh);
                entities.append(mesh);
                if ((!a.spec["headTurns"].toArray().isEmpty() || !a.spec["lookAt"].toArray().isEmpty()) && mesh->hasSkeleton()
                    && mesh->getSkeleton()->hasBone("Head") && mesh->getAllAnimationStates())
                    a.headRigs.append(mesh);
                if (!clip.isEmpty() && mesh->hasAnimationState(clip.toStdString())) {
                    auto *state = mesh->getAnimationState(clip.toStdString());
                    state->setEnabled(true);
                    state->setLoop(a.spec["loop"].toBool(true));
                    mesh->addSoftwareAnimationRequest(true);
                    a.clips.append(state);
                    const auto second = a.spec["blendClip"].toString();
                    if (!second.isEmpty()) {
                        if (second == clip || !mesh->hasAnimationState(second.toStdString()))
                            return id + ": invalid blend clip " + second;
                        auto *next = mesh->getAnimationState(second.toStdString());
                        next->setEnabled(true);
                        next->setLoop(state->getLoop());
                        a.blends.append(next);
                    }
                }
            }
            if ((!a.spec["headTurns"].toArray().isEmpty() || !a.spec["lookAt"].toArray().isEmpty()) && a.headRigs.isEmpty())
                return id + ": head turns and look-at require a Head bone";
            if (!clip.isEmpty() && a.clips.isEmpty()) return id + ": unknown clip " + clip;
            for (const auto &entry : a.spec["clips"].toArray()) {
                const auto name = entry.toObject()["clip"].toString().toStdString();
                QList<Ogre::AnimationState*> states;
                for (auto *mesh : a.meshes) {
                    if (!mesh->hasAnimationState(name)) continue;
                    auto *state = mesh->getAnimationState(name);
                    state->setEnabled(true);
                    state->setLoop(entry.toObject()["loop"].toBool(true));
                    state->setWeight(0);
                    mesh->addSoftwareAnimationRequest(true);
                    states.append(state);
                }
                if (states.isEmpty()) return id + ": unknown clip " + QString::fromStdString(name);
                a.sequence.append(states);
            }
            if (!a.spec["materialKeys"].toArray().isEmpty()) {
                // Copies scoped to this instance: other objects sharing the material are untouched.
                for (auto *mesh : a.meshes)
                    for (unsigned j=0;j<mesh->getNumSubEntities();++j) {
                        auto *sub = mesh->getSubEntity(j);
                        if (!sub->getMaterial()) continue;
                        auto copy = sub->getMaterial()->clone("Instance/" + id.toStdString() + "/"
                            + mesh->getName() + "/" + std::to_string(j));
                        if (reflectionOverrides.contains(sub->getMaterialName()))
                            reflectionOverrides.insert(copy->getName(),reflectionOverrides.value(sub->getMaterialName()));
                        // The clone also copies the source's RTSS technique, whose shaders the
                        // scheme resolver would reuse as-is: drop it so RTSS builds one for the copy.
                        for (int t = int(copy->getNumTechniques())-1; t >= 0; --t)
                            if (copy->getTechnique(t)->getSchemeName() == Ogre::MSN_SHADERGEN && copy->getNumTechniques() > 1)
                                copy->removeTechnique(t);
                        // Material::clone keeps neither the passes' user bindings (packed PBR,
                        // workflow tags) nor the RTSS non-FFP marks on data textures; without
                        // them a studio surface renders black. Carry both over.
                        const auto source = sub->getMaterial();
                        for (unsigned t=0; t<copy->getNumTechniques() && t<source->getNumTechniques()
                             && copy->getTechnique(t)->getSchemeName()==source->getTechnique(t)->getSchemeName(); ++t)
                            for (unsigned p=0; p<copy->getTechnique(t)->getNumPasses()
                                 && p<source->getTechnique(t)->getNumPasses(); ++p) {
                                auto *pass = copy->getTechnique(t)->getPass(p);
                                pass->getUserObjectBindings() = source->getTechnique(t)->getPass(p)->getUserObjectBindings();
                                for (auto *unit : pass->getTextureUnitStates())
                                    if (unit->getName()=="metallic" || unit->getName()=="roughness" || unit->getName()=="normal_map"
                                        || unit->getName()=="ao" || unit->getName()=="emissive")
                                        Ogre::RTShader::ShaderGenerator::_markNonFFP(unit);
                            }
                        sub->setMaterial(copy);
                        // Base colours per pass index of the authored technique. RTSS adds its
                        // own technique later; its pass N mirrors authored pass N.
                        Actor::Tint tint{copy, {}, {}, {}, {}, {}};
                        for (auto *pass : copy->getTechnique(0)->getPasses()) {
                            tint.diffuse.append(pass->getDiffuse());
                            tint.emissive.append(pass->getSelfIllumination());
                            tint.source.append(pass->getSourceBlendFactor());
                            tint.dest.append(pass->getDestBlendFactor());
                            tint.depthWrite.append(pass->getDepthWriteEnabled());
                        }
                        a.tints.append(tint);
                    }
            }
            for (auto *node : roots) {
                world->removeChild(node);
                a.root->addChild(node);
            }
            if (a.spec.contains("parent")) {
                auto &parent = actors[ids.value(a.spec["parent"].toString())];
                a.anchor = parent.root;
                const auto name = a.spec["bone"].toString();
                if (!name.isEmpty()) {
                    for (auto *mesh : parent.meshes) {
                        if (!mesh->hasSkeleton() || !mesh->getSkeleton()->hasBone(name.toStdString())) continue;
                        a.bone = mesh->getSkeleton()->getBone(name.toStdString());
                        a.anchor = mesh->getParentSceneNode();
                        break;
                    }
                    if (!a.bone) return id + ": unknown bone " + name;
                }
            }
            ids[id] = actors.size();
            actors.append(a);
        }
        if (scene.contains("lights")) {
            SceneLightsIO::SceneLightsDocument lights;
            if (!SceneLightsIO::documentFromJson(QJsonDocument(scene["lights"].toObject()).toJson(), lights)
                || !SceneLightsIO::applyToLightManager(lights, false)) return "Cannot apply saved lights";
        }
        return {};
    }

    void pose(double t, int rate)
    {
        for (auto &a : actors) {
            if (!a.lattices.empty()) {
                const float weight=latticeWeight(a.spec["lattice"].toObject(),t,rate);
                for (auto &buffer:a.lattices) buffer.pose(weight);
                for (auto *mesh:a.meshes)
                    if (mesh->hasSkeleton() && mesh->getAllAnimationStates()) mesh->getAllAnimationStates()->_notifyDirty();
            }
            for (auto &banner : a.banners) banner.pose(t,a.spec["bannerWind"].toDouble());
            const double clock = a.localTime(t, rate);
            const double local = t-a.spec["blendStart"].toDouble();
            const bool sequenced = !a.sequence.isEmpty();
            // A clip sequence replaces the legacy blendClip pair entirely.
            const float weight = a.blends.isEmpty() || sequenced ? 0
                : std::clamp(local/std::max(.001,a.spec["blendSeconds"].toDouble(.3)),0.,1.);
            // The blend clip follows the actor's speed curve too (speed 0 freezes it).
            const double blendClock = std::max(0., clock - a.localTime(a.spec["blendStart"].toDouble(), rate));
            for (auto *clip : a.clips) {
                clip->setWeight(sequenced ? 0.f : 1-weight);
                clip->setEnabled(!sequenced);
                clip->setTimePosition(clipTime(clock, a.spec["offset"].toDouble(), clip->getLength(), clip->getLoop()));
            }
            if (sequenced) {
                // The active entry fades in over the previous one for its blend time.
                const auto entries = a.spec["clips"].toArray();
                int active = 0;
                for (int k=0;k<entries.size();++k)
                    if (entries[k].toObject()["frame"].toDouble() <= t*rate) active = k;
                const auto entry = entries[active].toObject();
                const double begin = entry["frame"].toDouble()/rate;
                const double blend = entry["blend"].toDouble(.3);
                const double mixIn = active==0 || blend<=0 ? 1. : std::clamp((t-begin)/blend,0.,1.);
                // Entries may reuse a clip (Idle -> Walk -> Idle) and so share a state:
                // clear everything first, then write only the entries that contribute,
                // the outgoing one before the active one.
                for (const auto &states : a.sequence)
                    for (auto *state : states) { state->setEnabled(false); state->setWeight(0); }
                // Adjacent entries naming the same clip share one Ogre state and cannot
                // be blended against each other: the active entry takes over at once.
                const bool sameState = active > 0 && a.sequence[active-1] == a.sequence[active];
                for (int k : {active-1, active}) {
                    if (k < 0 || k >= a.sequence.size()) continue;
                    if (sameState && k == active-1) continue;
                    const auto e = entries[k].toObject();
                    const double w = k==active ? (sameState ? 1. : mixIn) : 1-mixIn;
                    if (w <= 0) continue;
                    const double start = e["frame"].toDouble()/rate;
                    // Clip time follows the actor's speed curve from the entry's start.
                    const double elapsed = (clock - a.localTime(start, rate))*e["speed"].toDouble(1);
                    for (auto *state : a.sequence[k]) {
                        state->setLoop(e["loop"].toBool(true)); // entries sharing a clip keep their own loop
                        state->setEnabled(w>0);
                        state->setWeight(float(w));
                        state->setTimePosition(clipTime(std::max(0.,elapsed), e["offset"].toDouble(),
                                                        state->getLength(), state->getLoop()));
                    }
                }
            }
            for (auto *clip : a.blends) {
                clip->setEnabled(!sequenced);
                clip->setWeight(weight);
                clip->setTimePosition(clipTime(blendClock,0,clip->getLength(),clip->getLoop()));
            }
        }
        Ogre::FrameEvent ev{};
        Ogre::Root::getSingleton()._fireFrameRenderingQueued(ev);
        for (auto &a : actors) {
            auto r = sample(a.spec,"rotation",t*rate);
            Ogre::Quaternion q = Ogre::Quaternion(Ogre::Degree(r.y), Ogre::Vector3::UNIT_Y)
                * Ogre::Quaternion(Ogre::Degree(r.x), Ogre::Vector3::UNIT_X)
                * Ogre::Quaternion(Ogre::Degree(r.z), Ogre::Vector3::UNIT_Z);
            Ogre::Affine3 transform;
            transform.makeTransform(sample(a.spec,"position",t*rate), sample(a.spec,"scale",t*rate,1), q);
            if (a.bone) {
                // "boneFollow": "position" rides along with the bone but keeps the
                // parent model's axes, so offsets mean the same on every rig.
                Ogre::Affine3 follow = a.bone->_getFullTransform();
                if (a.spec["boneFollow"] == "position") follow = Ogre::Affine3(a.bone->_getDerivedPosition(), Ogre::Quaternion::IDENTITY);
                transform = follow * transform;
            }
            if (a.anchor) transform = a.anchor->_getFullTransform() * transform;
            Ogre::Vector3 p, scale;
            transform.decomposition(p, scale, q);
            a.root->setPosition(p);
            a.root->setOrientation(q);
            a.root->setScale(scale);
            a.root->_update(true, false);
            if (!a.headRigs.isEmpty()) {
                auto turn = a.spec["headTurns"].toArray().isEmpty() ? HeadTurn{0,0,0,0}
                                                                   : headTurnAt(a.spec["headTurns"].toArray(),t*rate);
                aimHead(a, t*rate, turn);
                AnimGen::Generator wave;
                wave.duration = 0;
                wave.frequency = .24;
                wave.amplitude = a.spec["breathing"].toDouble();
                const float breath = AnimGen::evaluateScalar(wave,t,t+1);
                for (auto *mesh : a.headRigs) poseHead(mesh,turn,breath);
            }
            for (auto *mesh : a.meshes)
                if (mesh->hasSkeleton()) mesh->_updateAnimation();
            if (a.spec.contains("visibility"))
                a.root->setVisible(QtMesh::sampleVisibility(a.spec["visibility"].toArray(), t*rate, true));
            applyTint(a, t*rate);
        }
    }

    // Material keys: "color" multiplies the base diffuse, "emission" replaces
    // the self-illumination, "opacity" fades the instance. All passes of all
    // techniques (including generated shader techniques) receive the values.
    static void applyTint(Actor &a, double frame)
    {
        if (a.tints.isEmpty()) return;
        const auto keys = a.spec["materialKeys"].toArray();
        double color[3]{1,1,1}, glow[3]{0,0,0};
        const bool tinted = QtMesh::sampleKeyedVector(keys, "color", frame, color);
        const bool lit = QtMesh::sampleKeyedVector(keys, "emission", frame, glow);
        const double opacity = QtMesh::sampleKeyedScalar(keys, "opacity", frame, 1.0);
        for (auto &tint : a.tints) {
            for (auto *technique : tint.material->getTechniques())
                for (unsigned index = 0; index < technique->getNumPasses(); ++index) {
                    auto *pass = technique->getPass(index);
                    // Never read the live pass as a base: it already holds a previous frame's tint.
                    if (tint.diffuse.isEmpty()) continue;
                    const int i = std::min<int>(int(index), int(tint.diffuse.size()) - 1);
                    const auto base = tint.diffuse[i];
                    const auto self = tint.emissive[i];
                    Ogre::ColourValue d = tinted ? Ogre::ColourValue(base.r*color[0], base.g*color[1], base.b*color[2], base.a) : base;
                    d.a = base.a*float(opacity);
                    pass->setDiffuse(d);
                    if (tinted) pass->setAmbient(d.r, d.g, d.b);
                    pass->setSelfIllumination(lit ? Ogre::ColourValue(glow[0], glow[1], glow[2]) : self);
                    // Each sample sets the full state, so it never depends on earlier frames.
                    if (opacity < .999) {
                        pass->setSceneBlending(Ogre::SBT_TRANSPARENT_ALPHA);
                        pass->setDepthWriteEnabled(false);
                    } else {
                        pass->setSceneBlending(tint.source[i], tint.dest[i]);
                        pass->setDepthWriteEnabled(tint.depthWrite[i]);
                    }
                }
        }
    }

    // Adds an aim toward the keyed target (an object or a point) to the head turn.
    void aimHead(const Actor &a, double frame, HeadTurn &turn) const
    {
        const auto keys = a.spec["lookAt"].toArray();
        if (keys.isEmpty()) return;
        const double weight = QtMesh::sampleKeyedScalar(keys, "weight", frame, 1.0);
        if (weight <= 0) return;
        auto targetOf = [&](const QJsonObject &k) {
            Ogre::Vector3 p = vector(k["position"]);
            for (const auto &other : actors)
                if (k.contains("target") && other.spec["id"] == k["target"]) {
                    p = other.root->_getDerivedPosition() + vector(k["offset"]);
                    // Aim at roughly eye height of a character target unless an offset is given.
                    if (!k.contains("offset")) p.y += 1.5f;
                }
            return p;
        };
        QJsonObject left = keys.first().toObject(), right = left;
        for (const auto &v : keys) {
            right = v.toObject();
            if (right["frame"].toDouble() >= frame) break;
            left = right;
        }
        if (frame >= right["frame"].toDouble()) left = right;
        const double span = right["frame"].toDouble() - left["frame"].toDouble();
        double u = span > 0 ? std::clamp((frame - left["frame"].toDouble())/span, 0., 1.) : 0;
        u = u*u*(3-2*u);
        const auto target = targetOf(left)*float(1-u) + targetOf(right)*float(u);
        Ogre::Vector3 head = a.root->_getDerivedPosition() + Ogre::Vector3(0, 1.6f, 0);
        if (!a.headRigs.isEmpty()) {
            auto *mesh = a.headRigs.first();
            head = mesh->getParentNode()->_getFullTransform() * mesh->getSkeleton()->getBone("Head")->_getDerivedPosition();
        }
        // Into the actor's facing frame: yaw 0 looks along the actor's forward axis.
        const float forward = a.spec["lookForward"].toString("-z") == "+z" ? 1.f : -1.f;
        const auto d = a.root->_getDerivedOrientation().Inverse() * (target - head);
        // Rig-space turns: +Y yaw swings the forward axis toward -X for a -Z
        // facing rig and toward +X for a +Z one; +X pitch lifts a -Z gaze.
        const float yaw = (forward < 0 ? Ogre::Math::ATan2(-d.x, -d.z) : Ogre::Math::ATan2(d.x, d.z)).valueDegrees();
        const float pitch = -forward*Ogre::Math::ATan2(d.y, std::sqrt(d.x*d.x + d.z*d.z)).valueDegrees();
        const float maxYaw = float(a.spec["lookLimit"].toDouble(80));
        turn.yaw += float(weight)*std::clamp(yaw, -maxYaw, maxYaw);
        turn.pitch += float(weight)*std::clamp(pitch, -35.f, 35.f);
        turn.twist += float(weight)*std::clamp(yaw, -maxYaw, maxYaw)*.3f;
    }
};

struct Effect {
    QJsonObject event;
    int frame;
    Ogre::Light *light = nullptr;
    bool mist = false;
    QString impactMaterial;   // "metal" = glowing sparks; others throw debris
    Ogre::String material;
    Ogre::ManualObject *sparks;
    Ogre::Vector3 origin;
    QString type;
    Ogre::SceneNode *node = nullptr;
    Ogre::SceneNode *emitter = nullptr;
    QList<Ogre::Vector3> history;
    QList<Ogre::AxisAlignedBox> colliders;

    Effect(const QJsonObject &e, int rate, int fps)
        : event(e), frame(QtMesh::eventFrame(e["frame"].toInt(),rate,fps)), origin(vector(e["position"]))
    {
        auto *sm = Manager::getSingleton()->getSceneMgr();
        type = event["type"].toString();
        node = sm->getRootSceneNode()->createChildSceneNode(origin);
        node->setScale(Ogre::Vector3(float(event["scale"].toDouble(1))));
        impactMaterial = type=="impact" ? QtMesh::impactMaterial(event) : QString();
        const bool debris = type=="impact" && impactMaterial!="metal";
        if ((type == "impact" && !debris) || type == "fire") {
            light = sm->createLight();
            light->setType(Ogre::Light::LT_POINT);
            light->setAttenuation(8, 1, .6, 1.2);
            node->attachObject(light);
        }
        sparks = sm->createManualObject();
        sparks->setDynamic(true);
        node->attachObject(sparks);
        auto &materials = Ogre::MaterialManager::getSingleton();
        mist = type=="smoke" || type=="dust" || type=="steam" || debris;
        material = mist ? "Cinematic/Mist" : "Cinematic/Sparks";
        sparks->setCastShadows(false);
        if (!materials.getByName(material)) {
            auto m = materials.create(material, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
            auto *pass = m->getTechnique(0)->getPass(0);
            pass->setLightingEnabled(false);
            pass->setVertexColourTracking(Ogre::TVC_DIFFUSE);
            pass->setCullingMode(Ogre::CULL_NONE);
            pass->setSceneBlending(mist ? Ogre::SBT_TRANSPARENT_ALPHA : Ogre::SBT_ADD);
            pass->setDepthWriteEnabled(false);
        }
    }

    void sample(int index, int fps, Ogre::Vector3 &eye)
    {
        const double t = double(index-frame)/fps;
        const bool burst = type=="impact" || type=="sparks";
        const double duration = event["duration"].toDouble(1.5);
        const bool active = type!="shake" && t >= 0 && (type=="emberField" || t < (burst ? .7 : duration));
        sparks->setVisible(active);
        if (light) light->setVisible(active && (type=="fire" || t < .25));
        if (!active) return;
        if (emitter && type!="trail") node->setPosition(emitter->_getFullTransform()*origin);
        if (light) {
            const float power = type=="fire" ? float((1.4+.26*std::sin(t*29)+.16*std::cos(t*47))
                *std::max(0.,std::min({1.,double(t)*8,(duration-t)*5}))) : float(5*std::exp(-22*t));
            light->setDiffuseColour(power,power*.47f,power*.08f);
        }
        if (type=="impact") {
            // Heavier materials jolt the camera more; a body blow barely does.
            const double jolt = impactMaterial=="earth" ? .09 : impactMaterial=="flesh" ? .015
                              : impactMaterial=="metal" ? .065 : .035;
            eye.y += float(jolt*std::exp(-12*t)*std::cos(85*t));
        }
        sparks->clear();
        sparks->begin(material, Ogre::RenderOperation::OT_TRIANGLE_LIST);
        if (type == "trail") {
            // Historical positions are sampled from the scene clock even on a seek.
            for (int i=0; i+1<history.size(); ++i) {
                const auto a = history[i], b = history[i+1];
                const auto w = Ogre::Vector3::UNIT_Y * (.035f*(1.f-i/8.f));
                for (auto p : {a-w,a+w,b-w,b-w,a+w,b+w}) {
                    sparks->position(p);
                    sparks->colour(.1f,.4f,1.f);
                }
            }
            sparks->end();
            return;
        }
        // Rebuild from a seeded distribution at absolute scene time. The
        // camera-facing fans fade to zero at their edges, including on seeks.
        QRandomGenerator rng(event["seed"].toInt(1));
        auto unit = [&] { return float(rng.generateDouble()); };
        using V = Ogre::Vector3;
        V normal = eye-node->_getDerivedPosition();
        if (normal.normalise()<1e-5f) normal = V::UNIT_Z;
        const V right = normal.perpendicular();
        const V up = normal.crossProduct(right);
        auto vertex = [&](const V &p, const V &rgb, float opacity) {
            sparks->position(p);
            if (mist) sparks->colour(rgb.x,rgb.y,rgb.z,opacity);
            else sparks->colour(rgb.x*opacity,rgb.y*opacity,rgb.z*opacity);
        };
        auto plume = [&](const V &center, V axis, float width, const V &rgb, float opacity) {
            V side = normal.crossProduct(axis);
            if (side.normalise()<1e-6f) side=right;
            side*=width;
            V previous = center+side;
            for (int j=1; j<=8; ++j) {
                const float angle=Ogre::Math::TWO_PI*j/8;
                const V next=center+side*std::cos(angle)+axis*std::sin(angle);
                vertex(center,rgb,opacity);
                vertex(previous,rgb,0);
                vertex(next,rgb,0);
                previous=next;
            }
        };
        if (type == "emberField") {
            const V size = event.contains("fieldSize") ? vector(event["fieldSize"]) : V(10,7,5.5f);
            const int count = event["count"].toInt(164);
            const V localEye = eye-node->_getDerivedPosition();
            // Wrap in world space and fade near the seams. No simulation history on seeks.
            auto wrap = [](double x) { return float(x-std::floor(x))-.5f; };
            for (int i=0; i<count; ++i) {
                const float speed=.28f+.9f*unit();
                const float phase=Ogre::Math::TWO_PI*unit();
                const float radius=.0025f+.0085f*unit();
                const float x=wrap(unit()+(.35*speed*t+.23*std::sin(1.4*t+phase))/size.x);
                const float y=wrap(unit()+speed*t/size.y);
                const float z=wrap(unit()+.08*std::cos(t+phase)/size.z);
                const V p(x*size.x,y*size.y,z*size.z);
                normal=localEye-p;
                const float distance=normal.normalise();
                if (distance<.25f) continue;
                const float edge=.5f-std::max({std::abs(x),std::abs(y),std::abs(z)});
                const float fade=std::min({1.f,edge*20.f,(distance-.25f)*2.f});
                const V drift(.4f+.32f*std::cos(3*t+phase),1,0);
                const V axis=drift-normal*normal.dotProduct(drift);
                const V halo = event.contains("color") ? vector(event["color"])*.6f : V(1,.22f,.025f);
                const V core = event.contains("color") ? vector(event["color"]) : V(1,.74f,.4f);
                plume(p,axis*radius*4,radius*3,halo,fade*.19f);
                plume(p,axis*radius*2,radius,core,fade*float(event["opacity"].toDouble(1)));
            }
        } else if (type=="impact" && impactMaterial!="metal") {
            // Unlit debris: splinters, rock chips or dirt clods on ballistic arcs.
            // A body blow throws only a faint puff of dust.
            struct Debris { int count; float speed, lift, size; V dark, light; };
            const Debris d = impactMaterial=="wood"  ? Debris{46,2.6f,2.4f,.012f,V(.22f,.13f,.06f),V(.55f,.38f,.2f)}
                           : impactMaterial=="stone" ? Debris{60,2.2f,2.0f,.010f,V(.2f,.19f,.18f),V(.5f,.48f,.45f)}
                           : impactMaterial=="earth" ? Debris{90,2.0f,3.6f,.018f,V(.13f,.09f,.06f),V(.34f,.25f,.16f)}
                                                     : Debris{14,.6f,.5f,.02f,V(.25f,.22f,.2f),V(.42f,.38f,.34f)};
            const float age=float(t);
            for (int i=0; i<d.count; ++i) {
                const float azimuth=unit()*Ogre::Math::TWO_PI;
                const float speed=d.speed*(.25f+.75f*unit());
                const float lift=d.lift*(.3f+.7f*unit());
                const float life=.35f+unit()*.35f;
                const float diameter=d.size*(.5f+unit());
                const float shade=unit();
                if (age>=life) continue;
                const V radial(std::cos(azimuth),0,std::sin(azimuth));
                const float drag=2.2f;
                const float distance=speed*(1-std::exp(-drag*age))/drag;
                const float y=std::max(-.05f, lift*age-4.905f*age*age);
                const V p=radial*distance+V::UNIT_Y*y;
                const V v=radial*speed*std::exp(-drag*age)+V::UNIT_Y*(lift-9.81f*age);
                const float fade=std::min(1.f,(life-age)*6.f);
                const V rgb=d.dark+(d.light-d.dark)*shade;
                plume(p,v*.012f+up*diameter*.4f,diameter,rgb,fade*.95f);
            }
        } else if (burst) {
            const float age=float(t);
            const float flash=std::exp(-30*age);
            plume(V::ZERO,up*.21f,.21f,V(1,.5f,.14f),flash);
            for (int i=0; i<168; ++i) {
                const float azimuth=unit()*Ogre::Math::TWO_PI;
                const float speed=.55f+unit()*4.4f;
                const float lift=.48f+unit()*3.5f;
                const float drag=.65f+unit()*2;
                const float life=.17f+unit()*.53f;
                const float a=age+.014f-unit()*.046f;
                const float diameter=.0025f+.006f*unit();
                if (a<0 || a>=life) continue;
                const V radial(std::cos(azimuth),0,std::sin(azimuth));
                auto trajectory = [&](float seconds) {
                    const float u=std::max(0.f,seconds);
                    const float distance=speed*(1-std::exp(-drag*u))/drag;
                    float y=lift*u-4.905f*u*u;
                    // Low sparks skip once across the top of the billet.
                    if (y<0 && distance<.33f) {
                        const float bounce=u-2*lift/9.81f;
                        y=std::max(0.f,bounce*(.32f*lift-4.905f*bounce));
                    }
                    // Solve the downward intersection analytically so seeking never
                    // needs a prior simulation frame. Colliders use the current pose.
                    const auto source=node->getPosition();
                    for (const auto &box:colliders) {
                        if (!box.isFinite()) continue;
                        const float plane=box.getMaximum().y-source.y;
                        const float discriminant=lift*lift-19.62f*plane;
                        if (discriminant<0 || y>=plane) continue;
                        const float hit=(lift+std::sqrt(discriminant))/9.81f;
                        if (hit>u) continue;
                        const auto point=source+radial*(speed*(1-std::exp(-drag*hit))/drag);
                        if (point.x<box.getMinimum().x || point.x>box.getMaximum().x ||
                            point.z<box.getMinimum().z || point.z>box.getMaximum().z) continue;
                        const float dt=u-hit;
                        y=plane+std::max(0.f,dt*(.32f*std::sqrt(discriminant)-4.905f*dt));
                    }
                    return radial*distance+V::UNIT_Y*y;
                };
                const V head=trajectory(a);
                const V tail=trajectory(a-.019f);
                const float heat=1-a/life;
                const V hot(1,.17f+.69f*heat*heat,.025f+.3f*std::pow(heat,5.f));
                plume((head+tail)*.5f,(head-tail)*.63f,diameter,hot,heat);
                plume(head,up*diameter*2,diameter*2,hot,heat*.7f);
            }
        } else {
            const bool steam=type=="steam";
            const bool fire=type=="fire", smoke=type=="smoke" || steam, dust=type=="dust", magic=type=="magic";
            // Continuous emitters ramp in and out over a quarter second at their window edges.
            const float envelope=std::clamp(float(std::min((duration-t)*6, duration>1.6 ? t*4+.15 : 1.)),0.f,1.f);
            const V tint=vector(event["color"],-1);
            for (int i=0;i<(fire?145:72);++i) {
                const float phase=unit()*Ogre::Math::TWO_PI;
                const float lifetime=.65f+unit()*.8f;
                const float a=std::fmod(float(t)/lifetime+unit(),1.f);
                const float radius=std::sqrt(unit())*(dust ? .75f*a : smoke ? .1f+a*.31f : .31f);
                const float height=dust ? .17f : steam ? 1.4f+unit()*1.2f : .7f+unit()*.85f;
                const float swirl=phase+a*6+float(t)*2;
                const float drift=a*(.11f*std::sin(swirl)+.16f*std::sin(float(t)*3+a*2));
                V point(radius*std::cos(phase)+drift,a*height,radius*std::sin(phase));
                const float fade=envelope*std::sin(Ogre::Math::PI*a);
                if (smoke || dust) {
                    const float size=smoke ? .095f+.28f*a : .028f+.055f*a;
                    V colour = steam ? V(.82f,.82f,.84f) : smoke ? V(.22f,.215f,.23f) : V(.66f,.46f,.28f);
                    if (tint.x >= 0) colour = tint;
                    plume(point,up*size,size,colour,fade*(steam ? .09f : .13f));
                } else if (fire) {
                    point.x*=1-.6f*a;
                    const float size=(.06f+.1f*unit())*(1-.75f*a);
                    plume(point,V(drift*.32f,size*1.85f,0),size,V(1,.12f+.62f*(1-a)*(1-a),.03f),fade*.29f);
                } else {
                    if (magic) { point.x=.32f*std::cos(swirl); point.z=.32f*std::sin(swirl); }
                    const float size=.003f+unit()*.007f;
                    plume(point,V(.01f*std::sin(swirl),size*2.4f,0),size,
                          magic ? V(.29f,.62f,1) : V(1,.24f+.4f*(1-a),.04f),fade);
                }
            }
        }
        sparks->end();
    }
};

using View = ModelTurntableRenderer::CameraShot;

// Render one isolated depth layer per object only when instance labels are requested.
// The closest surface wins. Labels and poses use the same object order as the scene.
struct Conditioning {
    std::vector<float> nearest;
    QImage labels;

    bool layer(int id, int w, int h, const std::vector<float> &z)
    {
        if (z.empty()) return false;
        if (id == 0) {
            labels = QImage(w,h,QImage::Format_Grayscale16);
            if (labels.isNull()) return false;
            labels.fill(0);
            nearest.assign(z.size(),std::numeric_limits<float>::max());
        }
        for (int y=0;y<h;++y) {
            auto row = reinterpret_cast<quint16 *>(labels.scanLine(y));
            for (int x=0;x<w;++x) {
                const int i=y*w+x;
                if (z[i]<nearest[i]) { nearest[i]=z[i]; row[x]=id+1; }
            }
        }
        return true;
    }

    static QJsonArray xyz(const Ogre::Vector3 &v) { return {v.x,v.y,v.z}; }
    static QJsonArray rotation(const Ogre::Quaternion &q) { return {q.w,q.x,q.y,q.z}; }

    bool save(const QDir &dir, int frame, int fps, int w, int h, const View &eye,
              const Stage &stage, const std::vector<float> &z, const QString &camera)
    {
        if (z.empty()) return false;
        const auto suffix=QString("_%1").arg(frame,6,10,QChar('0'));
        QImage depth(w,h,QImage::Format_Grayscale16), normals(w,h,QImage::Format_RGB32);
        if (depth.isNull() || normals.isNull()) return false;
        const float pixel=2*std::tan(Ogre::Degree(eye.fovYDegrees*.5f).valueRadians())/h;
        auto point=[&](int x,int y) {
            return Ogre::Vector3((x+.5f-w*.5f)*pixel,(h*.5f-y-.5f)*pixel,-1)*z[y*w+x];
        };
        for (int y=0;y<h;++y) {
            auto d=reinterpret_cast<quint16 *>(depth.scanLine(y));
            auto n=reinterpret_cast<QRgb *>(normals.scanLine(y));
            auto mask=reinterpret_cast<quint16 *>(labels.scanLine(y));
            for (int x=0;x<w;++x) {
                const float distance=z[y*w+x];
                if (distance>=eye.farClip*.999f || !std::isfinite(distance)) {
                    d[x]=mask[x]=0; n[x]=0; continue;
                }
                d[x]=quint16(std::clamp(std::round(distance*1000.f),1.f,65535.f));
                const auto p=point(x,y);
                auto tangent=[&](int dx,int dy) {
                    if ((!x && dx) || (!y && dy)) return point(x+dx,y+dy)-p;
                    auto a=p-point(x-dx,y-dy);
                    if (x+dx>=w || y+dy>=h) return a;
                    auto b=point(x+dx,y+dy)-p;
                    return std::abs(a.z)<std::abs(b.z) ? a : b;
                };
                auto normal=tangent(0,1).crossProduct(tangent(1,0)).normalisedCopy();
                n[x]=qRgb(qRound(127.5*(normal.x+1)),qRound(127.5*(normal.y+1)),qRound(127.5*(normal.z+1)));
            }
        }
        auto png=[&](const QString &name,const QImage &image) {
            QSaveFile file(dir.filePath(name+suffix+".png"));
            return file.open(QIODevice::WriteOnly) && image.save(&file,"PNG") && file.commit();
        };
        if (!png("depth",depth) || !png("normal",normals) || !png("mask",labels)) return false;
        QJsonArray objects;
        for (const auto &actor : stage.actors) {
            QJsonArray joints;
            for (auto *mesh : actor.meshes) {
                if (!mesh->hasSkeleton()) continue;
                auto *skeleton=mesh->getSkeleton();
                for (unsigned short j=0;j<skeleton->getNumBones();++j) {
                    auto *bone=skeleton->getBone(j);
                    joints.append(QJsonObject{{"name",QString::fromStdString(bone->getName())},
                        {"position",xyz(mesh->getParentSceneNode()->_getFullTransform()*bone->_getDerivedPosition())},
                        {"orientation",rotation(mesh->getParentSceneNode()->_getDerivedOrientation()*bone->_getDerivedOrientation())}});
                }
                break;
            }
            objects.append(QJsonObject{{"id",actor.spec["id"]},{"label",int(objects.size()+1)},
                {"position",xyz(actor.root->_getDerivedPosition())},{"orientation",rotation(actor.root->_getDerivedOrientation())},
                {"bones",joints}});
        }
        QJsonObject data{{"version",1},{"frame",frame},{"fps",fps},{"camera",camera},{"position",xyz(eye.position)},
            {"orientation",rotation(eye.orientation)},{"fovY",eye.fovYDegrees},{"width",w},{"height",h},{"objects",objects}};
        QSaveFile file(dir.filePath("pose"+suffix+".json"));
        auto bytes=QJsonDocument(data).toJson(QJsonDocument::Compact);
        return file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.commit();
    }
};

// Integrate density through bounded world-space plumes. The depth buffer
// clips each ray at the nearest opaque surface. No previous-frame history.
void compositeVolumes(QImage &image, const std::vector<float> &depth, const View &eye,
                      const QList<Effect> &effects, int frame, int fps)
{
    using V=Ogre::Vector3;
    if (depth.empty()) return;
    const int w=image.width(), h=image.height();
    const float pixel=2*std::tan(Ogre::Degree(eye.fovYDegrees*.5f).valueRadians())/h;
    const auto inverse=eye.orientation.Inverse();
    const bool linear=image.format()==QImage::Format_RGBA32FPx4;
    if (!linear) image=image.convertToFormat(QImage::Format_RGBA8888);
    struct Plume { V center; float age,phase; bool fire; };
    std::vector<Plume> plumes;
    for (const auto &e:effects) {
        const float age=(frame-e.frame)/float(fps);
        const bool fire=e.type=="fire";
        if (age<0 || age>=1.5f || (!fire && e.type!="smoke")) continue;
        auto center=e.node->_getDerivedPosition()+V::UNIT_Y*(fire ? .3f : .3f+age*.65f);
        plumes.push_back({inverse*(center-eye.position),age,e.event["seed"].toInt(1)*.07f,fire});
    }
    std::sort(plumes.begin(),plumes.end(),[](const auto &a,const auto &b){return a.center.z<b.center.z;});
    for (const auto &p:plumes) {
        const float reach=p.fire ? .46f : .48f+.19f*p.age;
        const float distance=-p.center.z;
        if (distance<=eye.nearClip+reach) continue;
        const float radius=reach/(pixel*(distance-reach));
        const float cx=w*.5f+p.center.x/(distance*pixel), cy=h*.5f-p.center.y/(distance*pixel);
        if (cx+radius<0 || cx-radius>w || cy+radius<0 || cy-radius>h) continue;
        const float fade=std::min({1.f,p.age*9,(1.5f-p.age)*3});
        const float time=p.age*(p.fire ? 12.f : 4.f);
        for (int y=std::max(0,int(cy-radius));y<std::min(h,int(cy+radius)+1);++y) {
            auto *row=image.scanLine(y);
            for (int x=std::max(0,int(cx-radius));x<std::min(w,int(cx+radius)+1);++x) {
                const V ray((x+.5f-w*.5f)*pixel,(h*.5f-y-.5f)*pixel,-1);
                const float inv=1/ray.squaredLength();
                const float mid=ray.dotProduct(p.center)*inv;
                const float r2=reach*reach-(ray*mid-p.center).squaredLength();
                if (r2<=0) continue;
                const float span=std::sqrt(r2*inv);
                const float begin=mid-span, end=std::min(mid+span,depth[y*w+x]);
                if (end<=begin) continue;
                const float step=(end-begin)/14;
                float density=0;
                for (int k=0;k<14;++k) {
                    const V v=eye.orientation*(ray*(begin+(k+.5f)*step)-p.center)/reach;
                    const float wave=std::sin(6*v.y-time+p.phase+3*v.z);
                    const float width=p.fire ? .36f-.18f*v.y : .67f+.16f*v.y;
                    const float dx=v.x+.14f*wave, dz=v.z+.11f*std::cos(v.y*8-time);
                    const float core=1-v.y*v.y-(dx*dx+dz*dz)/(width*width);
                    if (core>0) density+=core*step*(.78f+.22f*std::sin(18*v.x+12*v.z-time+wave));
                }
                const float opacity=fade*(1-std::exp(-density*(p.fire ? 7.f : 1.5f)));
                const V tint=p.fire ? V(255,65+149*opacity,17+59*opacity) : V(121,120,132);
                if (linear) {
                    auto *rgb=reinterpret_cast<float *>(row)+4*x;
                    for (int c=0;c<3;++c) {
                        const float value=tint[c]/255.f;
                        const float target=p.fire ? std::max(rgb[c],3.f*value*value) : value*value;
                        rgb[c]+=opacity*(target-rgb[c]);
                    }
                    continue;
                }
                auto *rgb=row+4*x;
                for (int c=0;c<3;++c) {
                    const float target=p.fire ? std::max(float(rgb[c]),tint[c]) : tint[c];
                    rgb[c]=uchar(rgb[c]+opacity*(target-rgb[c]));
                }
            }
        }
    }
}

// Single screen-space diffuse bounce. Gather only from the original lit
// frame, rejecting remote surfaces and samples behind the receiver plane.
void bounceLight(QImage &frame, const std::vector<float> &z, const View &eye, float strength)
{
    using V=Ogre::Vector3;
    const int w=frame.width(), h=frame.height();
    if (strength<=0 || z.size()!=size_t(w)*h) return;
    const float pixel=2*std::tan(Ogre::Degree(eye.fovYDegrees*.5f).valueRadians())/h;
    const QImage source=frame;
    const auto *input=reinterpret_cast<const float *>(source.constBits());
    const auto stride=source.bytesPerLine()/sizeof(float);
    auto point=[&](int x,int y) {
        return V((x+.5f-w*.5f)*pixel,(h*.5f-y-.5f)*pixel,-1)*z[y*w+x];
    };
    std::array<QPoint,24> taps;
    for (int i=0;i<24;++i) {
        const float r=std::max(2.f,h*.125f*std::pow((i+1)/24.f,1.6f));
        taps[i]=QPoint(qRound(r*std::cos(2.4*i)),qRound(r*std::sin(2.4*i)));
    }
    for (int y=1;y<h-1;++y) {
        auto *row=reinterpret_cast<float *>(frame.scanLine(y));
        for (int x=1;x<w-1;++x) {
            const auto p=point(x,y);
            if (-p.z>=eye.farClip*.999f) continue;
            auto tangent=[&](int dx,int dy) {
                const auto a=p-point(x-dx,y-dy), b=point(x+dx,y+dy)-p;
                return std::abs(a.z)<std::abs(b.z) ? a : b;
            };
            const auto n=tangent(0,1).crossProduct(tangent(1,0)).normalisedCopy();
            V light=V::ZERO;
            const float radius=-p.z*pixel*h*.24f;
            for (auto tap:taps) {
                const int u=x+tap.x(), v=y+tap.y();
                if (u<0 || u>=w || v<0 || v>=h) continue;
                const auto delta=point(u,v)-p;
                const float cosine=n.dotProduct(delta);
                if (cosine<=0 || delta.squaredLength()>=radius*radius) continue;
                const float distance=delta.length();
                const auto *rgb=input+stride*v+4*u;
                light+=V(rgb[0],rgb[1],rgb[2])*(cosine/distance*(1-distance/radius));
            }
            for (int c=0;c<3;++c) {
                float &value=row[4*x+c];
                value+=strength*std::min(1.f,std::sqrt(value)+.08f)*light[c]/24.f;
            }
        }
    }
}

struct ShadowMap {
    View light;
    std::vector<float> depth;

    // Reconstruct each visible surface in the light's camera. Filter depth
    // comparisons, not depths, so silhouettes soften without bleeding.
    void project(const View &eye, QImage &frame, const std::vector<float> &z, float strength) const
    {
        if (depth.empty() || z.empty()) return;
        const int w=frame.width(), h=frame.height();
        const float pixel = 2*std::tan(Ogre::Degree(eye.fovYDegrees*.5f).valueRadians())/h;
        const float focal = h/(2*std::tan(Ogre::Degree(light.fovYDegrees*.5f).valueRadians()));
        const auto inverse = light.orientation.Inverse();
        const auto center = inverse*(eye.position-light.position);
        const auto basis = inverse*eye.orientation;
        const auto dx = basis*Ogre::Vector3(pixel,0,0);
        const float radius = std::max(1.f,h/540.f);
        const bool linear=frame.format()==QImage::Format_RGBA32FPx4;
        if (!linear) frame = frame.convertToFormat(QImage::Format_RGBA8888);
        for (int y=0;y<h;++y) {
            auto *row = frame.scanLine(y);
            const auto start = basis*Ogre::Vector3((.5f-w*.5f)*pixel,(h*.5f-y-.5f)*pixel,-1);
            for (int x=0;x<w;++x) {
                const auto point = center+(start+dx*float(x))*z[y*w+x];
                if (point.z>=-light.nearClip) continue;
                const float u = w*.5f-point.x*focal/point.z;
                const float v = h*.5f+point.y*focal/point.z;
                const float edge = std::min({u,v,w-u,h-v});
                const int extent=linear ? 2 : 1;
                if (edge<radius*extent+1) continue;
                const float bias = -point.z*(radius*1.65f/focal+.00045f);
                int blocked = 0;
                for (int j=-extent;j<=extent;++j)
                    for (int k=-extent;k<=extent;++k)
                        if (depth[int(v+j*radius)*w+int(u+k*radius)] < -point.z-bias) ++blocked;
                const float attenuation=1-strength*(blocked/(linear ? 25.f : 9.f))*std::min(1.f,edge/(h*.08f));
                if (linear) {
                    auto *rgb=reinterpret_cast<float *>(row)+4*x;
                    for (int c=0;c<3;++c) rgb[c]*=attenuation;
                } else {
                    auto *p=row+4*x;
                    for (int c=0;c<3;++c) p[c]=uchar(p[c]*attenuation);
                }
            }
        }
    }
};

// Smoothstep between time-keyed values (seconds), holding the ends.
double timedValue(const QJsonArray &keys, const char *field, double t, double fallback)
{
    if (keys.isEmpty()) return fallback;
    auto left = keys.first().toObject();
    if (t <= left["time"].toDouble()) return left[field].toDouble(fallback);
    for (const auto &v : keys) {
        const auto right = v.toObject();
        if (t <= right["time"].toDouble()) {
            const double span = right["time"].toDouble()-left["time"].toDouble();
            double u = span > 0 ? (t-left["time"].toDouble())/span : 1;
            u = u*u*(3-2*u);
            return left[field].toDouble(fallback)+(right[field].toDouble(fallback)-left[field].toDouble(fallback))*u;
        }
        left = right;
    }
    return left[field].toDouble(fallback);
}

// Tracking target: an object (optionally one of its bones) plus an offset.
Ogre::Vector3 cameraTarget(const Stage &stage, const QJsonObject &camera, Ogre::Vector3 target)
{
    for (const auto &a : stage.actors) {
        if (a.spec["id"] != camera["track"]) continue;
        target = a.root->_getDerivedPosition();
        const auto bone = camera["trackBone"].toString().toStdString();
        for (auto *mesh : a.meshes)
            if (!bone.empty() && mesh->hasSkeleton() && mesh->getSkeleton()->hasBone(bone)) {
                target = mesh->getParentNode()->_getFullTransform()*mesh->getSkeleton()->getBone(bone)->_getDerivedPosition();
                break;
            }
    }
    return target + vector(camera["targetOffset"]);
}

// Procedural shake: a constant handheld drift plus "shake" events, as a small
// rotation. Sums of seeded sines, so any frame is reproducible on a seek.
Ogre::Quaternion cameraShake(const QJsonObject &camera, const QJsonObject &scene,
                             double t, int rate, int fps, int frame)
{
    const auto shake = camera["shake"].toObject();
    double amplitude = shake["amplitude"].toDouble();
    double frequency = shake["frequency"].toDouble(1.2);
    for (const auto &entry : scene["events"].toArray()) {
        const auto e = entry.toObject();
        if (e["type"] != "shake" && !(e["type"]=="impact" && e.contains("shake"))) continue;
        const double age = double(frame-QtMesh::eventFrame(e["frame"].toInt(),rate,fps))/fps;
        const double duration = e["duration"].toDouble(.6);
        if (age < 0 || age > duration) continue;
        const double strength = e["type"]=="shake" ? e["strength"].toDouble(1) : e["shake"].toDouble();
        amplitude += strength*std::exp(-4*age/duration)*(1-age/duration);
        frequency = std::max(frequency, 9.0);
    }
    if (amplitude <= 0) return Ogre::Quaternion::IDENTITY;
    const auto seed = std::uint32_t(shake["seed"].toInt(7));
    auto wave = [&](std::uint32_t axis) {
        double v = 0;
        for (std::uint32_t k = 0; k < 3; ++k) {
            const double f = frequency*(1+.73*k), phase = 3.14159*(1+QtMesh::Audio::jitter(seed,axis,k));
            v += std::sin(2*3.14159*f*t+phase)/(1+k);
        }
        return v/1.83;
    };
    const float yaw = float(amplitude*wave(1)), pitch = float(amplitude*wave(2)), roll = float(.4*amplitude*wave(3));
    return Ogre::Quaternion(Ogre::Degree(yaw),Ogre::Vector3::UNIT_Y)*Ogre::Quaternion(Ogre::Degree(pitch),Ogre::Vector3::UNIT_X)
         * Ogre::Quaternion(Ogre::Degree(roll),Ogre::Vector3::UNIT_Z);
}

// Sound cues for the whole scene at its authored rate: footstep contacts,
// clip markers and scene sounds, with seeded variation and a pan/attenuation
// relative to the active camera. Analysing every scene frame (not only the
// rendered window) keeps contact detection and variation indices identical
// for any take range, seek or partial render.
QJsonArray sceneAudioCues(Stage &stage, const QJsonObject &scene, const QDir &assets, int rate,
                          const QString &cameraOverride = {})
{
    bool wanted = !scene["sounds"].toArray().isEmpty();
    for (const auto &a : stage.actors)
        wanted |= a.spec.contains("footsteps") || !a.spec["clipSounds"].toArray().isEmpty();
    if (!wanted) return {};
    const int frames = scene["frames"].toInt(120);
    struct Frame { Ogre::Vector3 eye, right; QList<Ogre::Vector3> roots; QList<QList<float>> feet; QList<QList<Ogre::Vector3>> footPoints;
                   QList<QMap<QString,float>> clips; };
    std::vector<Frame> samples(size_t(frames)+1);
    QList<QStringList> footBones;
    for (const auto &a : stage.actors) {
        QStringList bones;
        for (const auto &b : a.spec["footsteps"].toObject()["bones"].toArray()) bones << b.toString();
        if (bones.isEmpty() && a.spec.contains("footsteps")) bones = {"LeftFoot","RightFoot"};
        footBones << bones;
    }
    for (int f=0; f<=frames; ++f) {
        const double t = double(f)/rate;
        stage.pose(t, rate);
        auto &sample = samples[size_t(f)];
        QJsonObject camera;
        // Pan follows the camera the take renders through: a --camera override
        // replaces the scene's cuts, exactly as in the picture.
        auto active = cameraOverride.isEmpty() ? scene["camera"].toString() : cameraOverride;
        if (cameraOverride.isEmpty())
            for (const auto &entry : scene["cuts"].toArray()) {
                if (entry.toObject()["frame"].toInt() > f) break;
                active = entry.toObject()["camera"].toString();
            }
        for (const auto &v : scene["cameras"].toArray()) if (v.toObject()["id"]==active) camera = v.toObject();
        CameraObjects::Path track;
        Ogre::Vector3 target(0,1,0);
        sample.eye = Ogre::Vector3(0,1.6f,5);
        if (CameraObjects::parsePath(camera["path"].toString(), &track, nullptr)) {
            track.interp = camera["spline"].toBool() ? CameraObjects::Interp::Spline : camera["linear"].toBool() ? CameraObjects::Interp::Linear : CameraObjects::Interp::Smooth;
            CameraObjects::evaluate(track, float(t), &sample.eye, &target);
        }
        target = cameraTarget(stage, camera, target);
        sample.right = CameraObjects::lookAt(sample.eye, target)*Ogre::Vector3::UNIT_X;
        for (int k=0; k<stage.actors.size(); ++k) {
            const auto &a = stage.actors[k];
            sample.roots << a.root->_getDerivedPosition();
            QList<float> heights;
            QList<Ogre::Vector3> points;
            for (const auto &name : footBones[k]) {
                Ogre::Vector3 p = a.root->_getDerivedPosition();
                for (auto *mesh : a.meshes)
                    if (mesh->hasSkeleton() && mesh->getSkeleton()->hasBone(name.toStdString())) {
                        p = mesh->getParentNode()->_getFullTransform()*mesh->getSkeleton()->getBone(name.toStdString())->_getDerivedPosition();
                        break;
                    }
                heights << p.y;
                points << p;
            }
            sample.feet << heights;
            sample.footPoints << points;
            QMap<QString,float> clips;
            for (auto *mesh : a.meshes) {
                auto *states = mesh->getAllAnimationStates();
                if (!states) continue;
                for (const auto &[name, state] : states->getAnimationStates())
                    // Any contributing clip counts, so a mark inside a crossfade is not missed.
                    if (state->getEnabled() && state->getWeight() > .01f) clips[QString::fromStdString(name)] = state->getTimePosition();
                break;
            }
            sample.clips << clips;
        }
    }
    QJsonArray cues;
    auto spatial = [&](const QJsonObject &o, const Ogre::Vector3 &p, int f, double &gain, double &pan) {
        const auto &s = samples[size_t(std::clamp(f,0,frames))];
        if (!o["spatial"].toBool(true)) { pan = 0; return; }
        auto d = p - s.eye;
        const float distance = std::max(.01f, d.normalise());
        pan = std::clamp(double(d.dotProduct(s.right)), -1., 1.)*o["panWidth"].toDouble(.85);
        const double reference = o["reference"].toDouble(4);
        gain *= std::min(1.0, reference/std::max<double>(distance, reference*.25));
    };
    auto addCue = [&](const QJsonObject &o, int f, const Ogre::Vector3 &p, std::uint32_t source, std::uint32_t index,
                    std::function<Ogre::Vector3(int)> follow = {}) {
        auto files = o["files"].toArray();
        if (o.contains("file")) files.append(o["file"]);
        if (files.isEmpty()) return;
        const auto seed = std::uint32_t(o["seed"].toInt(int(source)+1));
        const int pick = int((QtMesh::Audio::jitter(seed,index,1)+1)/2*files.size()) % files.size();
        const double varied = o["volume"].toDouble(1)*std::pow(10.0, QtMesh::Audio::jitter(seed,index,2)*o["volumeJitter"].toDouble()/20);
        double gain = varied;
        const double pitch = o["pitch"].toDouble(1)*std::pow(2.0, QtMesh::Audio::jitter(seed,index,3)*o["pitchJitter"].toDouble()/12);
        double pan = 0;
        spatial(o, p, f, gain, pan);
        QJsonObject cue{{"time", double(f)/rate}, {"file", QDir::cleanPath(assets.absoluteFilePath(files[pick].toString()))},
                        {"gain", gain}, {"pan", pan}, {"pitch", pitch}, {"kind", o["kind"].toString("effects")}};
        if (o.contains("duration")) cue["duration"] = o["duration"];
        if (o["loop"].toBool()) cue["loop"] = true;
        if (o.contains("fadeIn")) cue["fadeIn"] = o["fadeIn"];
        if (o.contains("fadeOut")) cue["fadeOut"] = o["fadeOut"];
        // A long sound on a moving emitter follows it with gain and pan automation.
        const double length = o["duration"].toDouble(0);
        if (follow && length > .4 && o["spatial"].toBool(true)) {
            QJsonArray gains, pans;
            const double base = varied;
            const int steps = int(std::floor(length / .1 + 1e-6));
            for (int step = 0; step <= steps; ++step) {
                const double s = step * .1;
                const int g = f + int(std::lround(s*rate));
                double gk = base, pk = 0;
                spatial(o, follow(std::clamp(g,0,frames)), g, gk, pk);
                gains.append(QJsonObject{{"time", double(f)/rate+s}, {"volume", gk}});
                pans.append(QJsonObject{{"time", double(f)/rate+s}, {"volume", pk}});
            }
            cue["keys"] = gains;
            cue["panKeys"] = pans;
            cue["gain"] = 1.0;
        }
        cues.append(cue);
    };
    const auto sounds = scene["sounds"].toArray();
    for (int n=0; n<sounds.size(); ++n) {
        const auto o = sounds[n].toObject();
        int emitter = -1;
        for (int k=0;k<stage.actors.size();++k) if (stage.actors[k].spec["id"]==o["emitter"]) emitter = k;
        // Keep the authored frame for timing (a sound may start after the last analysed
        // frame); only the pose lookups are clamped.
        const int f = std::max(0, o["frame"].toInt());
        const auto at = [&](int g) {
            return emitter<0 ? vector(o["position"])
                             : samples[size_t(std::clamp(g,0,frames))].roots[emitter]+vector(o["position"]);
        };
        addCue(o, f, at(f), std::uint32_t(1000+n), 0, at);
    }
    for (int k=0; k<stage.actors.size(); ++k) {
        const auto &a = stage.actors[k];
        const auto steps = a.spec["footsteps"].toObject();
        for (int b=0; !footBones[k].isEmpty() && b<footBones[k].size(); ++b) {
            float lo = 1e9f, hi = -1e9f;
            for (const auto &s : samples) { lo = std::min(lo, s.feet[k][b]); hi = std::max(hi, s.feet[k][b]); }
            const float range = hi-lo;
            if (range < float(steps["minLift"].toDouble(.03))) continue; // standing still
            const float down = lo + std::max(.012f, .2f*range), up = lo + std::max(.035f, .45f*range);
            bool lifted = samples[0].feet[k][b] > down;
            std::uint32_t count = 0;
            for (int f=1; f<=frames; ++f) {
                const float h = samples[size_t(f)].feet[k][b];
                if (lifted && h < down) {
                    lifted = false;
                    auto o = steps;
                    if (!o.contains("seed")) o["seed"] = k*31+b+1;
                    addCue(o, f, samples[size_t(f)].footPoints[k][b], std::uint32_t(k), count++ * 2 + std::uint32_t(b));
                } else if (!lifted && h > up) lifted = true;
            }
        }
        const auto marks = a.spec["clipSounds"].toArray();
        for (int m=0; m<marks.size(); ++m) {
            const auto o = marks[m].toObject();
            const auto clip = o["clip"].toString();
            const float mark = float(o["time"].toDouble());
            std::uint32_t count = 0;
            for (int f=1; f<=frames; ++f) {
                const auto &now = samples[size_t(f)].clips[k], &before = samples[size_t(f-1)].clips[k];
                if (!now.contains(clip) || !before.contains(clip)) continue;
                const float a0 = before.value(clip), a1 = now.value(clip);
                const bool crossed = a1 >= a0 ? (mark > a0 && mark <= a1) : (mark > a0 || mark <= a1);
                if (crossed) addCue(o, f, samples[size_t(f)].roots[k] + Ogre::Vector3(0,1,0), std::uint32_t(5000+k*64+m), count++);
            }
        }
    }
    return cues;
}

QString run(int argc, char **argv)
{
    QString path;
    QMap<QString, QString> args;
    const QStringList flags{"--output","--camera","--fps","--start","--end","--resolution","--cancel-file","--passes","--asset-root",
                            "--crf","--preset","--supersample"};
    for (int i = 1; i < argc; ++i) {
        QString key = QString::fromLocal8Bit(argv[i]);
        if (key == "render-scene" || key == "--cli" || key == "--verbose" || key == "--no-telemetry") continue;
        if (key == "-o") key = "--output";
        if (flags.contains(key) && i + 1 < argc) args[key] = QString::fromLocal8Bit(argv[++i]);
        else if (path.isEmpty() && !key.startsWith('-')) path = key;
        else return "Invalid or incomplete argument: " + key;
    }
    QElapsedTimer total;
    total.start();
    QJsonObject scene;
    // An immutable Studio snapshot retains paths relative to its original document.
    const QDir assets(args.value("--asset-root",QFileInfo(path).absolutePath()));
    QString error = read(path,scene,assets.absolutePath());
    if (!error.isEmpty()) return error;
    {
        const QJsonObject authored = scene;
        error = QtMesh::expandScene(authored, scene);
        if (!error.isEmpty()) return error;
    }
    const int rate = scene["fps"].toInt(24);
    const auto cameraId = args.value("--camera", scene["camera"].toString());
    QJsonObject camera;
    for (auto v : scene["cameras"].toArray())
        if (v.toObject()["id"] == cameraId) camera = v.toObject();
    if (camera.isEmpty()) return "Unknown camera: " + cameraId;
    CameraObjects::Path track;
    if (!CameraObjects::parsePath(camera["path"].toString(), &track, &error)) return error;
    track.interp = camera["spline"].toBool() ? CameraObjects::Interp::Spline : camera["linear"].toBool() ? CameraObjects::Interp::Linear : CameraObjects::Interp::Smooth;
    const auto size = args.value("--resolution","640x360").split('x');
    const int w = size.value(0).toInt(), h = size.value(1).toInt();
    const int fps = args.value("--fps",QString::number(scene["fps"].toInt(24))).toInt();
    bool ok;
    const int start = args.value("--start","0").toInt(&ok);
    if (fps<1 || fps>240) return "Invalid fps";
    const int duration=std::max(1,QtMesh::eventFrame(scene["frames"].toInt(120),rate,fps));
    const int end = args.value("--end",QString::number(duration)).toInt();
    if (!ok || start < 0 || end <= start || end - start > 10000
        || size.size() != 2 || w < 16 || h < 16 || w > 8192 || h > 8192 || w%2 || h%2)
        return "Invalid frame range, fps or resolution (even dimensions required)";
    if (args.value("--output").isEmpty()) return "Missing --output directory or .mp4";
    const auto out = QFileInfo(args["--output"]).absoluteFilePath();
    if (out.endsWith(".mp4",Qt::CaseInsensitive) && QFileInfo::exists(out)) return "Output movie already exists";
    const bool movie = out.endsWith(".mp4", Qt::CaseInsensitive);
    QDir dir(movie ? out + ".frames" : out);
    if (!dir.mkpath(".")) return "Cannot create frame directory";
    const auto cancelled = [&] { return QFileInfo::exists(args.value("--cancel-file")); };
    if (!args.value("--cancel-file").isEmpty() && cancelled()) return "Cancelled";
    // A GPU trace call can block without returning to the cancellation checks.
    // Honour the cancel marker anyway: after a grace period, end the worker
    // (complete frames already written are kept).
    CancelWatchdog watchdog(args.value("--cancel-file"));
    const auto look = scene["look"].toObject();
    const auto environment = look["environment"].toString();
    Stage stage;
    error = stage.load(scene,assets);
    if (!error.isEmpty()) return error;
    Ogre::ColourValue ambient(0,0,0,0);
    if (!environment.isEmpty()) {
        auto *hdr = HDREnvironmentManager::getSingleton();
        if (!hdr->loadEnvironment(environment)) return "Cannot load HDR environment: " + environment;
        QElapsedTimer timer;
        timer.start();
        while (!hdr->isIblReady() && timer.elapsed()<30000) {
            if (args.contains("--cancel-file") && cancelled()) return "Cancelled";
            QCoreApplication::processEvents();
            QThread::msleep(10);
        }
        if (!hdr->isIblReady()) return "HDR lighting precomputation failed or timed out";
        if (look.contains("reflections") || !stage.reflectionOverrides.isEmpty()) {
            const float energy=look["reflections"].toDouble();
            for (auto *entity : stage.entities)
                for (unsigned j=0;j<entity->getNumSubEntities();++j) {
                    const auto material=entity->getSubEntity(j)->getMaterial();
                    if (material && material->getNumTechniques() && material->getTechnique(0)->getNumPasses()
                        && (look.contains("reflections") || stage.reflectionOverrides.contains(material->getName())))
                        RTShaderHelper::setPbrEnvIntensity(material->getTechnique(0)->getPass(0),
                            stage.reflectionOverrides.value(material->getName(),energy));
                }
        }
        RTShaderHelper::refreshAllPbrMaterialsForHdr();
        // Legacy materials do not implement IBL. Approximate the environment
        // with six directional lobes, kept separate from the authored rig.
        const float fill = look["fill"].toDouble(.5);
        auto *sm = Manager::getSingleton()->getSceneMgr();
        const Ogre::Vector3 axes[]{Ogre::Vector3::UNIT_X,Ogre::Vector3::UNIT_Y,Ogre::Vector3::UNIT_Z};
        // Directional lights sort ahead of nearby point lights in Ogre's
        // limited light list. An ambient average leaves the rig its full budget.
        const bool ambientFill=look["ambientFill"].toBool();
        // Path tracing samples the HDR directly when a path escapes. Proxy
        // lights there would count the environment twice and cast false shadows.
        const bool pathTraced=look["tracing"].toString()=="path";
        for (int i=0; i<6 && fill>0 && !pathTraced; ++i) {
            const auto rgb = hdr->faceRadiance(i);
            auto compress = [fill](float c) {return fill*c/(1+std::max(0.f,c));};
            if (ambientFill) {
                ambient.r+=compress(rgb.r)/6;
                ambient.g+=compress(rgb.g)/6;
                ambient.b+=compress(rgb.b)/6;
                continue;
            }
            auto *light = sm->createLight();
            light->setType(Ogre::Light::LT_DIRECTIONAL);
            light->setCastShadows(false);
            light->setSpecularColour(0,0,0);
            light->setDiffuseColour(compress(rgb.r),compress(rgb.g),compress(rgb.b));
            auto *node = sm->getRootSceneNode()->createChildSceneNode();
            node->attachObject(light);
            node->setDirection(axes[i/2]*(i%2 ? 1.f : -1.f));
        }
        RTShaderHelper::invalidateShadergenScheme();
    }
    QList<Effect> events;
    for (auto event : QtMesh::orderedEvents(scene)) {
        Effect effect(event.toObject(), rate, fps);
        for (const auto &actor : stage.actors)
            if (actor.spec["id"] == effect.event["emitter"]) effect.emitter = actor.root;
        events.append(effect);
    }
    const auto cues = sceneAudioCues(stage, scene, assets, rate, args.value("--camera"));
    if (!cues.isEmpty()) {
        QSaveFile sheet(dir.filePath("cues.json"));
        const auto bytes = QJsonDocument(QJsonObject{{"version",1},{"rate",rate},{"cues",cues}}).toJson();
        if (!sheet.open(QIODevice::WriteOnly) || sheet.write(bytes)!=bytes.size() || !sheet.commit())
            return "Cannot write audio cues";
    }
    int factor = scene["quality"] == "fine" ? 2 : 1;
    // An explicit offline supersampling factor (final renders) overrides the scene's preview quality.
    const int limit = args.contains("--supersample") ? 4096 : 2048;
    if (args.contains("--supersample")) factor = std::clamp(args["--supersample"].toInt(), 1, 2);
    if (factor == 2 && (w > limit || h > limit)) {
        std::fprintf(stderr, "Supersampling limited to %d per dimension. Using standard sampling.\n", limit);
        factor = 1;
    }
    const float bounce=look["bounce"].toDouble();
    const Look grade(look);
    const auto tracing=look["tracing"].toString("raster");
    const bool trace=tracing!="raster";
    TraceScene rays;
    rays.density=float(look["traceDensity"].toDouble());
    rays.sampleLights=look["sampleEmitters"].toBool();
    rays.normalMaps=look["traceNormals"].toBool();
    rays.adaptive=look["adaptiveSampling"].toBool();
    RenderCore::parseDenoiseMethod(look["traceDenoise"].toString("filter").toStdString(),rays.denoiseMethod);
    rays.scatterSteps=look["traceScatterSteps"].toInt(1);
    rays.volumeBounces=look["traceVolumeBounces"].toInt(0);
    if (tracing=="path") parseTraceVolume(look["traceVolume"],&rays.volume);
    if (trace) rays.selectBackend(look["traceBackend"].toString("auto"));
    if (tracing=="path" && !environment.isEmpty())
        rays.setEnvironment(HDREnvironmentManager::getSingleton()->cubemap(),look["fill"].toDouble(.5));
    const bool linearRequested=trace || look["linearLight"].toBool() || bounce>0 || grade.contrast!=1;
    Look finish=grade;
    finish.exposure=0;
    finish.curve="Off";
    const float shutter = look["shutter"].toDouble();
    const int samples = shutter>0 ? 3 : 1;
    const bool auxiliary=args.value("--passes")=="all";
    if (args.contains("--passes") && !auxiliary) return "Use --passes all for conditioning";
    if (auxiliary && (stage.actors.isEmpty() || stage.actors.size()>65535)) return "Invalid mask object count";
    const int layers=auxiliary ? int(stage.actors.size()) : 0;
    // Directional tracks drive the soft-shadow views; point tracks are local lamps.
    QJsonArray lamps, points;
    for (const auto &entry : scene["lightTracks"].toArray())
        (entry.toObject()["type"].toString("directional")=="point" ? points : lamps).append(entry);
    QList<Ogre::Light *> animated, lamps3d;
    for (int i=0;i<lamps.size()+points.size();++i) {
        auto *sm=Manager::getSingleton()->getSceneMgr();
        auto *light=sm->createLight();
        light->setType(i<lamps.size() ? Ogre::Light::LT_DIRECTIONAL : Ogre::Light::LT_POINT);
        light->setCastShadows(false);
        sm->getRootSceneNode()->createChildSceneNode()->attachObject(light);
        (i<lamps.size() ? animated : lamps3d).append(light);
    }
    // Deterministic flicker: a seeded value per tick of the flicker rate, smoothed.
    auto flicker = [](const QJsonObject &lamp, double t) {
        const auto f = lamp["flicker"].toObject();
        const double amount = f["amount"].toDouble();
        if (amount <= 0) return 1.0;
        const double rate = f["rate"].toDouble(8), x = t*rate;
        const auto tick = std::uint32_t(std::max(0.,std::floor(x)));
        const auto seed = std::uint32_t(f["seed"].toInt(1));
        const double u = x-std::floor(x), a = QtMesh::Audio::jitter(seed,tick,3), b = QtMesh::Audio::jitter(seed,tick+1,3);
        const double v = a+(b-a)*u*u*(3-2*u);
        return std::clamp(1-amount*(.5+.5*v),0.,1.);
    };
    if (look["ambientFill"].toBool()) RTShaderHelper::invalidateShadergenScheme();
    const int shadowCount=tracing!="path" && grade.shadows>0 ? std::max(1,int(lamps.size())) : 0;
    // The path tracer replaces every pixel, so particle sprites would vanish.
    // Each shutter sample gets a preceding pass with the sprites hidden; the
    // difference between the two Ogre frames is added back over the trace.
    const int stride = tracing=="path" && !events.isEmpty() ? 2 : 1;
    const int passes = samples*stride + layers + shadowCount;
    // Shutter sample of a pass (negative: layer or shadow pass) and whether it
    // is the sprite-free base pass of that sample.
    auto slot=[passes,samples,stride](int index, bool *base) {
        const int raw=index%passes-(passes-samples*stride);
        if (base) *base = raw>=0 && stride==2 && raw%2==0;
        return raw<0 ? raw : raw/stride;
    };
    QImage spriteBase;
    Conditioning conditioning;
    std::vector<ShadowMap> maps(shadowCount);
    View eye;
    bool warned = false;
    QImage accumulated;
    float focus = 1;

    QList<QImage> unused;
    const auto reader=RenderCore::depthReader(Ogre::Root::getSingleton().getRenderSystem());
    auto readDepth=[reader](int width,int height,int scale,const View &view) {
        return RenderCore::captureDepth(reader,width,height,scale,view.nearClip,view.farClip);
    };
    const bool rendered = ModelTurntableRenderer::renderShots(stage.entities, w*factor, h*factor,
        scene["studio"].toBool(true), (end-start)*passes,
        [&](int index, ModelTurntableRenderer::CameraShot *shot) {
            // renderShots installs the default light rig before this callback.
            // Add the environment once, after either rig has set its baseline.
            if (index == 0 && !environment.isEmpty() && look["ambientFill"].toBool()) {
                auto *sm = Manager::getSingleton()->getSceneMgr();
                sm->setAmbientLight(sm->getAmbientLight() + ambient);
            }
            const int i = index/passes;
            bool basePass=false;
            const int sample = slot(index,&basePass);
            const bool lightPass = sample < -layers;
            if (args.contains("--cancel-file") && cancelled()) { error = "Cancelled"; return false; }
            // The shutter opens at the frame boundary. Cuts and FX remain
            // quantized to that frame while camera and skeletal motion advance.
            const double t = (start+i+shutter*std::max(0,sample)/samples)/fps;
            for (int j=0;j<animated.size();++j) {
                auto lamp=lamps[j].toObject();
                auto color=Cinematic::sample(lamp,"color",t*rate)*float(flicker(lamp,t));
                auto *light=animated[j];
                light->setDiffuseColour(color.x,color.y,color.z);
                light->setSpecularColour(color.x,color.y,color.z);
                light->getParentSceneNode()->setDirection(-Cinematic::sample(lamp,"direction",t*rate).normalisedCopy());
            }
            for (int j=0;j<lamps3d.size();++j) {
                const auto lamp=points[j].toObject();
                QJsonObject linear=lamp;
                linear["linear"]=true;
                const auto color=Cinematic::sample(linear,"color",t*rate)*float(flicker(lamp,t));
                auto *light=lamps3d[j];
                light->setDiffuseColour(color.x,color.y,color.z);
                light->setSpecularColour(color.x*.5f,color.y*.5f,color.z*.5f);
                light->setVisible(color.x+color.y+color.z>1e-4f);
                const float range=float(QtMesh::sampleKeyedScalar(lamp["keys"].toArray(),"range",t*rate,10));
                // Smooth inverse-square falloff reaching ~zero at the range.
                light->setAttenuation(range,1,4.5f/range,75.f/(range*range));
                light->getParentSceneNode()->setPosition(Cinematic::sample(linear,"position",t*rate));
            }
            for (auto &effect : events) {
                if (effect.type != "trail" || start+i < effect.frame || start+i >= effect.frame+1.5*fps) continue;
                effect.history.clear();
                for (int j=0;j<=8;++j) {
                    stage.pose(std::max(effect.frame/double(fps),t-j*.015),rate);
                    effect.history.append(effect.emitter->_getFullTransform()*effect.origin);
                }
                effect.node->setPosition(Ogre::Vector3::ZERO);
            }
            stage.pose(t, rate);
            // Isolated depth layers: applied after posing, whose keyed visibility would
            // otherwise cascade back onto actors outside the layer.
            if (auxiliary) {
                for (int a=0;a<layers;++a) {
                    const auto &spec = stage.actors[a].spec;
                    const bool keyed = !spec.contains("visibility")
                        || QtMesh::sampleVisibility(spec["visibility"].toArray(), t*rate, true);
                    for (auto *mesh : stage.actors[a].meshes)
                        mesh->setVisible(keyed && (lightPass || sample>=0 || a==sample+layers));
                }
            }
            if (!args.contains("--camera")) {
                auto active = cameraId;
                for (auto entry : scene["cuts"].toArray()) {
                    const auto cut = entry.toObject();
                    if (QtMesh::eventFrame(cut["frame"].toInt(),rate,fps) > start+i) break;
                    active = cut["camera"].toString();
                }
                if (active != camera["id"].toString()) {
                    for (auto v : scene["cameras"].toArray())
                        if (v.toObject()["id"] == active) camera = v.toObject();
                    if (!CameraObjects::parsePath(camera["path"].toString(), &track, &error)) return false;
                    track.interp = camera["spline"].toBool() ? CameraObjects::Interp::Spline : camera["linear"].toBool() ? CameraObjects::Interp::Linear : CameraObjects::Interp::Smooth;
                }
            }
            Ogre::Vector3 target;
            CameraObjects::evaluate(track, t, &shot->position, &target);
            for (auto &event : events) {
                event.colliders.clear();
                if (event.type=="sparks" || event.type=="impact")
                    for (const auto &a:stage.actors)
                        if (a.spec["collider"].toBool())
                            for (auto *mesh:a.meshes)
                                event.colliders.append(mesh->getWorldBoundingBox(true));
                event.sample(start+i, fps, shot->position);
                if (basePass) event.sparks->setVisible(false);
            }
            target = cameraTarget(stage, camera, target);
            const float orbit = camera["orbit"].toDouble();
            if (orbit) {
                const Ogre::Quaternion spin(Ogre::Degree(float(t)*orbit),Ogre::Vector3::UNIT_Y);
                shot->position = target + spin*(shot->position-target);
            }
            focus = look["focus"].toDouble();
            if (!camera["focusKeys"].toArray().isEmpty())
                focus = float(timedValue(camera["focusKeys"].toArray(),"distance",t,focus));
            for (const auto &a : stage.actors)
                if (a.spec["id"] == camera["focusTarget"])
                    focus = shot->position.distance(a.root->_getDerivedPosition()+Ogre::Vector3(0,1.4f,0));
            if (focus <= 0) focus = shot->position.distance(target);
            shot->orientation = CameraObjects::lookAt(shot->position, target)
                              * cameraShake(camera, scene, t, rate, fps, start+i);
            shot->fovYDegrees = camera["fovKeys"].toArray().isEmpty() ? camera["fov"].toDouble(45)
                              : timedValue(camera["fovKeys"].toArray(),"fov",t,camera["fov"].toDouble(45));
            if (lightPass) {
                // A virtual key aimed at the subject. Its coverage follows
                // the shot scale rather than the entire world bounding box.
                const float span = std::max(1.f,shot->position.distance(target)*.9f);
                Ogre::Vector3 direction(-.58f,1,.42f);
                if (look.contains("keyDirection")) direction = vector(look["keyDirection"]);
                if (!lamps.isEmpty()) direction=Cinematic::sample(lamps[index%passes].toObject(),"direction",t*rate);
                shot->position = target+direction.normalisedCopy()*span*2.f;
                shot->orientation = CameraObjects::lookAt(shot->position,target);
                shot->fovYDegrees=46;
                shot->nearClip=span*.1f;
                shot->farClip=span*5;
                maps[index%passes].light=*shot;
            } else eye=*shot;
            return true;
        }, &unused, &error, [&](int index, const QImage &frame) {
            const int i = index/passes;
            bool basePass=false;
            const int sample = slot(index,&basePass);
            if (sample<0 && sample>=-layers) {
                if (!conditioning.layer(sample+layers,w,h,readDepth(w,h,factor,eye))) {
                    error="Cannot read instance depth"; return false;
                }
                return true;
            }
            if (sample<0) {
                auto &shadow=maps[index%passes];
                shadow.depth=readDepth(w,h,factor,shadow.light);
                return true;
            }
            if (auxiliary && sample==0 && !basePass && !conditioning.save(dir,start+i,fps,w,h,eye,stage,
                    readDepth(w,h,factor,eye),camera["id"].toString())) {
                error="Cannot write conditioning passes"; return false;
            }
            const bool floating=frame.format()==QImage::Format_RGBA32FPx4;
            const bool linear=floating && linearRequested;
            if (linearRequested && !floating) {
                error="Linear light requires a floating-point render target";
                return false;
            }
            QImage source=frame;
            if (linear) Look::decode(source);
            if (basePass) { spriteBase=std::move(source); return true; }
            const QImage sprites=stride==2 ? Look::spriteLayer(source,spriteBase) : QImage();
            // Trace at the capture resolution so fine quality supersamples the
            // traced pixels too, then downscale the combined image.
            if (trace) {
                QElapsedTimer profile;
                profile.start();
                if (!rays.snapshot(stage.actors,Manager::getSingleton()->getSceneMgr())) {
                    error="Ray tracing requires triangle meshes with readable positions and materials";
                    return false;
                }
                const auto prep=profile.restart();
                if (rays.hasGeometry() && !rays.render(source,eye,tracing=="path",look["raySamples"].toInt(4),
                                 look["rayBounces"].toInt(2),cancelled)) {
                    error="Cancelled";
                    return false;
                }
                if (qEnvironmentVariableIsSet("QTMESH_TRACE_PROFILE"))
                    fprintf(stderr,"Snapshot %lld ms, trace and filter %lld ms\n", (long long)prep,(long long)profile.elapsed());
                Look::addSprites(source,sprites);
            }
            QImage result = factor == 1 ? std::move(source) : source.scaled(w,h,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
            if (samples>1) {
                if (sample==0) accumulated = result;
                else {
                    QPainter painter(&accumulated);
                    painter.setOpacity(1./(sample+1));
                    painter.drawImage(0,0,result);
                }
                if (sample != samples-1) return true;
                result = accumulated;
            }
            if (floating && !linear) result=grade.resolve(result);
            std::vector<float> z;
            if (bounce>0 || grade.needsDepth() || look["volumes"].toBool()) {
                z = readDepth(w,h,factor,eye);
                if (z.empty() && !warned) {
                    std::fprintf(stderr,"Depth unavailable. Skipping depth effects.\n");
                    warned=true;
                }
                float total=0;
                for (auto *lamp:animated) {
                    const auto &rgb=lamp->getDiffuseColour();
                    total+=rgb.r+rgb.g+rgb.b;
                }
                for (int j=0;j<shadowCount;++j) {
                    float strength=grade.shadows;
                    if (!animated.isEmpty()) {
                        const auto &rgb=animated[j]->getDiffuseColour();
                        strength*=(rgb.r+rgb.g+rgb.b)/std::max(.001f,total);
                    }
                    if (strength>0) maps[j].project(eye,result,z,strength);
                }
            }
            if (look["volumes"].toBool()) compositeVolumes(result,z,eye,events,start+i,fps);
            if (linear) {
                if (tracing!="path") bounceLight(result,z,eye,bounce);
                result=grade.finishLinear(std::move(result),z,focus);
            }
            else (floating ? finish : grade).apply(result,z,focus);
            QSaveFile file(dir.filePath(QString("frame_%1.png").arg(i+start, 6, 10, QChar('0'))));
            if (!file.open(QIODevice::WriteOnly) || !result.save(&file, "PNG") || !file.commit()) {
                error = "Cannot write frame: " + file.fileName();
                return false;
            }
            std::fprintf(stderr, "QTMESH_FRAME %d %d\n", i+1, end-start);
            std::fflush(stderr);
            if (qEnvironmentVariableIsSet("QTMESH_CANVAS_PROGRESS")) {
                std::printf("canvas-progress Rendering %d %d\n", i+1, end-start);
                std::fflush(stdout);
            }
            return true;
        }, scene.contains("lights"),look["hdr"].toBool() || linearRequested);
    if (trace && qEnvironmentVariableIsSet("QTMESH_TRACE_PROFILE"))
        fprintf(stderr,"Scene render %lld ms\n",(long long)total.elapsed());
    if (!rendered) return error.isEmpty() ? QString("Render failed") : error;
    if (!movie) return {};
    QTemporaryDir staging(QFileInfo(out).absolutePath() + "/.qtmesh-XXXXXX");
    if (!staging.isValid()) return staging.errorString();
    const auto temporary = staging.filePath("movie.mp4");
    QProcess encoder;
    encoder.setProcessChannelMode(QProcess::ForwardedChannels);
    QStringList encode{"-nostdin","-n","-loglevel","error","-framerate",QString::number(fps),
        "-start_number",QString::number(start),"-i",dir.filePath("frame_%06d.png"),
    };
    // Whole-second chunks keep sample offsets aligned and memory bounded for long shots.
    QSaveFile audio(dir.filePath("impacts.pcm"));
    for (int first=start;first<end;) {
        const int count=std::min(end-first,30*fps);
        const auto pcm=QtMesh::impactAudio(scene,first,count,fps);
        if (!pcm.isEmpty()) {
            if (!audio.isOpen() && !audio.open(QIODevice::WriteOnly)) return "Cannot open impact track";
            if (!audio.seek(qRound64(double(first-start)*48000/fps)*2) || audio.write(pcm)!=pcm.size())
                return "Cannot write impact track";
        }
        first+=count;
    }
    // commit() closes the file: remember whether an impact track exists for the mixes below.
    const bool impactTrack = audio.isOpen();
    if (impactTrack) {
        if (!audio.resize(qRound64(double(end-start)*48000/fps)*2) || !audio.commit())
            return "Cannot finalize impact track";
    }
    if (!cues.isEmpty()) {
        // Scene sounds and the impact track share one stereo mix, sample-aligned to the frames.
        const double first = double(start)/fps, seconds = double(end-start)/fps;
        std::vector<QtMesh::Audio::Track> tracks(2);
        if (impactTrack) {
            QFile impacts(audio.fileName());
            if (!impacts.open(QIODevice::ReadOnly)) return "Cannot read impact track";
            QtMesh::Audio::Clip clip;
            clip.data = std::make_shared<QtMesh::Audio::Buffer>(QtMesh::Audio::fromS16(impacts.readAll(),1));
            tracks[0].clips.push_back(clip);
        }
        QString failure;
        if (!QtMesh::Audio::cueTrack(cues, first, seconds, tracks[1], &failure)) return failure;
        QtMesh::Audio::Master master;
        master.limit = true;
        const auto mixed = QtMesh::Audio::mix(tracks, seconds, {}, master);
        QSaveFile stereo(dir.filePath("scene-audio.f32"));
        const auto bytes = QtMesh::Audio::toF32Stereo(mixed);
        if (!stereo.open(QIODevice::WriteOnly) || stereo.write(bytes)!=bytes.size() || !stereo.commit())
            return "Cannot write scene audio";
        encode << "-f" << "f32le" << "-ar" << "48000" << "-ac" << "2" << "-i" << stereo.fileName()
               << "-c:a" << "aac" << "-b:a" << "192k";
    } else if (impactTrack) {
        encode << "-f" << "s16le" << "-ar" << "48000" << "-ac" << "1" << "-i" << audio.fileName() << "-c:a" << "aac";
    }
    encode << "-frames:v" << QString::number(end-start) << "-c:v" << "libx264" << "-pix_fmt" << "yuv420p";
    if (args.contains("--crf")) encode << "-crf" << QString::number(std::clamp(args["--crf"].toInt(),0,40));
    if (args.contains("--preset")) {
        if (!QStringList{"ultrafast","veryfast","fast","medium","slow","slower","veryslow"}.contains(args["--preset"]))
            return "Unknown encoding preset";
        encode << "-preset" << args["--preset"];
    }
    encode << "-movflags" << "+faststart" << temporary;
    if (args.contains("--cancel-file") && cancelled()) return "Cancelled";
    encoder.start("ffmpeg", encode);
    if (!encoder.waitForStarted()) return encoder.errorString();
    while (!encoder.waitForFinished(100) && encoder.state() != QProcess::NotRunning)
        if (args.contains("--cancel-file") && cancelled()) {
            encoder.kill();
            encoder.waitForFinished();
            return "Cancelled";
        }
    if (encoder.exitStatus() != QProcess::NormalExit || encoder.exitCode())
        return "FFmpeg failed. Frames retained at " + dir.absolutePath();
    if (!QFile::rename(temporary,out)) return "Cannot publish movie: " + out;
    return {};
}
}
}

int SequenceCLI::renderScene(int argc, char **argv)
{
    QString error;
    try {
        error = Cinematic::run(argc, argv);
    } catch (const std::exception &exception) {
        error = QString::fromUtf8(exception.what());
    }
    if (error.isEmpty()) return 0;
    CLIPipeline::writeCliError(error + "\n");
    return 1;
}
