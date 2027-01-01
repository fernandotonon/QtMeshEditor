#include "AnimDiagnostics.h"
#include "CLIPipeline.h"
#include "Manager.h"
#include "MeshImporterExporter.h"
#include "SentryReporter.h"
#include <OgreAnimation.h>
#include <OgreBone.h>
#include <OgreEntity.h>
#include <OgreSkeletonInstance.h>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>

namespace AnimDiagnostics {
Region regionOf(const QString &bone)
{
    // Match on the bone's own name: a namespace ("Armature:", "Rig|") would otherwise
    // read as a region (the "arm" in Armature).
    auto b = bone.toLower();
    const int cut = std::max(b.lastIndexOf(':'), b.lastIndexOf('|'));
    if (cut >= 0) b = b.mid(cut + 1);
    if (b.contains("hips") || b.contains("pelvis") || b == "root") return Region::Root;
    if (b.contains("head") || b.contains("neck")) return Region::Head;
    if (b.contains("hand") || b.contains("finger") || b.contains("thumb") || b.contains("index")
        || b.contains("middle") || b.contains("ring") || b.contains("pinky")) return Region::Hand;
    if (b.contains("shoulder") || b.contains("clavicle") || b.contains("arm")) return Region::Arm;
    if (b.contains("spine") || b.contains("chest")) return Region::Spine;
    if (b.contains("leg") || b.contains("thigh") || b.contains("calf") || b.contains("foot")
        || b.contains("toe") || b.contains("knee")) return Region::Leg;
    return Region::Other;
}

namespace {
double angleDeg(const std::array<float, 4> &a, const std::array<float, 4> &b)
{
    const double dot = std::abs(double(a[0]) * b[0] + double(a[1]) * b[1] + double(a[2]) * b[2] + double(a[3]) * b[3]);
    return 2 * std::acos(std::clamp(dot, 0.0, 1.0)) * 180 / 3.14159265358979;
}
}

Report analyze(const Clip &clip)
{
    Report r;
    r.clip = clip.name;
    r.length = clip.length;
    double arms = 0, spine = 0;
    for (const auto &track : clip.bones) {
        if (!track.tracked) { r.untracked << track.bone; continue; }
        double range = 0, travel = 0, scaleDev = 0, scaleRange = 0;
        bool badNorm = false;
        // Translation and scale ranges are extrema across the samples, per axis.
        std::array<double, 3> tLo{1e30, 1e30, 1e30}, tHi{-1e30, -1e30, -1e30}, sLo = tLo, sHi = tHi;
        for (const auto &s : track.samples) {
            const auto &q = s.rotation;
            const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            if (std::abs(n - 1) > 0.02) badNorm = true;
            for (const auto &o : track.samples) range = std::max(range, angleDeg(q, o.rotation));
            for (int i = 0; i < 3; ++i) {
                tLo[i] = std::min(tLo[i], double(s.translation[i]));
                tHi[i] = std::max(tHi[i], double(s.translation[i]));
                sLo[i] = std::min(sLo[i], double(s.scale[i]));
                sHi[i] = std::max(sHi[i], double(s.scale[i]));
                scaleDev = std::max(scaleDev, double(std::abs(s.scale[i] - 1)));
            }
        }
        if (!track.samples.isEmpty())
            for (int i = 0; i < 3; ++i) {
                travel = std::max(travel, tHi[i] - tLo[i]);
                scaleRange = std::max(scaleRange, sHi[i] - sLo[i]);
            }
        const auto region = regionOf(track.bone);
        if (range < 0.25 && travel < 1e-4 && scaleRange < 1e-4) r.constant << track.bone;
        if (badNorm) r.nonUnit << track.bone;
        if (scaleDev > 0.05) r.scaled << track.bone;
        if (region == Region::Root) r.rootTravel = std::max(r.rootTravel, travel);
        else if (travel > 0.05) r.translated << track.bone;
        if (region == Region::Leg) r.lowerMotion = std::max(r.lowerMotion, range);
        if (region == Region::Arm) arms = std::max(arms, range);
        if (region == Region::Spine) spine = std::max(spine, range);
    }
    r.upperMotion = std::max(arms, spine);
    // Legs swinging 35+ degrees with arms and spine almost still is the
    // classic "upper body locked" symptom: a carry pose, a masked or partial clip.
    r.rigidUpperBody = r.lowerMotion > 35 && r.upperMotion < r.lowerMotion * 0.3;
    if (r.rigidUpperBody)
        r.warnings << QString("Upper body nearly frozen: legs swing %1 deg, arms/spine only %2 deg. "
                              "The clip itself holds the upper body (carry pose or partial clip).")
                          .arg(r.lowerMotion, 0, 'f', 0).arg(r.upperMotion, 0, 'f', 0);
    if (!r.nonUnit.isEmpty()) r.warnings << "Non-unit rotation keys: " + r.nonUnit.join(", ");
    if (!r.scaled.isEmpty()) r.warnings << "Animated scale: " + r.scaled.join(", ");
    if (!r.translated.isEmpty()) r.warnings << "Translation keys on non-root bones: " + r.translated.join(", ");
    if (r.untracked.size() > clip.bones.size() / 2)
        r.warnings << QString("%1 of %2 bones have no track").arg(r.untracked.size()).arg(clip.bones.size());
    return r;
}

QJsonObject Report::toJson() const
{
    return {{"clip", clip}, {"length", length}, {"untracked", QJsonArray::fromStringList(untracked)},
            {"constant", QJsonArray::fromStringList(constant)}, {"nonUnit", QJsonArray::fromStringList(nonUnit)},
            {"scaled", QJsonArray::fromStringList(scaled)}, {"translated", QJsonArray::fromStringList(translated)},
            {"upperMotionDeg", upperMotion}, {"lowerMotionDeg", lowerMotion}, {"rootTravel", rootTravel},
            {"rigidUpperBody", rigidUpperBody}, {"warnings", QJsonArray::fromStringList(warnings)}};
}

QVector<Clip> describe(Ogre::Skeleton *skeleton, double samplesPerSecond)
{
    QVector<Clip> clips;
    if (!skeleton) return clips;
    for (unsigned short a = 0; a < skeleton->getNumAnimations(); ++a) {
        auto *animation = skeleton->getAnimation(a);
        Clip clip;
        clip.name = QString::fromStdString(animation->getName());
        clip.length = animation->getLength();
        const int count = std::max(2, int(std::ceil(clip.length * samplesPerSecond)) + 1);
        for (unsigned short b = 0; b < skeleton->getNumBones(); ++b) {
            auto *bone = skeleton->getBone(b);
            BoneTrack track;
            track.bone = QString::fromStdString(bone->getName());
            track.tracked = animation->hasNodeTrack(bone->getHandle());
            if (track.tracked) {
                auto *nodeTrack = animation->getNodeTrack(bone->getHandle());
                for (int i = 0; i < count; ++i) {
                    Ogre::TransformKeyFrame key(nullptr, 0);
                    nodeTrack->getInterpolatedKeyFrame(Ogre::TimeIndex(float(clip.length * i / (count - 1))), &key);
                    const auto q = key.getRotation();
                    const auto t = key.getTranslate();
                    const auto s = key.getScale();
                    track.samples.append(Sample{{float(q.w), float(q.x), float(q.y), float(q.z)}, {t.x, t.y, t.z}, {s.x, s.y, s.z}});
                }
            }
            clip.bones.append(track);
        }
        clips.append(clip);
    }
    return clips;
}

int runCli(int argc, char **argv)
{
    QString file, only;
    bool json = false;
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        if (a == "anim" || a == "--diagnose" || a == "--cli" || a == "--verbose" || a == "--no-telemetry") continue;
        if (a == "--json") json = true;
        else if ((a == "--animation" || a == "--anim") && i + 1 < argc) only = argv[++i];
        else if (!a.startsWith('-') && file.isEmpty()) file = a;
        else { CLIPipeline::writeCliError("Usage: qtmesh anim <file> --diagnose [--animation NAME] [--json]\n"); return 2; }
    }
    if (!QFileInfo(file).isFile()) { CLIPipeline::writeCliError("File not found: " + file + "\n"); return 1; }
    SentryReporter::addBreadcrumb("ai.tool_call", "anim.diagnose");
    if (!CLIPipeline::initOgreHeadless()) return 1;
    // Animation-only files (no mesh) come back as bare skeletons.
    QList<Ogre::SkeletonPtr> animationOnly;
    MeshImporterExporter::importer({QFileInfo(file).absoluteFilePath()}, 0, &animationOnly);
    Ogre::Skeleton *skeleton = nullptr;
    for (auto *e : Manager::getSingleton()->getEntities())
        if (e && e->getMovableType() == "Entity" && static_cast<Ogre::Entity *>(e)->hasSkeleton()) {
            skeleton = static_cast<Ogre::Entity *>(e)->getSkeleton();
            break;
        }
    if (!skeleton && !animationOnly.isEmpty()) skeleton = animationOnly.first().get();
    if (!skeleton) { CLIPipeline::writeCliError("No skeleton in " + file + "\n"); return 1; }
    QJsonArray reports;
    QString text;
    for (const auto &clip : describe(skeleton)) {
        if (!only.isEmpty() && clip.name != only) continue;
        const auto r = analyze(clip);
        reports.append(r.toJson());
        text += QString("%1  %2 s  arms/spine %3 deg, legs %4 deg, root travel %5\n")
                    .arg(r.clip, -14).arg(r.length, 0, 'f', 2).arg(r.upperMotion, 0, 'f', 0)
                    .arg(r.lowerMotion, 0, 'f', 0).arg(r.rootTravel, 0, 'f', 3);
        if (!r.untracked.isEmpty()) text += "  untracked: " + r.untracked.join(", ") + "\n";
        for (const auto &w : r.warnings) text += "  ! " + w + "\n";
    }
    if (reports.isEmpty()) { CLIPipeline::writeCliError("No matching animation\n"); return 1; }
    CLIPipeline::writeOutput(json ? QString::fromUtf8(QJsonDocument(QJsonObject{{"file", file}, {"clips", reports}}).toJson())
                                  : text);
    return 0;
}
}
