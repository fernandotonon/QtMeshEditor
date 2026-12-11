/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

// MCP tools for the DCC-parity epic (#821): boolean_meshes (T2), bake_maps (T1).

#include "MCPServer.h"

#include "MapBaker.h"
#include "MapBakerCLI.h"
#include "MeshBooleanOps.h"
#include "ModelingScene.h"
#include "PhysicsScene.h"
#include "EditableMesh.h"
#include "Manager.h"
#include "ProceduralTools.h"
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
    Ogre::Entity* low = entityByArg(args, "low", &err);
    if (!low) return makeErrorResult(err);
    Ogre::Entity* high = entityByArg(args, "high", &err);
    if (!high) return makeErrorResult(err);
    const QString dir = args.value("output_dir").toString();
    if (dir.isEmpty()) return makeErrorResult("Error: 'output_dir' is required");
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

    MapBaker::Mesh lm, hm;
    if (!MapBakerCLI::meshFromEntity(low, &lm, &err)) return makeErrorResult("Error: low: " + err);
    if (!MapBakerCLI::meshFromEntity(high, &hm, &err)) return makeErrorResult("Error: high: " + err);
    const MapBaker::Result r = MapBaker::bake(lm, hm, maps, opt);
    if (!r.ok()) return makeErrorResult("Error: " + r.error);
    if (!QDir().mkpath(dir)) return makeErrorResult("Error: cannot create " + dir);
    QJsonArray written;
    const QString stem = QString::fromStdString(low->getName());
    for (const auto& kv : r.maps) {
        const QString path = QDir(dir).filePath(QStringLiteral("%1_%2.png").arg(stem, MapBaker::mapId(kv.first)));
        if (!kv.second.save(path)) return makeErrorResult("Error: cannot write " + path);
        written.append(path);
    }
    return makeSuccessResult(json(QJsonObject{{"written", written}, {"texelsCovered", r.texelsCovered},
                                              {"texelsHit", r.texelsHit}, {"cageDistance", double(r.cageDistance)}}));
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
    UndoManager::getSingleton()->push(new SubMeshPlanCommand(
        std::move(plan), QStringLiteral("Mesh op %1").arg(op), QStringLiteral("mesh.modeling")));
    Ogre::Entity* res = SceneOps::findEntity(name);
    return makeSuccessResult(json(QJsonObject{{"entity", QString::fromStdString(name)}, {"op", op},
                                              {"submeshes", res ? int(res->getNumSubEntities()) : 0}}));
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
            for (const QString& n : mNames)
                if (m->hasSceneNode(n)) m->destroySceneNode(m->getSceneMgr()->getSceneNode(n.toStdString()));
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

QJsonObject createFromSubMesh(MCPServer* self, EditableSubMesh sm, const QString& baseName, const QString& material)
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr) return MCPServer::makeErrorResultPublic("Error: no scene");
    sm.materialName = material.toStdString();
    EditableMesh em;
    em.subMeshes().push_back(std::move(sm));
    static int counter = 0;
    const QString unique = QStringLiteral("%1_%2").arg(baseName).arg(++counter);
    Ogre::MeshPtr mesh = em.createNewMesh(unique.toStdString(), true);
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
    if (!vec3List(args.value("path"), &path)) return makeErrorResult("Error: 'path' must be an array of at least 2 [x, y, z] points");
    if (args.value("smooth").toBool(false)) path = ProceduralTools::sampleCurve(path, args.value("samples_per_span").toInt(8), args.value("closed_path").toBool(false));
    const ProceduralTools::MeshResult r = ProceduralTools::sweep(profile, path, args.value("closed_profile").toBool(true),
        args.value("closed_path").toBool(false), float(args.value("start_scale").toDouble(1.0)), float(args.value("end_scale").toDouble(1.0)));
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
        "proportional_move {vertices[], delta[x,y,z], radius, falloff smooth|sphere|linear|sharp, connected_only, mirror_axis} "
        "(soft selection; mirror_axis moves the counterpart vertices with the reflected delta) | "
        "weighted_normals {weight area|angle|area_angle} | auto_smooth {angle, weight} (hard edges past the angle, split per smoothing group) | "
        "sculpt {mode grab|smooth|inflate|pinch|flatten|crease, points[[x,y,z]], radius, strength, falloff, delta (grab), mirror_axis}. "
        "Add as_morph:'Name' to a sculpt to store the stroke as a NEW MORPH TARGET instead of changing the mesh. Face/vertex indices are local to the submesh.",
        {{"entity_name", str("Mesh to edit")},
         {"op", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"inset", "bridge", "solidify", "symmetrize", "proportional_move", "weighted_normals", "auto_smooth", "sculpt"}}, {"description", "Operation"}}},
         {"submesh", integer("Submesh index (default 0)")},
         {"faces", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "inset: local triangle indices"}}},
         {"thickness", number("inset distance / solidify wall (0 = auto)")}, {"depth", number("inset: push along the normal")},
         {"individual", boolean("inset every face on its own")},
         {"loop_a", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "bridge: first loop's vertices"}}},
         {"loop_b", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "bridge: second loop's vertices"}}},
         {"closed", boolean("bridge: loops are closed rings (default true)")}, {"segments", integer("bridge: rows (default 1)")},
         {"axis", str("symmetrize axis x|y|z")}, {"keep", str("symmetrize side: positive|negative")}, {"offset", number("symmetrize plane position")},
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
         {"total_mass", number("ragdoll total mass in kg")}, {"limit_scale", number("ragdoll joint range multiplier")},
         {"pin", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", "cloth: pinned vertex indices"}}},
         {"pin_top", number("cloth: pin the top fraction of the mesh")},
         {"colliders", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "object"}}}, {"description", "cloth: {type:sphere|capsule|plane,...}"}}},
         {"wind", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", "cloth wind acceleration [x,y,z]"}}},
         {"stretch_compliance", number("cloth stretch softness (0 = rigid)")}, {"bend_compliance", number("cloth bend softness")}},
        {"mode"});
    add("create_lathe",
        "Create a new mesh by revolving a profile about the Y axis. profile = [[radius, height], ...] bottom to top (radius >= 0), angle 360 closes the ring. Undoable.",
        {{"profile", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "[[radius, height], ...]"}}},
         {"segments", integer("Segments around the axis (default 32)")}, {"angle", number("Sweep angle in degrees (default 360)")},
         {"name", str("Name for the new node")}, {"material", str("Material name")}},
        {"profile"});
    add("create_sweep",
        "Create a new mesh by extruding a 2D profile along a 3D path (parallel-transport frames, no twist). closed_profile joins the profile ends (a tube), "
        "closed_path loops the path (a torus), smooth resamples the path through a Catmull-Rom curve, start_scale/end_scale taper it. Undoable.",
        {{"profile", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "[[x, y], ...]"}}},
         {"path", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "array"}}}, {"description", "[[x, y, z], ...]"}}},
         {"closed_profile", boolean("default true")}, {"closed_path", boolean("default false")}, {"smooth", boolean("Catmull-Rom the path")},
         {"samples_per_span", integer("Samples per span when smooth (default 8)")}, {"start_scale", number("Profile scale at the path start")},
         {"end_scale", number("Profile scale at the path end")}, {"name", str("Name for the new node")}, {"material", str("Material name")}},
        {"profile", "path"});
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
    add("bake_maps",
        "Bake high-poly detail onto a low-poly mesh (which needs UVs): writes one PNG per requested map into output_dir. "
        "Maps: normal, normal_object, ao, position, thickness, height, id, curvature.",
        {{"low", str("Low-poly entity (needs UVs)")}, {"high", str("High-poly entity")},
         {"maps", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"description", "Maps to bake"}}},
         {"output_dir", str("Directory for the PNGs")}, {"resolution", integer("Square size in pixels (default 1024)")},
         {"padding", integer("Edge dilation in pixels (default 8)")}, {"cage", number("Ray start offset (default 2% of the high bounds)")},
         {"ao_samples", integer("AO rays per texel (default 32)")}, {"directx", boolean("Flip the normal map green channel")}},
        {"low", "high", "maps", "output_dir"});
}
