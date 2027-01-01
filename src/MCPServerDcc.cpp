/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

// MCP tools for the DCC-parity epic (#821): boolean_meshes (T2), bake_maps (T1).

#include "MCPServer.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <memory>

#include "CameraObjects.h"
#include "CurveObjects.h"
#include "TextMesh.h"
#include "MapBaker.h"
#include "MapBakerCLI.h"
#include "MeshBooleanOps.h"
#include "ModelingScene.h"
#include "PhysicsScene.h"
#include "EditableMesh.h"
#include "Manager.h"
#include "ProceduralTools.h"
#include "OgreWidget.h"
#include "EditModeController.h"
#include "SculptController.h"
#include "TransformOperator.h"
#include "commands/MorphCommands.h"

#include <OgreSceneNode.h>
#include <QUndoCommand>
#include <functional>
#include "SceneOps.h"
#include "SentryReporter.h"
#include "UndoManager.h"
#include "commands/SubMeshCommands.h"

#include <OgreEntity.h>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

namespace {
Ogre::Entity* entityByArg(const QJsonObject& args, const char* key, QString* error)
{
    const QString n = args.value(QLatin1String(key)).toString();
    if (n.isEmpty()) { *error = QStringLiteral("Error: '%1' (entity name) is required").arg(QLatin1String(key)); return nullptr; }
    Ogre::Entity* e = SceneOps::findEntity(n.toStdString());
    if (!e) *error = QStringLiteral("Error: no entity named '%1'").arg(n);
    return e;
}
QString json(const QJsonObject& o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
} // namespace

QJsonObject MCPServer::toolBooleanMeshes(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "boolean_meshes");
    QString err;
    Ogre::Entity* a = entityByArg(args, "entity_a", &err);
    if (!a) return makeErrorResult(err);
    Ogre::Entity* b = entityByArg(args, "entity_b", &err);
    if (!b) return makeErrorResult(err);
    MeshBoolean::Op op;
    if (!MeshBoolean::opFromId(args.value("op").toString(), &op))
        return makeErrorResult("Error: 'op' must be union, difference or intersect");
    SceneOps::Plan plan = MeshBooleanOps::plan(a, b, op);
    if (!plan.ok) return makeErrorResult(QStringLiteral("Error: ") + plan.error);
    const std::string name = a->getName();
    UndoManager::getSingleton()->push(new SubMeshPlanCommand(
        std::move(plan), QStringLiteral("Boolean %1").arg(MeshBoolean::opId(op)), QStringLiteral("mesh.boolean")));
    Ogre::Entity* res = SceneOps::findEntity(name);
    return makeSuccessResult(json(QJsonObject{{"entity", QString::fromStdString(name)},
                                              {"op", MeshBoolean::opId(op)},
                                              {"submeshes", res ? int(res->getNumSubEntities()) : 0}}));
}

QJsonObject MCPServer::toolBakeMaps(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "bake_maps");
    QString err;
    const bool groups = args.value("groups").toBool();
    const QString dir = args.value("output_dir").toString();
    if (dir.isEmpty()) return makeErrorResult("Error: 'output_dir' is required");
    MapBakerCLI::Format format = MapBakerCLI::Format::Png;
    if (args.contains("format") && !MapBakerCLI::formatFromId(args.value("format").toString(), &format))
        return makeErrorResult("Error: 'format' must be png or exr");
    std::vector<MapBaker::MapType> maps;
    for (const QJsonValue& v : args.value("maps").toArray()) {
        MapBaker::MapType t;
        if (!MapBaker::mapFromId(v.toString(), &t))
            return makeErrorResult(QStringLiteral("Error: unknown map '%1' (valid: %2)").arg(v.toString(), MapBaker::allMapIds().join(',')));
        maps.push_back(t);
    }
    if (maps.empty()) return makeErrorResult("Error: 'maps' must list at least one map");
    MapBaker::Options opt;
    if (args.contains("resolution")) opt.resolution = args.value("resolution").toInt(opt.resolution);
    if (args.contains("padding")) opt.paddingPixels = args.value("padding").toInt(opt.paddingPixels);
    if (args.contains("cage")) opt.cageDistance = float(args.value("cage").toDouble());
    if (args.contains("ao_samples")) opt.aoSamples = args.value("ao_samples").toInt(opt.aoSamples);
    if (args.value("directx").toBool()) opt.flipGreen = true;
    // Progress + Stop for the GUI: toolProgress drives the panel's bar, the pump keeps the window painting (~20 Hz).
    m_toolCancelRequested = false;
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    opt.progress = [this, clock](float f) {
        emit toolProgress(QStringLiteral("bake_maps"), QStringLiteral("baking"), int(f * 100.0f), 100);
        if (clock->elapsed() >= 50) { clock->restart(); QCoreApplication::processEvents(QEventLoop::AllEvents, 10); }
        return !m_toolCancelRequested;
    };
    if (args.contains("tangents")) {
        const QString k = args.value("tangents").toString().toLower();
        if (k == "uv") opt.tangents = MapBaker::TangentBasis::Uv;
        else if (k == "mikk" || k == "mikktspace") opt.tangents = MapBaker::TangentBasis::Mikk;
        else return makeErrorResult("Error: tangents must be 'mikk' or 'uv'");
    }

    if (groups) {
        // "<name>_low" / "<name>_high" pairs among the scene's entities.
        std::vector<Ogre::Entity*> ents;
        for (Ogre::MovableObject* o : Manager::getSingleton()->getEntities())
            if (o && o->getMovableType() == "Entity") ents.push_back(static_cast<Ogre::Entity*>(o));
        const MapBakerCLI::GroupBakeResult gr = MapBakerCLI::bakeGroups(ents, maps, opt, dir, format);
        if (!gr.error.isEmpty()) return makeErrorResult("Error: " + gr.error);
        QStringList failed;
        for (const MapBakerCLI::GroupBake& g : gr.groups) if (!g.error.isEmpty()) failed << g.base + ": " + g.error;
        if (!gr.groups.empty() && failed.size() == int(gr.groups.size())) return makeErrorResult("Error: every group failed - " + failed.join("; "));
        QJsonArray arr;
        for (const MapBakerCLI::GroupBake& g : gr.groups)
            arr.append(QJsonObject{{"base", g.base}, {"written", QJsonArray::fromStringList(g.written)},
                                   {"texelsCovered", g.texelsCovered}, {"texelsHit", g.texelsHit}, {"error", g.error}});
        return makeSuccessResult(json(QJsonObject{{"groups", arr}, {"unpaired", QJsonArray::fromStringList(gr.unpaired)}}));
    }

    Ogre::Entity* low = entityByArg(args, "low", &err);
    if (!low) return makeErrorResult(err);
    Ogre::Entity* high = entityByArg(args, "high", &err);
    if (!high) return makeErrorResult(err);
    opt.keepFloat = format == MapBakerCLI::Format::Exr;
    MapBaker::Mesh lm, hm;
    if (!MapBakerCLI::meshFromEntity(low, &lm, &err)) return makeErrorResult("Error: low: " + err);
    if (!MapBakerCLI::meshFromEntity(high, &hm, &err)) return makeErrorResult("Error: high: " + err);
    const MapBaker::Result r = MapBaker::bake(lm, hm, maps, opt);
    if (!r.ok()) return makeErrorResult("Error: " + r.error);
    if (r.texelsHit == 0) return makeErrorResult("Error: no ray reached the high mesh (check the meshes overlap and the cage distance); nothing was written");
    QStringList written;
    if (!MapBakerCLI::writeMaps(r, dir, QString::fromStdString(low->getName()), format, &written, &err))
        return makeErrorResult("Error: " + err);
    return makeSuccessResult(json(QJsonObject{{"written", QJsonArray::fromStringList(written)}, {"texelsCovered", r.texelsCovered},
                                              {"texelsHit", r.texelsHit}, {"cageDistance", double(r.cageDistance)},
                                              {"tangents", r.tangentsUsed == MapBaker::TangentBasis::Mikk ? "mikktspace" : "uv"}}));
}

QJsonObject MCPServer::toolEditMeshOp(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "edit_mesh_op");
    QString err;
    Ogre::Entity* e = entityByArg(args, "entity_name", &err);
    if (!e) return makeErrorResult(err);
    QJsonObject spec = args;
    spec.remove("entity_name");
    const QString op = spec.value("op").toString();
    if (spec.contains("as_morph")) {
        // "Sculpt as new morph target": the mesh is left alone, the stroke becomes a pose.
        const QString morphName = spec.value("as_morph").toString();
        if (morphName.isEmpty()) return makeErrorResult("Error: 'as_morph' must be a non-empty target name");
        std::map<unsigned int, Ogre::Vector3> offsets;
        unsigned short handle = 1;
        if (!ModelingScene::morphFromSpec(e, spec, &offsets, &handle, &err)) return makeErrorResult("Error: " + err);
        MorphPoseSlice slice;
        slice.submeshHandle = handle;
        for (const auto& kv : offsets) slice.offsets[kv.first] = Ogre::Vector3f(kv.second.x, kv.second.y, kv.second.z);
        UndoManager::getSingleton()->push(new AddMorphTargetCommand(e, morphName, {slice}));
        return makeSuccessResult(json(QJsonObject{{"entity", QString::fromStdString(e->getName())}, {"morph_target", morphName},
                                                  {"vertices", int(offsets.size())}}));
    }
    SceneOps::Plan plan = ModelingScene::planOp(e, spec);
    if (!plan.ok) return makeErrorResult(QStringLiteral("Error: ") + plan.error);
    const std::string name = e->getName();
    const QString warning = plan.warning;
    UndoManager::getSingleton()->push(new SubMeshPlanCommand(
        std::move(plan), QStringLiteral("Mesh op %1").arg(op), QStringLiteral("mesh.modeling")));
    Ogre::Entity* res = SceneOps::findEntity(name);
    QJsonObject reply{{"entity", QString::fromStdString(name)}, {"op", op},
                      {"submeshes", res ? int(res->getNumSubEntities()) : 0}};
    if (!warning.isEmpty()) reply["warning"] = warning;
    return makeSuccessResult(json(reply));
}

QJsonObject MCPServer::toolSimulatePhysics(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "simulate_physics");
    const PhysicsScene::Outcome r = PhysicsScene::run(args);
    if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
    return makeSuccessResult(json(r.info));
}


namespace {
// Undoable "build some scene nodes": redo runs `build` again (so a redo re-creates what undo destroyed).
class BuildNodesCommand : public QUndoCommand
{
public:
    BuildNodesCommand(const QString& text, std::function<QStringList()> build) : QUndoCommand(text), mBuild(std::move(build)) {}
    void redo() override { mNames = mBuild(); }
    void undo() override
    {
        if (Manager* m = Manager::getSingletonPtr())
            for (const QString& n : mNames) {
                if (!m->hasSceneNode(n)) continue;
                Ogre::SceneNode* node = m->getSceneMgr()->getSceneNode(n.toStdString());
                if (CurveObjects::isCurve(node)) CurveObjects::remove(n); // also drops the overlay objects
                else if (CameraObjects::isCamera(node)) CameraObjects::remove(n); // and the frustum gizmo
                else m->destroySceneNode(node);
            }
        mNames.clear();
    }
    QStringList names() const { return mNames; }
private:
    std::function<QStringList()> mBuild;
    QStringList mNames;
};

bool vec2List(const QJsonValue& v, std::vector<Ogre::Vector2>* out)
{
    for (const QJsonValue& p : v.toArray()) {
        const QJsonArray a = p.toArray();
        if (a.size() != 2) return false;
        out->push_back(Ogre::Vector2(float(a[0].toDouble()), float(a[1].toDouble())));
    }
    return out->size() >= 2;
}
bool vec3List(const QJsonValue& v, std::vector<Ogre::Vector3>* out)
{
    for (const QJsonValue& p : v.toArray()) {
        const QJsonArray a = p.toArray();
        if (a.size() != 3) return false;
        out->push_back(Ogre::Vector3(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble())));
    }
    return out->size() >= 2;
}

QJsonObject createFromSubMesh(MCPServer* self, EditableSubMesh sm, const QString& baseName, const QString& material, bool recomputeNormals = true)
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr) return MCPServer::makeErrorResultPublic("Error: no scene");
    sm.materialName = material.toStdString();
    EditableMesh em;
    em.subMeshes().push_back(std::move(sm));
    static int counter = 0;
    const QString unique = QStringLiteral("%1_%2").arg(baseName).arg(++counter);
    Ogre::MeshPtr mesh = em.createNewMesh(unique.toStdString(), recomputeNormals);
    if (!mesh) return MCPServer::makeErrorResultPublic("Error: could not build the mesh");
    auto* cmd = new BuildNodesCommand(QStringLiteral("Create %1").arg(baseName), [mesh, unique]() {
        Manager* m = Manager::getSingleton();
        Ogre::SceneNode* node = m->addSceneNode(unique);
        if (!node) return QStringList();
        m->createEntity(node, mesh);
        return QStringList{unique};
    });
    UndoManager::getSingleton()->push(cmd);
    Q_UNUSED(self);
    return MCPServer::makeSuccessResultPublic(QString::fromUtf8(QJsonDocument(QJsonObject{{"entity", unique},
        {"triangles", int(mesh->getSubMesh(0)->indexData->indexCount / 3)}}).toJson(QJsonDocument::Compact)));
}
} // namespace

QJsonObject MCPServer::toolCreateLathe(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "create_lathe");
    std::vector<Ogre::Vector2> profile;
    if (!vec2List(args.value("profile"), &profile)) return makeErrorResult("Error: 'profile' must be an array of at least 2 [radius, height] pairs");
    const ProceduralTools::MeshResult r = ProceduralTools::lathe(profile, args.value("segments").toInt(32), float(args.value("angle").toDouble(360.0)));
    if (!r.ok()) return makeErrorResult("Error: " + r.error);
    return createFromSubMesh(this, r.mesh, args.value("name").toString("Lathe"), args.value("material").toString());
}

QJsonObject MCPServer::toolCreateSweep(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "create_sweep");
    std::vector<Ogre::Vector2> profile;
    std::vector<Ogre::Vector3> path;
    if (!vec2List(args.value("profile"), &profile)) return makeErrorResult("Error: 'profile' must be an array of at least 2 [x, y] pairs");
    bool closedPath = args.value("closed_path").toBool(false);
    if (args.contains("path_curve")) {
        // a curve object is the path: its sampled points in world space (already smooth)
        const QString cn = args.value("path_curve").toString();
        Manager* m = Manager::getSingleton();
        if (!m->hasSceneNode(cn) || !CurveObjects::isCurve(m->getSceneMgr()->getSceneNode(cn.toStdString())))
            return makeErrorResult(QStringLiteral("Error: no curve object named '%1' (create_curve)").arg(cn));
        Ogre::SceneNode* cnode = m->getSceneMgr()->getSceneNode(cn.toStdString());
        path = CurveObjects::sampleWorld(cnode);
        CurveObjects::Curve cv;
        CurveObjects::get(cnode, &cv);
        if (!args.contains("closed_path")) closedPath = cv.closed; // a closed curve sweeps into a loop
    } else {
        if (!vec3List(args.value("path"), &path)) return makeErrorResult("Error: 'path' (or 'path_curve') must give at least 2 [x, y, z] points");
        if (args.value("smooth").toBool(false)) path = ProceduralTools::sampleCurve(path, args.value("samples_per_span").toInt(8), closedPath);
    }
    const ProceduralTools::MeshResult r = ProceduralTools::sweep(profile, path, args.value("closed_profile").toBool(true),
        closedPath, float(args.value("start_scale").toDouble(1.0)), float(args.value("end_scale").toDouble(1.0)));
    if (!r.ok()) return makeErrorResult("Error: " + r.error);
    return createFromSubMesh(this, r.mesh, args.value("name").toString("Sweep"), args.value("material").toString());
}

QJsonObject MCPServer::toolScatterInstances(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "scatter_instances");
    QString err;
    Ogre::Entity* surface = entityByArg(args, "surface", &err);
    if (!surface) return makeErrorResult(err);
    Ogre::Entity* source = entityByArg(args, "source", &err);
    if (!source) return makeErrorResult(err);
    if (surface == source) return makeErrorResult("Error: 'surface' and 'source' must be different meshes");
    EditableMesh em;
    if (!em.loadFromEntity(surface) || em.subMeshes().empty()) return makeErrorResult("Error: could not read the surface mesh");
    const int sub = args.value("submesh").toInt(0);
    if (sub < 0 || size_t(sub) >= em.subMeshes().size()) return makeErrorResult("Error: submesh index out of range");
    ProceduralTools::ScatterOptions o;
    o.count = args.value("count").toInt(50);
    if (o.count < 1 || o.count > 5000) return makeErrorResult("Error: 'count' must be between 1 and 5000");
    o.seed = uint32_t(args.value("seed").toInt(1));
    o.minScale = float(args.value("min_scale").toDouble(0.8));
    o.maxScale = float(args.value("max_scale").toDouble(1.2));
    o.alignToNormal = args.value("align_to_normal").toBool(true);
    o.tiltJitterDeg = float(args.value("tilt_jitter").toDouble(0.0));
    o.yawJitterDeg = float(args.value("yaw_jitter").toDouble(360.0));
    o.minDistance = float(args.value("min_distance").toDouble(0.0));
    for (const QJsonValue& f : args.value("faces").toArray()) { const int t = f.toInt(-1); if (t < 0) return makeErrorResult("Error: 'faces' must be non-negative triangle indices"); o.faces.push_back(uint32_t(t)); }
    std::vector<ProceduralTools::Placement> pts = ProceduralTools::scatter(em.subMeshes()[size_t(sub)], o);
    if (pts.empty()) return makeErrorResult("Error: nothing could be scattered (empty surface or mask)");
    Ogre::SceneNode* sNode = surface->getParentSceneNode();
    const Ogre::Matrix4 xf = sNode->_getFullTransform();
    const Ogre::Quaternion rot = sNode->_getDerivedOrientation();
    const QString srcName = QString::fromStdString(source->getParentSceneNode()->getName());
    const Ogre::Vector3 baseScale = source->getParentSceneNode()->getScale();
    for (auto& p : pts) { p.position = xf * p.position; p.orientation = rot * p.orientation; }
    auto* cmd = new BuildNodesCommand(QStringLiteral("Scatter %1").arg(pts.size()), [pts, srcName, baseScale]() {
        QStringList names;
        Manager* m = Manager::getSingleton();
        if (!m->hasSceneNode(srcName)) return names;
        Ogre::SceneNode* src = m->getSceneMgr()->getSceneNode(srcName.toStdString());
        for (const auto& p : pts) {
            Ogre::SceneNode* c = m->duplicateSceneNode(src);
            if (!c) continue;
            c->setPosition(p.position);
            c->setOrientation(p.orientation);
            c->setScale(baseScale * p.scale);
            names << QString::fromStdString(c->getName());
        }
        return names;
    });
    UndoManager::getSingleton()->push(cmd);
    return makeSuccessResult(json(QJsonObject{{"instances", int(cmd->names().size())}, {"seed", int(o.seed)}}));
}

namespace {
bool vec3Arg(const QJsonValue& v, Ogre::Vector3* out)
{
    const QJsonArray a = v.toArray();
    if (a.size() != 3) return false;
    for (const QJsonValue& e : a) if (!e.isDouble()) return false;
    *out = Ogre::Vector3(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble()));
    return true;
}
CameraObjects::Lens lensFromArgs(const QJsonObject& args, CameraObjects::Lens l = {})
{
    if (args.contains("fov")) l.fovYDeg = float(args.value("fov").toDouble(l.fovYDeg));
    if (args.contains("near")) l.nearClip = float(args.value("near").toDouble(l.nearClip));
    if (args.contains("far")) l.farClip = float(args.value("far").toDouble(l.farClip));
    return l;
}
} // namespace

QJsonObject MCPServer::toolCreateCamera(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "create_camera");
    const QString name = args.value("name").toString();
    Ogre::Vector3 pos, target(0, 0, 0);
    if (!vec3Arg(args.value("position"), &pos)) return makeErrorResult("Error: 'position' must be [x,y,z]");
    if (args.contains("target") && !vec3Arg(args.value("target"), &target)) return makeErrorResult("Error: 'target' must be [x,y,z]");
    const CameraObjects::Lens lens = lensFromArgs(args);
    QString err;
    if (!CameraObjects::validateLens(lens, &err)) return makeErrorResult("Error: " + err);
    if (name.isEmpty()) return makeErrorResult("Error: 'name' is required");
    if (Manager::getSingleton()->hasSceneNode(name)) return makeErrorResult(QStringLiteral("Error: a node named '%1' already exists").arg(name));
    auto* cmd = new BuildNodesCommand(QStringLiteral("Create camera %1").arg(name), [name, pos, target, lens]() {
        QString e;
        return CameraObjects::createCamera(name, pos, target, lens, &e) ? QStringList{name} : QStringList();
    });
    UndoManager::getSingleton()->push(cmd);
    if (cmd->names().isEmpty()) return makeErrorResult("Error: could not create the camera");
    return makeSuccessResult(json(QJsonObject{{"camera", name}, {"fov", double(lens.fovYDeg)},
        {"hint", "animate it with set_node_keyframe (translate + rotation [w,x,y,z]) on the node of the same name, then render_camera_sequence"}}));
}

QJsonObject MCPServer::toolListCameras(const QJsonObject&)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "list_cameras");
    QJsonArray arr;
    for (const QString& n : CameraObjects::cameraNames()) {
        Ogre::SceneNode* node = Manager::getSingleton()->getSceneMgr()->getSceneNode(n.toStdString());
        CameraObjects::Lens l;
        CameraObjects::lensOf(node, &l);
        const Ogre::Vector3 p = node->_getDerivedPosition();
        arr.append(QJsonObject{{"name", n}, {"position", QJsonArray{p.x, p.y, p.z}}, {"fov", double(l.fovYDeg)},
                               {"near", double(l.nearClip)}, {"far", double(l.farClip)}});
    }
    return makeSuccessResult(json(QJsonObject{{"cameras", arr}}));
}

QJsonObject MCPServer::toolRenderCameraSequence(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "render_camera_sequence");
    const QString dir = args.value("output_dir").toString();
    if (dir.isEmpty()) return makeErrorResult("Error: 'output_dir' is required");
    CameraObjects::SequenceOptions so;
    so.width = args.value("width").toInt(so.width);
    so.height = args.value("height").toInt(so.height);
    so.fps = float(args.value("fps").toDouble(so.fps));
    so.start = float(args.value("start").toDouble(so.start));
    so.end = float(args.value("end").toDouble(so.end));
    so.studio = args.value("studio").toBool();
    so.nodeClip = args.value("node_clip").toString();
    so.animation = args.value("animation").toString();
    if (so.width < 16 || so.height < 16 || so.width > 8192 || so.height > 8192) return makeErrorResult("Error: width/height must be 16..8192");

    QString err;
    std::function<bool(float, CameraObjects::Shot*)> shotAt;
    CameraObjects::Path path;
    const QString camName = args.value("camera").toString();
    if (!camName.isEmpty()) {
        Manager* m = Manager::getSingleton();
        if (!m->hasSceneNode(camName)) return makeErrorResult(QStringLiteral("Error: no camera named '%1'").arg(camName));
        Ogre::SceneNode* node = m->getSceneMgr()->getSceneNode(camName.toStdString());
        if (!CameraObjects::isCamera(node)) return makeErrorResult(QStringLiteral("Error: '%1' is not a camera object (create_camera)").arg(camName));
        shotAt = [node](float, CameraObjects::Shot* s) { *s = CameraObjects::shotOf(node); return true; };
    } else if (args.contains("path")) {
        if (!CameraObjects::parsePath(args.value("path").toString(), &path, &err)) return makeErrorResult("Error: " + err);
        const CameraObjects::Lens lens = lensFromArgs(args);
        if (!CameraObjects::validateLens(lens, &err)) return makeErrorResult("Error: " + err);
        if (so.end < 0.0f && path.keys.back().time > 0.0f) so.end = path.keys.back().time;
        shotAt = [path, lens](float t, CameraObjects::Shot* s) {
            Ogre::Vector3 p, tg;
            CameraObjects::evaluate(path, t, &p, &tg);
            s->position = p; s->orientation = CameraObjects::lookAt(p, tg); s->lens = lens;
            return true;
        };
    } else {
        return makeErrorResult("Error: give 'camera' (a camera object) or 'path' (\"t:px,py,pz>tx,ty,tz;...\")");
    }

    QList<Ogre::Entity*> ents;
    for (Ogre::MovableObject* o : Manager::getSingleton()->getEntities())
        if (o && o->getMovableType() == "Entity") ents.append(static_cast<Ogre::Entity*>(o));
    QList<QImage> frames;
    if (!CameraObjects::renderSequence(ents, shotAt, so, &frames, &err)) return makeErrorResult("Error: " + err);
    if (!QDir().mkpath(dir)) return makeErrorResult("Error: cannot create " + dir);
    QJsonArray files;
    for (int i = 0; i < frames.size(); ++i) {
        const QString f = QDir(dir).filePath(QStringLiteral("frame_%1.png").arg(i, 4, 10, QLatin1Char('0')));
        if (!frames[i].save(f)) return makeErrorResult("Error: cannot write " + f);
        files.append(f);
    }
    return makeSuccessResult(json(QJsonObject{{"frames", int(frames.size())}, {"fps", double(so.fps)}, {"files", files}}));
}

QJsonObject MCPServer::toolCreateText(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "create_text");
    const QString text = args.value("text").toString();
    if (text.trimmed().isEmpty()) return makeErrorResult("Error: 'text' is required");
    TextMesh::ExtrudeOptions eo;
    eo.depth = float(args.value("depth").toDouble(0.2));
    eo.center = args.value("center").toBool(true);
    eo.bevel = float(args.value("bevel").toDouble(0.0));
    if (!(eo.bevel >= 0.0f) || !std::isfinite(eo.bevel)) return makeErrorResult("Error: 'bevel' must be >= 0");
    const QString curveName = args.value("along_curve").toString();
    if (!curveName.isEmpty()) eo.center = false; // the curve places the text: x = distance along the path
    TextMesh::MeshResult r = TextMesh::textToMesh(text, args.value("font").toString(), float(args.value("size").toDouble(1.0)), eo);
    if (!r.ok()) return makeErrorResult("Error: " + r.error);
    if (!curveName.isEmpty()) {
        Manager* mgr = Manager::getSingleton();
        if (!mgr->hasSceneNode(curveName)) return makeErrorResult(QStringLiteral("Error: no curve named '%1'").arg(curveName));
        Ogre::SceneNode* cn = mgr->getSceneMgr()->getSceneNode(curveName.toStdString());
        if (!CurveObjects::isCurve(cn)) return makeErrorResult(QStringLiteral("Error: '%1' is not a curve object").arg(curveName));
        QString berr;
        if (!TextMesh::bendAlongPath(r.mesh, CurveObjects::sampleWorld(cn), float(args.value("curve_offset").toDouble(0.0)), &berr))
            return makeErrorResult("Error: " + berr);
    }
    return createFromSubMesh(this, r.mesh, args.value("name").toString("Text"), args.value("material").toString(), /*recomputeNormals=*/false);
}

namespace {
bool curveFromArgs(const QJsonObject& args, CurveObjects::Curve* c, QString* err)
{
    if (args.contains("points")) {
        std::vector<Ogre::Vector3> pts;
        if (!vec3List(args.value("points"), &pts)) { *err = QStringLiteral("'points' must be an array of at least 2 [x, y, z] points"); return false; }
        c->points = std::move(pts);
    }
    if (args.contains("closed")) c->closed = args.value("closed").toBool();
    if (args.contains("smooth")) c->smooth = args.value("smooth").toBool();
    if (args.contains("samples_per_span")) c->samplesPerSpan = args.value("samples_per_span").toInt();
    return CurveObjects::validate(*c, err);
}

} // namespace

QJsonObject MCPServer::toolCreateCurve(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "create_curve");
    const QString name = args.value("name").toString();
    if (name.isEmpty()) return makeErrorResult("Error: 'name' is required");
    CurveObjects::Curve c;
    QString err;
    if (!args.contains("points")) return makeErrorResult("Error: 'points' is required");
    if (!curveFromArgs(args, &c, &err)) return makeErrorResult("Error: " + err);
    Ogre::Vector3 pos(0, 0, 0);
    if (args.contains("position") && !vec3Arg(args.value("position"), &pos)) return makeErrorResult("Error: 'position' must be [x,y,z]");
    if (Manager::getSingleton()->hasSceneNode(name)) return makeErrorResult(QStringLiteral("Error: a node named '%1' already exists").arg(name));
    auto* cmd = new BuildNodesCommand(QStringLiteral("Create curve %1").arg(name), [name, pos, c]() {
        QString e;
        return CurveObjects::create(name, pos, c, &e) ? QStringList{name} : QStringList();
    });
    UndoManager::getSingleton()->push(cmd);
    if (cmd->names().isEmpty()) return makeErrorResult("Error: could not create the curve");
    return makeSuccessResult(json(QJsonObject{{"curve", name}, {"points", int(c.points.size())},
        {"hint", "use it as a sweep path: create_sweep {path_curve:'<name>', profile:[...]}"}}));
}

QJsonObject MCPServer::toolSetCurvePoints(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "set_curve_points");
    const QString name = args.value("name").toString();
    Manager* m = Manager::getSingleton();
    if (!m->hasSceneNode(name)) return makeErrorResult(QStringLiteral("Error: no curve named '%1'").arg(name));
    Ogre::SceneNode* node = m->getSceneMgr()->getSceneNode(name.toStdString());
    CurveObjects::Curve before, after;
    if (!CurveObjects::get(node, &before)) return makeErrorResult(QStringLiteral("Error: '%1' is not a curve object").arg(name));
    after = before;
    QString err;
    if (!curveFromArgs(args, &after, &err)) return makeErrorResult("Error: " + err);
    UndoManager::getSingleton()->push(new CurveObjects::EditCommand(name, before, after));
    return makeSuccessResult(json(QJsonObject{{"curve", name}, {"points", int(after.points.size())}, {"closed", after.closed}}));
}

QJsonObject MCPServer::toolListCurves(const QJsonObject&)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "list_curves");
    QJsonArray arr;
    Manager* m = Manager::getSingleton();
    for (const QString& n : CurveObjects::names()) {
        CurveObjects::Curve c;
        CurveObjects::get(m->getSceneMgr()->getSceneNode(n.toStdString()), &c);
        QJsonArray pts;
        for (const Ogre::Vector3& p : c.points) pts.append(QJsonArray{p.x, p.y, p.z});
        arr.append(QJsonObject{{"name", n}, {"points", pts}, {"closed", c.closed}, {"smooth", c.smooth}, {"samples_per_span", c.samplesPerSpan}});
    }
    return makeSuccessResult(json(QJsonObject{{"curves", arr}}));
}

QJsonObject MCPServer::toolSculptSetBrush(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "sculpt_set_brush");
    SculptController* sc = SculptController::instance();
    if (args.contains("mode") && !sc->setMode(args.value("mode").toString()))
        return makeErrorResult("Error: 'mode' must be grab, smooth, inflate, pinch, flatten or crease");
    if (args.contains("falloff") && !sc->setFalloff(args.value("falloff").toString()))
        return makeErrorResult("Error: 'falloff' must be smooth, sphere, linear or sharp");
    if (args.contains("mirror_axis") && !sc->setMirrorAxis(args.value("mirror_axis").toString()))
        return makeErrorResult("Error: 'mirror_axis' must be off, x, y or z");
    if (args.contains("radius")) sc->setRadius(args.value("radius").toDouble());
    if (args.contains("strength")) sc->setStrength(args.value("strength").toDouble());
    if (args.contains("enabled") && !sc->setEnabled(args.value("enabled").toBool()))
        return makeErrorResult("Error: " + sc->status());
    return makeSuccessResult(json(QJsonObject{{"enabled", sc->enabled()}, {"mode", sc->mode()}, {"radius", sc->radius()},
                                              {"strength", sc->strength()}, {"falloff", sc->falloff()}, {"mirror_axis", sc->mirrorAxis()},
                                              {"can_sculpt", sc->canSculpt()}}));
}

QJsonObject MCPServer::toolLookThroughCamera(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "look_through_camera");
    auto* top = TransformOperator::getSingleton();
    OgreWidget* widget = top ? top->getActiveWidget() : nullptr;
    if (!widget && m_mainWindow) widget = m_mainWindow->findChild<OgreWidget*>();
    if (!widget) return makeErrorResult("Error: no active viewport (look-through needs the GUI)");
    if (args.contains("enabled") && !args.value("enabled").toBool()) {
        const bool was = CameraObjects::exitLookThrough(widget);
        return makeSuccessResult(json(QJsonObject{{"looking_through", ""}, {"restored", was}}));
    }
    const QString name = args.value("camera").toString();
    QString err;
    if (!CameraObjects::lookThrough(widget, name, &err)) return makeErrorResult("Error: " + err);
    return makeSuccessResult(json(QJsonObject{{"looking_through", name}}));
}

QJsonObject MCPServer::toolSculptStroke(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "sculpt_stroke");
    auto* top = TransformOperator::getSingleton();
    OgreWidget* widget = top ? top->getActiveWidget() : nullptr;
    if (!widget && m_mainWindow) widget = m_mainWindow->findChild<OgreWidget*>();
    if (!widget) return makeErrorResult("Error: no active viewport (the sculpt stroke needs the GUI)");
    std::vector<QPoint> screen;
    std::vector<Ogre::Vector3> world;
    for (const QJsonValue& v : args.value("points").toArray()) {
        const QJsonArray a = v.toArray();
        if (a.size() != 2) return makeErrorResult("Error: every 'points' entry must be [x,y] in viewport pixels");
        screen.emplace_back(int(a[0].toDouble()), int(a[1].toDouble()));
    }
    for (const QJsonValue& v : args.value("world_points").toArray()) {
        const QJsonArray a = v.toArray();
        if (a.size() != 3) return makeErrorResult("Error: every 'world_points' entry must be [x,y,z]");
        world.emplace_back(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble()));
    }
    QString err;
    const int dabs = SculptController::instance()->strokePoints(widget, screen, world, &err);
    if (dabs < 0) return makeErrorResult("Error: " + err);
    return makeSuccessResult(json(QJsonObject{{"dabs", dabs}}));
}

QJsonObject MCPServer::toolEditModeSet(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "edit_mode_set");
    EditModeController* em = EditModeController::instance();
    if (args.contains("enabled")) {
        const bool want = args.value("enabled").toBool();
        if (want && !em->isEditModeActive() && !em->enterEditMode()) return makeErrorResult("Error: select a mesh first (select_entity), then enter Edit Mode");
        if (!want && em->isEditModeActive()) em->exitEditMode(true);
    }
    if (args.contains("symmetry_axis")) {
        const QString a = args.value("symmetry_axis").toString().toLower();
        if (a != "off" && a != "x" && a != "y" && a != "z") return makeErrorResult("Error: symmetry_axis must be off, x, y or z");
        em->setSymmetryAxis(a == "x" ? 0 : a == "y" ? 1 : a == "z" ? 2 : -1);
    }
    if (args.contains("proportional")) em->setProportionalEnabled(args.value("proportional").toBool());
    if (args.contains("radius")) em->setProportionalRadius(args.value("radius").toDouble());
    if (args.contains("connected_only")) em->setProportionalConnectedOnly(args.value("connected_only").toBool());
    if (args.contains("falloff") && (em->setProportionalFalloff(args.value("falloff").toString()), em->proportionalFalloff() != args.value("falloff").toString().toLower()))
        return makeErrorResult("Error: falloff must be smooth, sphere, linear or sharp");
    if (args.contains("vertices")) {
        if (!em->isEditModeActive()) return makeErrorResult("Error: not in Edit Mode (edit_mode_set {enabled:true})");
        em->setSelectionMode(EditModeController::VertexMode);
        em->deselectAll();
        const int n = em->totalVertexCountForEdit();
        bool first = true;
        for (const QJsonValue& v : args.value("vertices").toArray()) {
            const int gi = v.toInt(-1);
            if (gi < 0 || gi >= n) return makeErrorResult(QStringLiteral("Error: vertex index %1 out of range (0..%2)").arg(gi).arg(n - 1));
            em->selectVertex(gi, !first);
            first = false;
        }
    }
    if (args.contains("faces")) {
        if (!em->isEditModeActive()) return makeErrorResult("Error: not in Edit Mode (edit_mode_set {enabled:true})");
        em->setSelectionMode(EditModeController::FaceMode);
        em->deselectAll();
        bool first = true;
        for (const QJsonValue& v : args.value("faces").toArray()) { em->selectFace(v.toInt(-1), !first); first = false; }
    }
    if (args.contains("inset")) {
        const QString a = args.value("inset").toString();
        if (a == "begin") { if (!em->beginInset(args.value("individual").toBool(false))) return makeErrorResult("Error: select faces first (edit_mode_set {faces:[...]}) in Edit Mode"); }
        else if (a == "commit") em->commitInset();
        else if (a == "cancel") em->cancelInset();
        else return makeErrorResult("Error: inset must be begin, commit or cancel");
    }
    if (args.contains("inset_to")) {
        const QJsonArray t = args.value("inset_to").toArray();
        if (!em->insetSessionActive() || t.size() != 2) return makeErrorResult("Error: inset_to [thickness, depth] needs an active inset session (inset:'begin')");
        em->updateInset(t[0].toDouble(), t[1].toDouble());
    }
    QJsonObject o{{"edit_mode", em->isEditModeActive()}, {"inset_active", em->insetSessionActive()}, {"selected_faces", int(em->selectedFaces().size())}, {"selected_vertices", int(em->selectedVertices().size())},
                  {"proportional", em->proportionalEnabled()}, {"radius", em->proportionalRadius()}, {"falloff", em->proportionalFalloff()},
                  {"connected_only", em->proportionalConnectedOnly()}, {"symmetry_axis", em->symmetryAxis()},
                  {"vertex_count", em->totalVertexCountForEdit()}};
    QJsonArray pos;
    for (const QJsonValue& v : args.value("report").toArray()) {
        Ogre::Vector3 p;
        if (em->vertexPositionAt(v.toInt(-1), &p)) pos.append(QJsonObject{{"index", v.toInt()}, {"position", QJsonArray{p.x, p.y, p.z}}});
    }
    if (!pos.isEmpty()) o["positions"] = pos;
    return makeSuccessResult(json(o));
}

void MCPServer::appendDccToolDefs(QJsonArray& tools)
{
    const auto str = [](const char* d) { return QJsonObject{{"type", "string"}, {"description", d}}; };
    const auto integer = [](const char* d) { return QJsonObject{{"type", "integer"}, {"description", d}}; };
    const auto number = [](const char* d) { return QJsonObject{{"type", "number"}, {"description", d}}; };
    const auto boolean = [](const char* d) { return QJsonObject{{"type", "boolean"}, {"description", d}}; };
    const auto add = [&](const char* name, const char* desc, QJsonObject props, const QStringList& required) {
        QJsonObject schema{{"type", "object"}, {"properties", props}};
        if (!required.isEmpty()) schema["required"] = QJsonArray::fromStringList(required);
        tools.append(buildToolDefinition(QString::fromLatin1(name), QString::fromLatin1(desc), schema));
    };
    add("boolean_meshes",
        "Boolean (union, difference or intersect) of two closed meshes. The result REPLACES entity_a's mesh (entity_b is left in place; delete it separately). "
        "Materials of both operands are kept, cut faces take the material of the mesh they came from. Open/non-manifold input fails with a message naming the mesh. Undoable.",
        {{"entity_a", str("Mesh that receives the result")}, {"entity_b", str("The other operand (the tool for 'difference')")},
         {"op", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"union", "difference", "intersect"}}, {"description", "Boolean operation"}}}},
        {"entity_a", "entity_b", "op"});
    add("edit_mesh_op",
        "Modeling op on one submesh (triangle meshes; the mesh is rebuilt, undoable). op = inset {faces[], thickness, depth, individual} | "
        "bridge {loop_a[], loop_b[], closed, segments} (equal vertex counts) | solidify {thickness} | "
        "symmetrize {axis x|y|z, keep positive|negative, offset} (cut at the plane, mirror the half) | "
        "bisect {normal [x,y,z] or axis, offset, keep positive|negative, fill} (cut at the plane, keep one side, cap the cut) | "
        "proportional_move {vertices[], delta[x,y,z], radius, falloff smooth|sphere|linear|sharp, connected_only, mirror_axis} "
        "(soft selection; mirror_axis moves the counterpart vertices with the reflected delta) | "
        "weighted_normals {weight area|angle|area_angle} | auto_smooth {angle, weight} (hard edges past the angle, split per smoothing group) | "
        "sculpt {mode grab|smooth|inflate|pinch|flatten|crease, points[[x,y,z]], radius, strength, falloff, delta (grab), mirror_axis} | "
        "voxel_remesh {resolution 16..512, default 96} (one closed manifold surface; UVs are dropped - re-unwrap). "
        "Add as_morph:'Name' to a sculpt to store the stroke as a NEW MORPH TARGET instead of changing the mesh. Face/vertex indices are local to the submesh.",
        {{"entity_name", str("Mesh to edit")},
         {"op", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"inset", "bridge", "solidify", "symmetrize", "proportional_move", "weighted_normals", "auto_smooth", "sculpt", "voxel_remesh", "bisect"}}, {"description", "Operation"}}},
         {"submesh", integer("Submesh index (default 0)")},
         {"faces", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "inset: local triangle indices"}}},
         {"thickness", number("inset distance / solidify wall (0 = auto)")}, {"depth", number("inset: push along the normal")},
         {"individual", boolean("inset every face on its own")},
         {"loop_a", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "bridge: first loop's vertices"}}},
         {"loop_b", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "bridge: second loop's vertices"}}},
         {"closed", boolean("bridge: loops are closed rings (default true)")}, {"segments", integer("bridge: rows (default 1)")},
         {"axis", str("symmetrize / bisect axis x|y|z")}, {"keep", str("symmetrize / bisect side: positive|negative")}, {"offset", number("symmetrize / bisect plane position")},
         {"normal", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "bisect: plane normal [x,y,z] (overrides axis)"}}},
         {"fill", boolean("bisect: cap the cut (default true)")},
         {"vertices", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "proportional_move: selected vertices"}}},
         {"delta", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "proportional_move: [x,y,z]"}}},
         {"radius", number("proportional_move falloff radius")}, {"falloff", str("smooth|sphere|linear|sharp")},
         {"connected_only", boolean("measure the falloff along mesh edges")}, {"mirror_axis", str("also move the mirror counterparts (x|y|z)")},
         {"mode", str("sculpt brush: grab|smooth|inflate|pinch|flatten|crease")},
         {"points", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "sculpt dab positions [[x,y,z],...] in mesh-local space"}}},
         {"strength", number("sculpt strength 0..1")}, {"weight", str("normals weighting: area|angle|area_angle")},
         {"angle", number("auto_smooth threshold in degrees")}, {"as_morph", str("sculpt: save the stroke as this morph target instead of editing the mesh")}},
        {"entity_name", "op"});
    add("simulate_physics",
        "Run a physics simulation and BAKE it into the scene as animation (no runtime physics). mode 'rigid': dynamic/static bodies from the meshes' bounds "
        "-> a node-animation clip (entities[], static[] name substrings, shape box|sphere|capsule|hull, ground true|height). "
        "mode 'ragdoll': capsules + joint limits from the entity's skeleton, simulated from its CURRENT pose -> a skeletal clip "
        "(entity, ground_height, ground_angle degrees about Z, total_mass, limit_scale). "
        "mode 'cloth': XPBD cloth on a single-submesh mesh -> a vertex-animation clip (entity, pin[] or pin_top, colliders[], ground, wind, stretch_compliance, bend_compliance); "
        "export it with bake_vat mode mesh-anim. Fixed timestep, deterministic. Common: frames, fps, substeps, gravity [x,y,z], clip.",
        {{"mode", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"rigid", "ragdoll", "cloth"}}, {"description", "Simulation kind"}}},
         {"frames", integer("Output frames incl. the start pose (default 60)")}, {"fps", number("Frames per second (default 30)")},
         {"substeps", integer("Physics steps per frame (default 8)")}, {"clip", str("Name of the clip to create")},
         {"gravity", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "[x,y,z]"}}},
         {"entity", str("ragdoll / cloth: the mesh")},
         {"entities", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"description", "rigid: name substrings to simulate (default all)"}}},
         {"static", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"description", "rigid: name substrings that stay fixed"}}},
         {"shape", str("rigid: box|sphere|capsule|hull")}, {"ground", QJsonObject{{"description", "rigid/cloth: true or a height adds a floor"}}},
         {"ground_height", number("ragdoll floor height")}, {"ground_angle", number("ragdoll floor tilt, degrees about Z")},
         {"total_mass", number("ragdoll total mass in kg")}, {"ignore_clip_range", boolean("ragdoll: do not widen joint limits to the range the rig's own clips use")},
         {"limit_scale", number("ragdoll joint range multiplier")},
         {"pin", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "cloth: pinned vertex indices"}}},
         {"pin_top", number("cloth: pin the top fraction of the mesh")},
         {"colliders", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "object"}}}, {"description", "cloth: {type:sphere|capsule|plane,...}"}}},
         {"wind", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "cloth wind acceleration [x,y,z]"}}},
         {"stretch_compliance", number("cloth stretch softness (0 = rigid)")}, {"bend_compliance", number("cloth bend softness")},
         {"self_collision", boolean("cloth: particles of different parts push each other apart (default false)")},
         {"self_distance", number("cloth self collision spacing (0 = half the mean edge length)")}},
        {"mode"});
    add("create_lathe",
        "Create a new mesh by revolving a profile about the Y axis. profile = [[radius, height], ...] bottom to top (radius >= 0), angle 360 closes the ring. Undoable.",
        {{"profile", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "[[radius, height], ...]"}}},
         {"segments", integer("Segments around the axis (default 32)")}, {"angle", number("Sweep angle in degrees (default 360)")},
         {"name", str("Name for the new node")}, {"material", str("Material name")}},
        {"profile"});
    add("create_sweep",
        "Create a new mesh by extruding a 2D profile along a 3D path (parallel-transport frames, no twist). closed_profile joins the profile ends (a tube), "
        "closed_path loops the path (a torus), smooth resamples the path through a Catmull-Rom curve, start_scale/end_scale taper it. "
        "Instead of 'path' pass path_curve = the name of a curve object (create_curve): its sampled points in world space are the path and a closed curve sweeps into a loop. Undoable.",
        {{"profile", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "[[x, y], ...]"}}},
         {"path", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "[[x, y, z], ...] (or use path_curve)"}}},
         {"path_curve", str("Name of a curve object to use as the path")},
         {"closed_profile", boolean("default true")}, {"closed_path", boolean("default false")}, {"smooth", boolean("Catmull-Rom the path")},
         {"samples_per_span", integer("Samples per span when smooth (default 8)")}, {"start_scale", number("Profile scale at the path start")},
         {"end_scale", number("Profile scale at the path end")}, {"name", str("Name for the new node")}, {"material", str("Material name")}},
        {"profile"});
    add("scatter_instances",
        "Scatter copies of 'source' over the surface of 'surface' (area-weighted random points, deterministic per seed). Each copy is a node duplicate sharing the source mesh. "
        "faces restricts it to triangles (e.g. a segmentation part). Undoable as one step.",
        {{"surface", str("Mesh to scatter on")}, {"source", str("Mesh to copy")}, {"count", integer("Instances (default 50, max 5000)")},
         {"seed", integer("Random seed (default 1)")}, {"min_scale", number("Default 0.8")}, {"max_scale", number("Default 1.2")},
         {"align_to_normal", boolean("Instance +Y follows the surface normal (default true)")}, {"tilt_jitter", number("Random lean in degrees")},
         {"yaw_jitter", number("Random spin in degrees (default 360)")}, {"min_distance", number("Minimum spacing between instances")},
         {"faces", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "Restrict to these triangles"}}},
         {"submesh", integer("Surface submesh (default 0)")}},
        {"surface", "source"});
    add("create_camera",
        "Create a camera object (a node tagged as a camera) at position looking at target, with a lens. Animate it with set_node_keyframe (translate + rotation [w,x,y,z]) on the node of the same name "
        "(position/rotation keys), then render_camera_sequence. Undoable.",
        {{"name", str("Camera / node name (unique)")},
         {"position", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "[x,y,z]"}}},
         {"target", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "Look-at point [x,y,z] (default origin)"}}},
         {"fov", number("Vertical field of view in degrees (default 45)")}, {"near", number("Near clip (default 0.05)")}, {"far", number("Far clip (default 10000)")}},
        {"name", "position"});
    add("list_cameras", "List the camera objects in the scene with their position and lens.", {}, {});
    add("render_camera_sequence",
        "Render the scene through a camera over time, one PNG per frame into output_dir. The camera is a camera object (animated by its node clips) or an inline path "
        "'time:px,py,pz>tx,ty,tz;...'. Every node animation clip plays (or only node_clip); animation plays a skeletal clip on the meshes. end defaults to the longest clip / last path key.",
        {{"camera", str("Camera object name")}, {"path", str("Inline camera path instead of an object")},
         {"output_dir", str("Directory for frame_0000.png ...")}, {"fps", number("Frames per second (default 24)")},
         {"start", number("Start time in seconds (default 0)")}, {"end", number("End time in seconds")},
         {"width", integer("Pixels (default 640)")}, {"height", integer("Pixels (default 360)")},
         {"node_clip", str("Only drive this node animation clip")}, {"animation", str("Skeletal animation to play on the meshes")},
         {"studio", boolean("Three-point studio lighting")},
         {"fov", number("Lens fov for an inline path")}, {"near", number("Near clip for an inline path")}, {"far", number("Far clip for an inline path")}},
        {"output_dir"});
    add("create_text",
        "Create 3D text: the glyph outlines of 'text' in a system font, triangulated (holes in O, B, 8 ... handled) and extruded into a closed solid facing +Z. "
        "'\\n' starts a new line. Undoable.",
        {{"text", str("The text (max 2000 characters)")}, {"font", str("Font family (default: the system sans-serif)")},
         {"size", number("Height of one em in scene units (default 1)")}, {"depth", number("Extrusion thickness (default 0.2)")},
         {"bevel", number("45-degree chamfer width on the front/back edges (default 0 = square; clamped below depth/2)")},
         {"along_curve", str("Curve object to bend the text along (x becomes distance along the path, up stays +Y); the mesh is created in world space")},
         {"curve_offset", number("Distance along the curve where the text starts (default 0)")},
         {"center", boolean("Centre the text on the origin (default true; ignored with along_curve)")}, {"name", str("Node name (default Text)")}, {"material", str("Material name")}},
        {"text"});
    add("create_curve",
        "Create an editable curve object (Catmull-Rom through the points, drawn in the viewport). It can be moved like any node and is a path for create_sweep {path_curve}. Undoable.",
        {{"name", str("Curve / node name (unique)")},
         {"points", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "[[x,y,z], ...] (at least 2), local to the curve node"}}},
         {"closed", boolean("Close the loop (needs 3+ points)")}, {"smooth", boolean("Catmull-Rom through the points (default true; false = straight segments)")},
         {"samples_per_span", integer("Samples per segment, 1..64 (default 8)")},
         {"position", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "Node position [x,y,z] (default origin)"}}}},
        {"name", "points"});
    add("set_curve_points",
        "Replace a curve object's control points and/or closed / smooth / samples_per_span. Undoable.",
        {{"name", str("Curve name")},
         {"points", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "New [[x,y,z], ...]"}}},
         {"closed", boolean("Close the loop")}, {"smooth", boolean("Catmull-Rom (true) or straight segments (false)")},
         {"samples_per_span", integer("Samples per segment, 1..64")}},
        {"name"});
    add("edit_mode_set",
        "Enter/leave Edit Mode on the selected mesh, select vertices by global index (replaces the selection), and set the proportional-editing / symmetry options the live gizmo drag uses "
        "(the mouse wheel resizes the radius during a drag). 'report' lists vertex indices whose mesh-local positions to return.",
        {{"enabled", boolean("Enter (true) or leave (false) Edit Mode")},
         {"vertices", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "Global vertex indices to select"}}},
         {"report", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "Vertex indices to report positions for"}}},
         {"faces", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "Global triangle indices to select (Face mode, replaces the selection)"}}},
         {"inset", str("Interactive inset session: begin (needs selected faces) | commit | cancel")},
         {"inset_to", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "[thickness, depth] for the live inset preview"}}},
         {"individual", boolean("inset begin: inset each face on its own")},
         {"proportional", boolean("Proportional editing on/off")}, {"radius", number("Falloff radius in mesh-local units")},
         {"falloff", str("smooth, sphere, linear or sharp")}, {"connected_only", boolean("Geodesic (follow the surface) instead of straight distance")},
         {"symmetry_axis", str("off, x, y or z")}}, {});
    add("sculpt_set_brush",
        "Configure and arm/disarm the viewport sculpt brush (left-drag over the single selected static mesh sculpts it live; one undo step per stroke). "
        "radius is a fraction of the mesh's bounding-box diagonal.",
        {{"enabled", boolean("Arm (true) or disarm (false) the brush; arming needs exactly one selected static mesh outside Edit Mode")},
         {"mode", str("grab, smooth, inflate, pinch, flatten or crease")}, {"radius", number("0.005..0.8 of the bbox diagonal (default 0.08)")},
         {"strength", number("0..1 (default 0.5)")}, {"falloff", str("smooth, sphere, linear or sharp")},
         {"mirror_axis", str("off, x, y or z (mesh-local)")}}, {});
    add("sculpt_stroke",
        "Run one sculpt stroke through the same path as a mouse drag: 'points' are viewport pixels (like a mouse position) or 'world_points' are projected through the active "
        "camera. The brush must be armed (sculpt_set_brush {enabled:true}). One undo step.",
        {{"points", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "[[px,py], ...] in viewport pixels"}}},
         {"world_points", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "[[x,y,z], ...] world positions"}}}}, {});
    add("look_through_camera",
        "Look through a camera object in the active viewport (position, direction and lens of the shot; roll is not carried). "
        "enabled:false restores the previous view.",
        {{"camera", str("Camera object name")}, {"enabled", boolean("false = leave the camera view and restore the previous one")}}, {});
    add("list_curves", "List the curve objects with their control points.", {}, {});
    add("bake_maps",
        "Bake high-poly detail onto a low-poly mesh (which needs UVs): writes one PNG (or EXR) per requested map into output_dir. "
        "Maps: normal, normal_object, ao, position, thickness, height, id, curvature. "
        "Pass low+high entity names, or groups:true to bake every '<name>_low' / '<name>_high' pair in the scene.",
        {{"low", str("Low-poly entity (needs UVs); omit with groups:true")}, {"high", str("High-poly entity; omit with groups:true")},
         {"groups", boolean("Bake every <name>_low/<name>_high pair found in the scene")},
         {"format", str("png (default) or exr (32-bit float, keeps full precision)")},
         {"maps", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"description", "Maps to bake"}}},
         {"output_dir", str("Directory for the PNGs")}, {"resolution", integer("Square size in pixels (default 1024)")},
         {"padding", integer("Edge dilation in pixels (default 8)")}, {"cage", number("Ray start offset (default 2% of the high bounds)")},
         {"ao_samples", integer("AO rays per texel (default 32)")}, {"directx", boolean("Flip the normal map green channel")},
         {"tangents", str("Tangent basis: mikk (default, MikkTSpace = Blender/Unity/glTF) or uv (per-triangle UV frame)")}},
        {"maps", "output_dir"});
}
