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
        "(soft selection; mirror_axis moves the counterpart vertices with the reflected delta). Face/vertex indices are local to the submesh.",
        {{"entity_name", str("Mesh to edit")},
         {"op", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"inset", "bridge", "solidify", "symmetrize", "proportional_move"}}, {"description", "Operation"}}},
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
         {"connected_only", boolean("measure the falloff along mesh edges")}, {"mirror_axis", str("also move the mirror counterparts (x|y|z)")}},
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
