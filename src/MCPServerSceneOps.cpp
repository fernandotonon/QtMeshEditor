/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

// MCP tools for the SceneOps epic (#623): submesh visibility / move / join /
// split / remove and entity-to-node moves. Thin wrappers over SceneOps and the
// same undo commands the Scene tree uses.

#include "MCPServer.h"

#include "Manager.h"
#include "SceneOps.h"
#include "SentryReporter.h"
#include "UndoManager.h"
#include "commands/SubMeshCommands.h"

#include <OgreEntity.h>
#include <OgreSceneNode.h>
#include <OgreSubEntity.h>

#include <QJsonArray>
#include <QJsonDocument>

#include <cmath>

namespace {

bool wholeNumber(const QJsonValue& v, int* out)
{
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    if (d != std::floor(d) || d < 0 || d > 1e9) return false;
    *out = static_cast<int>(d);
    return true;
}

bool indexList(const QJsonValue& v, std::vector<int>* out)
{
    if (!v.isArray()) return false;
    for (const QJsonValue& e : v.toArray()) {
        int i = 0;
        if (!wholeNumber(e, &i)) return false;
        out->push_back(i);
    }
    return true;
}

Ogre::Entity* entityArg(const QJsonObject& args, const char* key, QString* error)
{
    const QJsonValue v = args.value(QLatin1String(key));
    if (!v.isString() || v.toString().isEmpty()) {
        *error = QStringLiteral("Error: '%1' (entity name) is required").arg(QLatin1String(key));
        return nullptr;
    }
    Ogre::Entity* e = SceneOps::findEntity(v.toString().toStdString());
    if (!e) *error = QStringLiteral("Error: no entity named '%1'").arg(v.toString());
    return e;
}

QJsonObject describe(Ogre::Entity* e)
{
    QJsonArray subs;
    const auto& map = e->getMesh()->getSubMeshNameMap();
    for (unsigned i = 0; i < e->getNumSubEntities(); ++i) {
        QString name;
        for (const auto& kv : map)
            if (kv.second == i) name = QString::fromStdString(kv.first);
        subs.append(QJsonObject{
            {"index", static_cast<int>(i)}, {"name", name},
            {"material", QString::fromStdString(e->getSubEntity(i)->getMaterialName())},
            {"visible", e->getSubEntity(i)->isVisible()}});
    }
    return QJsonObject{{"entity", QString::fromStdString(e->getName())},
                       {"node", e->getParentSceneNode()
                                    ? QString::fromStdString(e->getParentSceneNode()->getName())
                                    : QString()},
                       {"submeshes", subs}};
}

QString json(const QJsonObject& o)
{
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

} // namespace

QJsonObject MCPServer::toolListSubmeshes(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "list_submeshes");
    QJsonArray out;
    if (args.contains("entity_name")) {
        QString err;
        Ogre::Entity* e = entityArg(args, "entity_name", &err);
        if (!e) return makeErrorResult(err);
        out.append(describe(e));
    } else if (Manager* mgr = Manager::getSingletonPtr()) {
        for (Ogre::Entity* e : mgr->getEntities())
            if (e && e->getMovableType() == "Entity") out.append(describe(e));
    }
    return makeSuccessResult(json(QJsonObject{{"entities", out}}));
}

QJsonObject MCPServer::toolSetSubmeshVisible(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "set_submesh_visible");
    QString err;
    Ogre::Entity* e = entityArg(args, "entity_name", &err);
    if (!e) return makeErrorResult(err);
    int idx = 0;
    if (!wholeNumber(args.value("submesh_index"), &idx) || idx >= static_cast<int>(e->getNumSubEntities()))
        return makeErrorResult("Error: 'submesh_index' must be a valid submesh index");
    if (!args.value("visible").isBool())
        return makeErrorResult("Error: 'visible' must be a boolean");
    const bool visible = args.value("visible").toBool();
    if (SceneOps::isSubEntityVisible(e->getName(), idx) != visible) // no-op requests add no undo step
        UndoManager::getSingleton()->push(
            new SetSubMeshVisibleCommand(e->getName(), idx, visible));
    return makeSuccessResult(json(describe(SceneOps::findEntity(e->getName()))));
}

namespace {
QJsonObject pushPlan(MCPServer* self, SceneOps::Plan plan, QUndoCommand* (*make)(SceneOps::Plan),
                     std::string entityName)
{
    Q_UNUSED(self);
    if (!plan.ok) return MCPServer::makeErrorResultPublic(QStringLiteral("Error: ") + plan.error);
    UndoManager::getSingleton()->push(make(std::move(plan)));
    Ogre::Entity* e = SceneOps::findEntity(entityName);
    return MCPServer::makeSuccessResultPublic(e ? json(describe(e)) : QStringLiteral("done"));
}
QUndoCommand* mkMove(SceneOps::Plan p) { return new MoveSubMeshCommand(std::move(p)); }
QUndoCommand* mkJoin(SceneOps::Plan p) { return new JoinSubMeshesCommand(std::move(p)); }
QUndoCommand* mkSplit(SceneOps::Plan p) { return new SplitSubMeshCommand(std::move(p)); }
QUndoCommand* mkRemove(SceneOps::Plan p) { return new RemoveSubMeshCommand(std::move(p)); }
} // namespace

QJsonObject MCPServer::toolMoveSubmesh(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "move_submesh");
    QString err;
    Ogre::Entity* src = entityArg(args, "entity_name", &err);
    if (!src) return makeErrorResult(err);
    Ogre::Entity* dst = entityArg(args, "target_entity_name", &err);
    if (!dst) return makeErrorResult(err);
    int idx = 0;
    if (!wholeNumber(args.value("submesh_index"), &idx))
        return makeErrorResult("Error: 'submesh_index' must be a non-negative integer");
    return pushPlan(this, SceneOps::planMove(src, idx, dst), mkMove, dst->getName());
}

QJsonObject MCPServer::toolJoinSubmeshes(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "join_submeshes");
    QString err;
    Ogre::Entity* e = entityArg(args, "entity_name", &err);
    if (!e) return makeErrorResult(err);
    std::vector<int> idx;
    if (!indexList(args.value("submesh_indices"), &idx))
        return makeErrorResult("Error: 'submesh_indices' must be an array of non-negative integers");
    const QJsonValue mat = args.value("material");
    if (!mat.isUndefined() && !mat.isString())
        return makeErrorResult("Error: 'material' must be a string");
    return pushPlan(this, SceneOps::planJoin(e, idx, mat.toString().toStdString()), mkJoin,
                    e->getName());
}

QJsonObject MCPServer::toolSplitSubmesh(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "split_submesh");
    QString err;
    Ogre::Entity* e = entityArg(args, "entity_name", &err);
    if (!e) return makeErrorResult(err);
    int idx = 0;
    if (!wholeNumber(args.value("submesh_index"), &idx))
        return makeErrorResult("Error: 'submesh_index' must be a non-negative integer");
    const QString mode = args.value("mode").toString();
    SceneOps::Plan plan;
    if (mode == QLatin1String("connected") || mode == QLatin1String("component")) {
        plan = SceneOps::planSplitByComponent(e, idx);
    } else if (mode == QLatin1String("material")) {
        plan = SceneOps::planSplitByMaterial(e, idx);
    } else if (mode == QLatin1String("selection")) {
        std::vector<int> faces;
        if (!indexList(args.value("faces"), &faces) || faces.empty())
            return makeErrorResult("Error: mode 'selection' needs 'faces', an array of face indices "
                                   "of that submesh");
        // Face indices are LOCAL to the submesh; resolve them through its polygons.
        SceneOps::SubMeshSet set;
        if (!SceneOps::readSet(e, set) || idx >= static_cast<int>(set.subs.size()))
            return makeErrorResult("Error: submesh index out of range");
        std::vector<uint32_t> polys(faces.begin(), faces.end());
        SceneOps::SetResult r = SceneOps::splitSubMeshBySelection(set, idx, polys);
        if (!r.ok) return makeErrorResult(QStringLiteral("Error: ") + r.error);
        plan = SceneOps::planSplitBySelection(e, idx, polys);
    } else {
        return makeErrorResult("Error: 'mode' must be one of: connected, material, selection");
    }
    return pushPlan(this, std::move(plan), mkSplit, e->getName());
}

QJsonObject MCPServer::toolRemoveSubmesh(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "remove_submesh");
    QString err;
    Ogre::Entity* e = entityArg(args, "entity_name", &err);
    if (!e) return makeErrorResult(err);
    int idx = 0;
    if (!wholeNumber(args.value("submesh_index"), &idx))
        return makeErrorResult("Error: 'submesh_index' must be a non-negative integer");
    return pushPlan(this, SceneOps::planRemove(e, idx), mkRemove, e->getName());
}

QJsonObject MCPServer::toolMoveEntity(const QJsonObject& args)
{
    SentryReporter::addBreadcrumb("ai.tool_call", "move_entity");
    QString err;
    Ogre::Entity* e = entityArg(args, "entity_name", &err);
    if (!e) return makeErrorResult(err);
    Manager* mgr = Manager::getSingletonPtr();
    const QString nodeName = args.value("target_node").toString();
    Ogre::SceneNode* target = (mgr && !nodeName.isEmpty()) ? mgr->getSceneNode(nodeName) : nullptr;
    if (!target) return makeErrorResult(QStringLiteral("Error: no scene node named '%1'").arg(nodeName));
    const QJsonValue kw = args.value("keep_world");
    if (!kw.isUndefined() && !kw.isBool()) return makeErrorResult("Error: 'keep_world' must be a boolean");
    const bool keepWorld = kw.isUndefined() ? true : kw.toBool();
    if (!e->getParentSceneNode()) return makeErrorResult("Error: entity is not attached to a node");
    SceneOps::Plan bake = SceneOps::planMoveEntity(e, target, keepWorld);
    if (!bake.ok) return makeErrorResult(QStringLiteral("Error: ") + bake.error);
    const std::string name = e->getName();
    UndoManager::getSingleton()->push(new MoveEntityCommand(
        name, e->getParentSceneNode()->getName(), nodeName.toStdString(), std::move(bake)));
    Ogre::Entity* now = SceneOps::findEntity(name);
    return makeSuccessResult(now ? json(describe(now)) : QStringLiteral("done"));
}

QJsonObject MCPServer::toolUndoRedo(const QJsonObject&, bool redo)
{
    SentryReporter::addBreadcrumb("ai.tool_call", redo ? "redo" : "undo");
    auto* undo = UndoManager::getSingleton();
    if (!undo) return makeErrorResult("Error: undo stack not available");
    const bool can = redo ? undo->stack()->canRedo() : undo->stack()->canUndo();
    if (!can) return makeErrorResult(redo ? "Error: nothing to redo" : "Error: nothing to undo");
    const QString text = redo ? undo->stack()->redoText() : undo->stack()->undoText();
    if (redo) undo->redo(); else undo->undo();
    return makeSuccessResult(QStringLiteral("%1: %2").arg(redo ? "Redid" : "Undid", text));
}

void MCPServer::appendSceneOpsToolDefs(QJsonArray& tools)
{
    const auto str = [](const char* d) { return QJsonObject{{"type", "string"}, {"description", d}}; };
    const auto integer = [](const char* d) { return QJsonObject{{"type", "integer"}, {"description", d}}; };
    const auto boolean = [](const char* d) { return QJsonObject{{"type", "boolean"}, {"description", d}}; };
    const auto ints = [](const char* d) {
        return QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "integer"}}}, {"description", d}};
    };
    const auto add = [&](const char* name, const char* desc, QJsonObject props, const QStringList& required) {
        QJsonObject schema{{"type", "object"}, {"properties", props}};
        if (!required.isEmpty()) schema["required"] = QJsonArray::fromStringList(required);
        tools.append(buildToolDefinition(QString::fromLatin1(name), QString::fromLatin1(desc), schema));
    };
    add("undo", "Undo the last editor operation (the same stack as Ctrl+Z).", {}, {});
    add("redo", "Redo the last undone operation (Ctrl+Shift+Z).", {}, {});
    const QJsonObject ent = str("Entity (mesh) name, as listed by list_submeshes / get_scene_info.");

    add("list_submeshes", "List every mesh's submeshes with index, name, material and visibility. Read-only.",
        {{"entity_name", str("Limit to one entity; omit for all")}}, {});
    add("set_submesh_visible", "Show or hide ONE submesh of a mesh (per-instance viewport state, never exported). Undoable.",
        {{"entity_name", ent}, {"submesh_index", integer("Submesh index")}, {"visible", boolean("true to show")}},
        {"entity_name", "submesh_index", "visible"});
    add("move_submesh", "Move a submesh from one mesh into another (material, UVs, normals and bone weights kept). "
        "A skinned submesh needs a target with the same skeleton. The source keeps at least one submesh. Undoable.",
        {{"entity_name", ent}, {"submesh_index", integer("Submesh to move")},
         {"target_entity_name", str("Mesh that receives it")}},
        {"entity_name", "submesh_index", "target_entity_name"});
    add("join_submeshes", "Merge two or more submeshes of one mesh into one (lowest index keeps the slot). 'material' picks the winning material (default: the first). Undoable.",
        {{"entity_name", ent}, {"submesh_indices", ints("Submeshes to merge (>= 2)")},
         {"material", str("Winning material name")}},
        {"entity_name", "submesh_indices"});
    add("split_submesh", "Split a submesh: mode 'connected' = one submesh per island, 'selection' = extract the given 'faces', "
        "'material' = always refused (an Ogre submesh has one material). Undoable.",
        {{"entity_name", ent}, {"submesh_index", integer("Submesh to split")},
         {"mode", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"connected", "selection", "material"}},
                              {"description", "Split mode"}}},
         {"faces", ints("Face indices (selection mode)")}},
        {"entity_name", "submesh_index", "mode"});
    add("remove_submesh", "Delete one submesh (the mesh is rebuilt without it). Refused for the only submesh. Undoable.",
        {{"entity_name", ent}, {"submesh_index", integer("Submesh to remove")}},
        {"entity_name", "submesh_index"});
    add("move_entity", "Move a mesh onto a different scene node. keep_world (default true) bakes the relative node transform into the mesh "
        "so it stays where it is (not possible for skinned meshes); false just re-attaches so it follows the new node. Undoable.",
        {{"entity_name", ent}, {"target_node", str("Scene node to attach to")},
         {"keep_world", boolean("Keep the world placement (default true)")}},
        {"entity_name", "target_node"});
}
