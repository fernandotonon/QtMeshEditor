/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

// MCP rig-editing tools (#564, epic #554 Slice J). Thin wrappers: every
// operation is RigOps (shared with `qtmesh rig`) pushed as the same undo
// command the Inspector uses, or the same controller the Inspector drives.

#include "MCPServer.h"

#include "AnimationControlController.h"
#include "BoneDisplay.h"
#include "BoneDisplayController.h"
#include "Manager.h"
#include "RigOps.h"
#include "SelectionSet.h"
#include "SentryReporter.h"
#include "SkinWeightController.h"

#include <OgreEntity.h>
#include <OgreSceneNode.h>

#include <QJsonArray>
#include <QJsonDocument>

#include <cmath>

namespace {

Ogre::Entity* entityByName(const QString& name)
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr) return nullptr;
    for (Ogre::SceneNode* node : mgr->getSceneNodes()) {
        if (!node) continue;
        for (int i = 0; i < static_cast<int>(node->numAttachedObjects()); ++i) {
            Ogre::MovableObject* obj = node->getAttachedObject(i);
            if (obj && obj->getMovableType() == "Entity"
                && QString::fromStdString(obj->getName()) == name)
                return static_cast<Ogre::Entity*>(obj);
        }
    }
    return nullptr;
}

// `entity_name` → that entity; omitted → the first selected entity.
Ogre::Entity* resolveEntity(const QJsonObject& args, QString* error)
{
    const QJsonValue nameVal = args.value("entity_name");
    if (!nameVal.isUndefined() && !nameVal.isNull() && !nameVal.isString()) {
        if (error) *error = QStringLiteral("Error: 'entity_name' must be a string");
        return nullptr;
    }
    const QString name = nameVal.toString();
    Ogre::Entity* e = nullptr;
    if (!name.isEmpty()) {
        e = entityByName(name);
        if (!e && error) *error = QStringLiteral("Error: no entity named '%1'").arg(name);
    } else if (SelectionSet* sel = SelectionSet::getSingleton()) {
        const QList<Ogre::Entity*> resolved = sel->getResolvedEntities();
        if (!resolved.isEmpty()) e = resolved.first();
        else if (error) *error = QStringLiteral("Error: no entity_name given and nothing is selected");
    }
    return e;
}

// Make `e` THE selected entity (the controllers act on the selection).
// Returns false when the entity could not be made the selection (the
// controllers would otherwise silently act on a different mesh).
bool selectEntity(Ogre::Entity* e)
{
    SelectionSet* sel = SelectionSet::getSingleton();
    if (!sel || !e || !e->getParentSceneNode()) return false;
    sel->selectOne(e->getParentSceneNode());
    const QList<Ogre::Entity*> now = sel->getResolvedEntities();
    return !now.isEmpty() && now.first() == e;
}

// A non-negative whole number (rejects 1.5 and strings).
bool intArg(const QJsonObject& a, const char* key, int* out, int lo, int hi, QString* error)
{
    const QJsonValue v = a.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull()) return true;
    const double d = v.toDouble(-1e18);
    if (!v.isDouble() || d != std::floor(d) || d < lo || d > hi) {
        if (error) *error = QStringLiteral("Error: '%1' must be an integer %2..%3")
                                .arg(QLatin1String(key)).arg(lo).arg(hi);
        return false;
    }
    *out = static_cast<int>(d);
    return true;
}

bool stringArg(const QJsonObject& a, const char* key, QString* out, QString* error, bool required)
{
    const QJsonValue v = a.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull()) {
        if (required && error) *error = QStringLiteral("Error: missing required '%1'").arg(QLatin1String(key));
        return !required;
    }
    if (!v.isString()) {
        if (error) *error = QStringLiteral("Error: '%1' must be a string").arg(QLatin1String(key));
        return false;
    }
    *out = v.toString();
    return true;
}

// A boolean argument that REJECTS a string ("false" would read as false for
// toBool(true) fallbacks otherwise run the opposite of what was asked).
bool boolArg(const QJsonObject& a, const char* key, bool* out, QString* error)
{
    const QJsonValue v = a.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull()) return true;
    if (!v.isBool()) {
        if (error) *error = QStringLiteral("Error: '%1' must be a boolean").arg(QLatin1String(key));
        return false;
    }
    *out = v.toBool();
    return true;
}

QJsonObject toResult(const RigOps::Result& r)
{
    if (!r.ok) return MCPServer::makeErrorResultPublic(QStringLiteral("Error: ") + r.error);
    QJsonObject c = r.data;
    c["ok"] = true;
    return MCPServer::makeSuccessResultPublic(
        QString::fromUtf8(QJsonDocument(c).toJson(QJsonDocument::Indented)));
}

} // namespace

QJsonObject MCPServer::makeErrorResultPublic(const QString& m) { return makeErrorResult(m); }
QJsonObject MCPServer::makeSuccessResultPublic(const QString& m) { return makeSuccessResult(m); }

QJsonObject MCPServer::toolRigOp(const QString& op, const QJsonObject& args)
{
    SentryReporter::addBreadcrumb(QStringLiteral("ai.tool_call"), op);
    QString err;
    Ogre::Entity* e = resolveEntity(args, &err);
    if (!e) return makeErrorResult(err);

    QString bone, other;
    if (op == "list_bones") return toResult(RigOps::listBones(e));

    if (op == "add_bone") {
        QString parent;
        if (!stringArg(args, "name", &bone, &err, true) || !stringArg(args, "parent", &parent, &err, false))
            return makeErrorResult(err);
        std::optional<Ogre::Vector3> pos;
        if (args.contains("position")) {
            const QJsonArray p = args.value("position").toArray();
            if (p.size() != 3 || !p[0].isDouble() || !p[1].isDouble() || !p[2].isDouble())
                return makeErrorResult("Error: 'position' must be [x,y,z] numbers (parent-local)");
            pos = Ogre::Vector3(p[0].toDouble(), p[1].toDouble(), p[2].toDouble());
        }
        return toResult(RigOps::addBone(e, bone, parent, pos, true));
    }
    if (op == "remove_bone") {
        bool children = false, transfer = true;
        if (!stringArg(args, "bone", &bone, &err, true) || !boolArg(args, "remove_children", &children, &err)
            || !boolArg(args, "transfer_weights", &transfer, &err))
            return makeErrorResult(err);
        return toResult(RigOps::removeBone(e, bone, children, transfer, true));
    }
    if (op == "rename_bone") {
        if (!stringArg(args, "bone", &bone, &err, true) || !stringArg(args, "new_name", &other, &err, true))
            return makeErrorResult(err);
        return toResult(RigOps::renameBone(e, bone, other, true));
    }
    if (op == "duplicate_bone") {
        if (!stringArg(args, "bone", &bone, &err, true)) return makeErrorResult(err);
        return toResult(RigOps::duplicateBone(e, bone, true));
    }
    if (op == "reparent_bone") {
        bool keepWorld = true;
        if (!stringArg(args, "bone", &bone, &err, true) || !stringArg(args, "new_parent", &other, &err, false)
            || !boolArg(args, "keep_world", &keepWorld, &err))
            return makeErrorResult(err);
        return toResult(RigOps::reparentBone(e, bone, other, keepWorld, true));
    }
    if (op == "attach_bone_to_entity") {
        QString target;
        if (!stringArg(args, "bone", &bone, &err, true) || !stringArg(args, "target_entity", &target, &err, true))
            return makeErrorResult(err);
        Ogre::Entity* dst = entityByName(target);
        if (!dst) return makeErrorResult(QStringLiteral("Error: no entity named '%1'").arg(target));
        return toResult(RigOps::attachBones(e, {bone}, dst, true));
    }
    if (op == "capture_rest_pose" || op == "snap_bones_to_pose") {
        QStringList bones;
        const QJsonValue bv = args.value("bones");
        if (!bv.isUndefined() && !bv.isNull()) {
            if (!bv.isArray()) return makeErrorResult("Error: 'bones' must be an array of strings");
            for (const QJsonValue& v : bv.toArray()) {
                if (!v.isString()) return makeErrorResult("Error: 'bones' must be an array of strings");
                bones << v.toString();
            }
        }
        if (op == "snap_bones_to_pose" && bones.isEmpty())
            return makeErrorResult("Error: 'bones' (array of names) is required");
        return toResult(RigOps::captureRestPose(e, bones, true));
    }
    if (op == "reset_rest_pose") return toResult(RigOps::resetRestPose(e, true));

    if (op == "normalize_weights" || op == "smooth_weights" || op == "limit_weights") {
        // Through the controller so the edit is ONE undo step, exactly as in the Inspector.
        auto* ctl = SkinWeightController::instance();
        if (!ctl) return makeErrorResult("Error: skin weight controller unavailable");
        int iterations = 2, maxInf = 4;
        if (!intArg(args, "iterations", &iterations, 1, 50, &err)
            || !intArg(args, "max_influences", &maxInf, 1, 8, &err))
            return makeErrorResult(err);
        if (!selectEntity(e)) return makeErrorResult("Error: could not select the requested entity");
        bool ok = false;
        if (op == "normalize_weights") ok = ctl->normalizeAll();
        else if (op == "smooth_weights") ok = ctl->smoothAll(iterations);
        else ok = ctl->limitInfluencesAll(maxInf);
        if (!ok) return makeErrorResult(QStringLiteral("Error: %1 failed (no skinned weights?): %2")
                                            .arg(op, ctl->status()));
        return makeSuccessResult(QString::fromUtf8(QJsonDocument(
            QJsonObject{{"ok", true}, {"status", ctl->status()}}).toJson(QJsonDocument::Indented)));
    }

    if (op == "paint_skin_weight") {
        // Numeric single-vertex edit (undoable) or a list of brush strokes.
        if (args.contains("strokes")) {
            if (!args.value("strokes").isArray()) return makeErrorResult("Error: 'strokes' must be an array");
            const RigOps::Result pr = RigOps::paintStrokes(e, args.value("strokes").toArray());
            // The brush wrote the mesh behind the controller's cached weights.
            if (pr.ok)
                if (auto* wc = SkinWeightController::instance()) wc->invalidateSession();
            return toResult(pr);
        }
        if (!stringArg(args, "bone", &bone, &err, true)) return makeErrorResult(err);
        int vertex = -1;
        if (!args.value("vertex").isDouble() || !args.value("weight").isDouble())
            return makeErrorResult("Error: give 'strokes', or 'vertex' (index) + 'bone' + 'weight' (0..1)");
        if (!intArg(args, "vertex", &vertex, 0, 100000000, &err)) return makeErrorResult(err);
        auto* ctl = SkinWeightController::instance();
        if (!ctl) return makeErrorResult("Error: skin weight controller unavailable");
        if (!selectEntity(e)) return makeErrorResult("Error: could not select the requested entity");
        if (!ctl->setVertexWeight(vertex, bone, args.value("weight").toDouble()))
            return makeErrorResult("Error: setting the weight failed (bad vertex, unknown or locked bone?)");
        return makeSuccessResult(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"ok", true}, {"vertexWeights", QJsonArray::fromStringList(
                ctl->vertexWeights(vertex))}}).toJson(QJsonDocument::Indented)));
    }

    // ── display (#561): the controller acts on the selected bone ─────────────
    auto* disp = BoneDisplayController::instance();
    if (!disp) return makeErrorResult("Error: bone display controller unavailable");
    if (op == "set_bone_display" || op == "set_bone_layer" || op == "add_bone_group") {
        if (!selectEntity(e)) return makeErrorResult("Error: could not select the requested entity");
        // An imported rig with no clips is not bound by the selection alone.
        if (auto* ac = AnimationControlController::instance())
            ac->bindSkeletonForEntity(QString::fromStdString(e->getName()));
        const bool boneRequired = op == "set_bone_display"
            || (op == "set_bone_layer" && !args.contains("visible"));
        if (boneRequired || args.contains("bone")) {
            QString b;
            if (!stringArg(args, "bone", &b, &err, boneRequired)) return makeErrorResult(err);
            if (!b.isEmpty()) {
                if (!e->hasSkeleton() || !e->getSkeleton()->hasBone(b.toStdString()))
                    return makeErrorResult(QStringLiteral("Error: bone not found: %1").arg(b));
                AnimationControlController::instance()->selectBone(b);
            }
        }
    }
    if (op == "set_bone_display") {
        QString str;
        int shapeIdx = -1;
        // Validate EVERYTHING before applying any setter (no half-applied update).
        if (args.contains("shape")) {
            if (!stringArg(args, "shape", &str, &err, true)) return makeErrorResult(err);
            shapeIdx = BoneDisplay::shapeIds().indexOf(str);
            if (shapeIdx < 0) return makeErrorResult(QStringLiteral("Error: 'shape' must be one of %1")
                                                         .arg(BoneDisplay::shapeIds().join(", ")));
        }
        QString colorHex;
        if (args.contains("color")) {
            if (!stringArg(args, "color", &colorHex, &err, true)) return makeErrorResult(err);
            BoneDisplay::Color c;
            if (!BoneDisplay::colorFromHex(colorHex, &c)) return makeErrorResult("Error: 'color' must be #rrggbb");
        }
        static const char* const boolKeys[] = {"visible", "selection_locked", "lock_translation",
                                               "lock_rotation", "lock_scale", "use_group_color"};
        for (const char* k : boolKeys) {
            bool tmp = false;
            if (args.contains(QLatin1String(k)) && !boolArg(args, k, &tmp, &err)) return makeErrorResult(err);
        }
        for (const char* k : {"scale", "offset", "rotation"}) {
            if (!args.contains(QLatin1String(k))) continue;
            const QJsonArray a = args.value(QLatin1String(k)).toArray();
            if (a.size() != 3 || !a[0].isDouble() || !a[1].isDouble() || !a[2].isDouble())
                return makeErrorResult(QStringLiteral("Error: '%1' must be [x,y,z] numbers").arg(QLatin1String(k)));
        }
        if (shapeIdx >= 0) disp->setShapeIndex(shapeIdx);
        if (!colorHex.isEmpty()) disp->setColorHex(colorHex);
        struct B { const char* key; void (BoneDisplayController::*fn)(bool); };
        const B bools[] = { {"visible", &BoneDisplayController::setBoneVisible},
                            {"selection_locked", &BoneDisplayController::setSelectionLocked},
                            {"lock_translation", &BoneDisplayController::setLockTranslation},
                            {"lock_rotation", &BoneDisplayController::setLockRotation},
                            {"lock_scale", &BoneDisplayController::setLockScale},
                            {"use_group_color", &BoneDisplayController::setUseGroupColor} };
        for (const B& b : bools) {
            const QJsonValue bvv = args.value(QLatin1String(b.key));
            if (bvv.isUndefined() || bvv.isNull()) continue;
            (disp->*b.fn)(bvv.toBool());
        }
        struct V { const char* key; void (BoneDisplayController::*fn)(int, double); };
        const V vecs[] = { {"scale", &BoneDisplayController::setScaleAxis},
                           {"offset", &BoneDisplayController::setOffsetAxis},
                           {"rotation", &BoneDisplayController::setRotationAxis} };
        for (const V& v : vecs) {
            if (!args.contains(QLatin1String(v.key))) continue;
            const QJsonArray a = args.value(QLatin1String(v.key)).toArray();
            for (int i = 0; i < 3; ++i) (disp->*v.fn)(i, a[i].toDouble());
        }
        return makeSuccessResult(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"ok", true}, {"shape", BoneDisplay::shapeIds().value(disp->shapeIndex())},
            {"color", disp->colorHex()}, {"visible", disp->boneVisible()}}).toJson(QJsonDocument::Indented)));
    }
    if (op == "add_bone_group") {
        if (!stringArg(args, "name", &other, &err, true)) return makeErrorResult(err);
        QString hex;
        if (args.contains("color")) {
            if (!stringArg(args, "color", &hex, &err, true)) return makeErrorResult(err);
            BoneDisplay::Color gc;
            if (!BoneDisplay::colorFromHex(hex, &gc)) return makeErrorResult("Error: 'color' must be #rrggbb");
        }
        // addGroup returns "" on success and the error text otherwise.
        const QString groupErr = disp->addGroup(other);
        if (!groupErr.isEmpty()) return makeErrorResult(QStringLiteral("Error: %1").arg(groupErr));
        const QString created = other.trimmed();
        if (!hex.isEmpty()) disp->setGroupColorHex(created, hex);
        if (args.contains("bone")) disp->setGroupMember(created, true);
        return makeSuccessResult(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"ok", true}, {"group", created}}).toJson(QJsonDocument::Indented)));
    }
    if (op == "set_bone_layer") {
        const int layer = args.value("layer").toInt(-1);
        if (layer < 0 || layer > 31) return makeErrorResult("Error: 'layer' must be 0..31");
        bool on = true, visible = false;
        if (!boolArg(args, "on", &on, &err)) return makeErrorResult(err);
        if (args.contains("visible")) {
            if (!boolArg(args, "visible", &visible, &err)) return makeErrorResult(err);
            disp->setLayerVisible(layer, visible);
        } else {
            disp->setBoneOnLayer(layer, on);
        }
        return makeSuccessResult(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"ok", true}, {"boneLayers", disp->boneLayerBits()},
            {"visibleLayers", disp->visibleLayerBits()}}).toJson(QJsonDocument::Indented)));
    }
    return makeErrorResult("Error: unknown rig operation " + op);
}

#define QTM_RIG_TOOL(Member, op) \
    QJsonObject MCPServer::Member(const QJsonObject& a) { return toolRigOp(QStringLiteral(op), a); }
QTM_RIG_TOOL(toolListBones, "list_bones")
QTM_RIG_TOOL(toolAddBone, "add_bone")
QTM_RIG_TOOL(toolRemoveBone, "remove_bone")
QTM_RIG_TOOL(toolRenameBone, "rename_bone")
QTM_RIG_TOOL(toolDuplicateBone, "duplicate_bone")
QTM_RIG_TOOL(toolReparentBone, "reparent_bone")
QTM_RIG_TOOL(toolAttachBoneToEntity, "attach_bone_to_entity")
QTM_RIG_TOOL(toolCaptureRestPose, "capture_rest_pose")
QTM_RIG_TOOL(toolResetRestPose, "reset_rest_pose")
QTM_RIG_TOOL(toolSnapBonesToPose, "snap_bones_to_pose")
QTM_RIG_TOOL(toolNormalizeWeights, "normalize_weights")
QTM_RIG_TOOL(toolSmoothWeights, "smooth_weights")
QTM_RIG_TOOL(toolLimitWeights, "limit_weights")
QTM_RIG_TOOL(toolPaintSkinWeight, "paint_skin_weight")
QTM_RIG_TOOL(toolSetBoneDisplay, "set_bone_display")
QTM_RIG_TOOL(toolAddBoneGroup, "add_bone_group")
QTM_RIG_TOOL(toolSetBoneLayer, "set_bone_layer")
#undef QTM_RIG_TOOL

void MCPServer::appendRigToolDefs(QJsonArray& tools)
{
    const auto str = [](const char* d) { return QJsonObject{{"type", "string"}, {"description", d}}; };
    const auto boolean = [](const char* d) { return QJsonObject{{"type", "boolean"}, {"description", d}}; };
    const auto num = [](const char* d) { return QJsonObject{{"type", "number"}, {"description", d}}; };
    const auto vec3 = [](const char* d) {
        return QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}, {"description", d}};
    };
    const QJsonObject entityProp = str("Entity to edit. Omit to use the first selected entity.");
    const auto add = [&](const char* name, const char* desc, QJsonObject props,
                         const QStringList& required = {}) {
        props["entity_name"] = entityProp;
        QJsonObject schema{{"type", "object"}, {"properties", props}};
        if (!required.isEmpty()) schema["required"] = QJsonArray::fromStringList(required);
        tools.append(buildToolDefinition(QString::fromLatin1(name), QString::fromLatin1(desc), schema));
    };

    add("list_bones", "List the skeleton's bones: parent, child count, local position/rotation/scale and how many vertices each bone weights. Read-only.", {});
    add("add_bone", "Create a bone under a parent (default: the first root). 'position' is parent-local. Undoable (one step).",
        {{"name", str("New bone name (must not exist)")}, {"parent", str("Parent bone; empty = first root")},
         {"position", vec3("[x,y,z] parent-local")}}, {"name"});
    add("remove_bone", "Remove a bone. Its vertex weights move to the parent unless transfer_weights is false; children are re-parented unless remove_children. Undoable.",
        {{"bone", str("Bone to remove")}, {"transfer_weights", boolean("Move the bone's weights to its parent (default true)")},
         {"remove_children", boolean("Also remove the whole subtree (default false)")}}, {"bone"});
    add("rename_bone", "Rename a bone, rekeying animation tracks and weights. Undoable.",
        {{"bone", str("Current name")}, {"new_name", str("New name (must not exist)")}}, {"bone", "new_name"});
    add("duplicate_bone", "Duplicate a bone (same parent, same local TRS). Undoable.", {{"bone", str("Bone to duplicate")}}, {"bone"});
    add("reparent_bone", "Move a bone under another parent (empty new_parent detaches it to a root). Rejects cycles. Undoable.",
        {{"bone", str("Bone to move")}, {"new_parent", str("New parent, or empty to detach")},
         {"keep_world", boolean("Keep the world transform (default true); false keeps the local TRS")}}, {"bone"});
    add("attach_bone_to_entity", "Move a bone from this entity's skeleton onto another entity's skeleton (cross-entity rig sharing). Undoable.",
        {{"bone", str("Bone on this entity")}, {"target_entity", str("Entity whose skeleton receives it")}}, {"bone", "target_entity"});
    add("capture_rest_pose", "Make the CURRENT pose the new rest/bind pose (all bones, or the listed ones). Pose the entity first (e.g. via select_animation + a time). Undoable.",
        {{"bones", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"description", "Bones to capture; omit for all"}}}});
    add("reset_rest_pose", "Restore the rest pose the file was imported with. Undoable.", {});
    add("snap_bones_to_pose", "Snap the listed bones' rest pose to the current pose. Undoable.",
        {{"bones", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"description", "Bones to snap"}}}}, {"bones"});
    add("normalize_weights", "Make every vertex's weights sum to 1. Undoable (one step).", {});
    add("smooth_weights", "Laplacian-smooth the skin weights. Undoable (one step).", {{"iterations", num("1..50, default 2")}});
    add("limit_weights", "Clamp every vertex to at most N influences (largest kept, renormalised). Undoable (one step).",
        {{"max_influences", num("1..8, default 4")}});
    add("paint_skin_weight", "Paint skin weights. Either {vertex, bone, weight} to set one vertex numerically (undoable), or {strokes:[{bone, center:[x,y,z] mesh-local, radius, strength?, falloff?, mode?:add|subtract|blur, shape?:round|square}]} to apply the viewport brush headlessly (NOT undoable; save/reload to revert).",
        {{"vertex", num("Vertex index (single-vertex mode)")}, {"bone", str("Bone name (single-vertex mode)")},
         {"weight", num("0..1 (single-vertex mode)")},
         {"strokes", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "object"}}}, {"description", "Brush strokes"}}}});
    add("set_bone_display", "Set how a bone is drawn/locked: shape, #rrggbb colour, visibility, selection/transform locks, shape scale/offset/rotation.",
        {{"bone", str("Bone")}, {"shape", str("Shape id (octahedral, sphere, box, ...)")}, {"color", str("#rrggbb")},
         {"visible", boolean("Show the bone")}, {"selection_locked", boolean("Cannot be picked")},
         {"lock_translation", boolean("")}, {"lock_rotation", boolean("")}, {"lock_scale", boolean("")},
         {"use_group_color", boolean("")}, {"scale", vec3("shape scale")}, {"offset", vec3("shape offset")},
         {"rotation", vec3("shape rotation, degrees")}}, {"bone"});
    add("add_bone_group", "Create a bone group (optionally coloured) and, when 'bone' is given, add that bone to it.",
        {{"name", str("Group name")}, {"color", str("#rrggbb")}, {"bone", str("Bone to add as a member")}}, {"name"});
    add("set_bone_layer", "Put a bone on/off a display layer (0..31), or with 'visible' show/hide the layer itself.",
        {{"bone", str("Bone (for membership)")}, {"layer", num("Layer index 0..31")},
         {"on", boolean("Membership on/off (default true)")}, {"visible", boolean("Show/hide the whole layer instead")}}, {"layer"});
}
