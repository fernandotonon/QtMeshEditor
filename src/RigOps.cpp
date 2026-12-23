/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

#include "RigOps.h"

#include "SkeletonEditor.h"
#include "SkinEvaluate.h"
#include "SkinWeightsPost.h"
#include "SentryReporter.h"
#include "UndoManager.h"
#include "WeightPaintOps.h"
#include "commands/SkeletonBoneCommands.h"

#include <OgreAnimationState.h>
#include <OgreBone.h>
#include <OgreEntity.h>
#include <OgreSkeletonInstance.h>

#include <QJsonArray>

namespace RigOps {

namespace {

Result fail(const QString& msg)
{
    Result r;
    r.error = msg;
    return r;
}

Result needSkeleton(Ogre::Entity* e)
{
    if (!e) return fail(QStringLiteral("No entity"));
    if (!e->hasSkeleton()) return fail(QStringLiteral("Entity has no skeleton"));
    return Result{true, {}, {}};
}

bool hasBone(Ogre::Entity* e, const QString& name)
{
    return e->getSkeleton()->hasBone(name.toStdString());
}

void crumb(const QString& what, const QString& detail)
{
    SentryReporter::addBreadcrumb(QStringLiteral("scene.skel.") + what, detail);
}

QJsonArray vec(const Ogre::Vector3& v)
{
    return QJsonArray{v.x, v.y, v.z};
}

Result done(const QString& boneName = {})
{
    Result r;
    r.ok = true;
    if (!boneName.isEmpty()) r.data["bone"] = boneName;
    return r;
}

Result fromEditor(const SkeletonEditor::Result& er)
{
    if (!er.ok) return fail(er.error.isEmpty() ? QStringLiteral("operation failed") : er.error);
    return done(er.boneName);
}

} // namespace

Result listBones(Ogre::Entity* entity)
{
    Result chk = needSkeleton(entity);
    if (!chk.ok) return chk;

    SkinEvaluate::EvalData data;
    QHash<int, int> weighted; // handle → vertices
    if (SkinEvaluate::extract(entity, data)) {
        for (const auto& vw : data.weights)
            for (int i = 0; i < vw.count; ++i)
                if (vw.weights[i] > 0.0) ++weighted[vw.boneIndices[i]];
    }

    Ogre::SkeletonInstance* skel = entity->getSkeleton();
    QJsonArray bones;
    for (unsigned short i = 0; i < skel->getNumBones(); ++i) {
        Ogre::Bone* b = skel->getBone(i);
        QJsonObject o;
        o["name"] = QString::fromStdString(b->getName());
        o["handle"] = b->getHandle();
        o["parent"] = b->getParent()
            ? QString::fromStdString(b->getParent()->getName()) : QString();
        o["children"] = static_cast<int>(b->numChildren());
        o["position"] = vec(b->getPosition());
        const Ogre::Quaternion q = b->getOrientation();
        o["rotation"] = QJsonArray{q.w, q.x, q.y, q.z};
        o["scale"] = vec(b->getScale());
        o["weightedVertices"] = weighted.value(b->getHandle(), 0);
        bones.append(o);
    }
    Result r = done();
    r.data["boneCount"] = bones.size();
    r.data["bones"] = bones;
    return r;
}

Result addBone(Ogre::Entity* entity, const QString& name, const QString& parent,
               const std::optional<Ogre::Vector3>& localPos, bool undoable)
{
    Result chk = needSkeleton(entity);
    if (!chk.ok) return chk;
    if (name.isEmpty()) return fail(QStringLiteral("Bone name is required"));
    if (hasBone(entity, name))
        return fail(QStringLiteral("A bone named '%1' already exists").arg(name));
    if (!parent.isEmpty() && !hasBone(entity, parent))
        return fail(QStringLiteral("Parent bone not found: %1").arg(parent));

    SkeletonEditor::CreateOptions opts;
    opts.parentBoneName = parent;
    opts.baseName = name;
    opts.forcedName = name;
    if (localPos) { opts.hasLocalPosition = true; opts.localPosition = *localPos; }

    crumb(QStringLiteral("bone.create"), QStringLiteral("rig add-bone"));
    if (undoable) {
        auto* cmd = new CreateBoneCommand(entity->getName(), opts);
        UndoManager::getSingleton()->push(cmd);
        return cmd->applied() ? done(cmd->createdBoneName())
                              : fail(QStringLiteral("create bone failed"));
    }
    return fromEditor(SkeletonEditor::createBone(entity, opts));
}

Result removeBone(Ogre::Entity* entity, const QString& name, bool removeChildren,
                  bool transferWeights, bool undoable)
{
    Result chk = needSkeleton(entity);
    if (!chk.ok) return chk;
    if (!hasBone(entity, name)) return fail(QStringLiteral("Bone not found: %1").arg(name));

    SkeletonEditor::RemoveOptions opts;
    opts.removeChildren = removeChildren;
    opts.transferWeightsToParent = transferWeights;
    crumb(QStringLiteral("bone.remove"), QStringLiteral("rig remove-bone"));
    if (undoable) {
        auto* cmd = new RemoveBoneCommand(entity->getName(), name, opts);
        UndoManager::getSingleton()->push(cmd);
        return cmd->applied() ? done() : fail(QStringLiteral("remove bone failed"));
    }
    return fromEditor(SkeletonEditor::removeBone(entity, name, opts));
}

Result renameBone(Ogre::Entity* entity, const QString& oldName,
                  const QString& newName, bool undoable)
{
    Result chk = needSkeleton(entity);
    if (!chk.ok) return chk;
    if (newName.isEmpty()) return fail(QStringLiteral("New name is required"));
    if (!hasBone(entity, oldName)) return fail(QStringLiteral("Bone not found: %1").arg(oldName));
    if (oldName != newName && hasBone(entity, newName))
        return fail(QStringLiteral("A bone named '%1' already exists").arg(newName));
    crumb(QStringLiteral("bone.rename"), QStringLiteral("rig rename-bone"));
    if (undoable) {
        auto* cmd = new RenameBoneCommand(entity->getName(), oldName, newName);
        UndoManager::getSingleton()->push(cmd);
        return cmd->applied() ? done(newName) : fail(QStringLiteral("rename failed"));
    }
    return fromEditor(SkeletonEditor::renameBone(entity, oldName, newName));
}

Result duplicateBone(Ogre::Entity* entity, const QString& name, bool undoable)
{
    Result chk = needSkeleton(entity);
    if (!chk.ok) return chk;
    if (!hasBone(entity, name)) return fail(QStringLiteral("Bone not found: %1").arg(name));
    crumb(QStringLiteral("bone.duplicate"), QStringLiteral("rig duplicate-bone"));
    if (undoable) {
        auto* cmd = new DuplicateBoneCommand(entity->getName(), name);
        UndoManager::getSingleton()->push(cmd);
        return cmd->applied() ? done(cmd->duplicatedBoneName())
                              : fail(QStringLiteral("duplicate failed"));
    }
    return fromEditor(SkeletonEditor::duplicateBone(entity, name));
}

Result reparentBone(Ogre::Entity* entity, const QString& name,
                    const QString& newParent, bool keepWorld, bool undoable)
{
    Result chk = needSkeleton(entity);
    if (!chk.ok) return chk;
    if (!hasBone(entity, name)) return fail(QStringLiteral("Bone not found: %1").arg(name));
    // Empty parent = detach to a root, matching the GUI's "Detach".
    if (!newParent.isEmpty() && !hasBone(entity, newParent))
        return fail(QStringLiteral("Parent bone not found: %1").arg(newParent));
    SkeletonEditor::ReparentOptions opts;
    opts.keepWorld = keepWorld;
    // Pre-check the cycle so a doomed request never pushes (and so never
    // discards the redo history of) an undo command.
    if (!newParent.isEmpty()) {
        Ogre::Node* walk = entity->getSkeleton()->getBone(newParent.toStdString());
        for (; walk; walk = walk->getParent())
            if (walk->getName() == name.toStdString())
                return fail(QStringLiteral("reparent would create a cycle"));
    }
    crumb(QStringLiteral("hier.reparent"), QStringLiteral("rig reparent"));
    if (undoable) {
        auto* cmd = new ReparentBoneCommand(entity->getName(), name, newParent, opts);
        UndoManager::getSingleton()->push(cmd);
        return cmd->applied() ? done(name) : fail(QStringLiteral("reparent failed (cycle?)"));
    }
    return fromEditor(SkeletonEditor::reparentBone(entity, name, newParent, opts));
}

Result attachBones(Ogre::Entity* src, const QStringList& srcBones,
                   Ogre::Entity* dst, bool undoable)
{
    Result a = needSkeleton(src);
    if (!a.ok) return a;
    // The destination may be unrigged: attachBonesToEntity creates its skeleton.
    if (!dst) return fail(QStringLiteral("No target entity"));
    if (src == dst) return fail(QStringLiteral("Source and target are the same entity"));
    if (srcBones.isEmpty()) return fail(QStringLiteral("No bones given"));
    for (const QString& n : srcBones)
        if (!hasBone(src, n)) return fail(QStringLiteral("Bone not found: %1").arg(n));
    SkeletonEditor::AttachOptions opts;
    crumb(QStringLiteral("hier.attach"), QStringLiteral("rig attach-bone"));
    if (undoable) {
        auto* cmd = new AttachBoneToEntityCommand(src->getName(), srcBones, dst->getName(), opts);
        UndoManager::getSingleton()->push(cmd);
        return cmd->applied() ? done(cmd->attachedBoneName())
                              : fail(QStringLiteral("attach failed"));
    }
    return fromEditor(SkeletonEditor::attachBonesToEntity(src, srcBones, dst, opts));
}

bool poseAt(Ogre::Entity* entity, const QString& animation, float time, QString* error)
{
    if (!entity || !entity->hasSkeleton()) {
        if (error) *error = QStringLiteral("Entity has no skeleton");
        return false;
    }
    Ogre::AnimationStateSet* set = entity->getAllAnimationStates();
    const std::string name = animation.toStdString();
    if (!set || !set->hasAnimationState(name)) {
        if (error) *error = QStringLiteral("Animation not found: %1").arg(animation);
        return false;
    }
    Ogre::AnimationState* st = set->getAnimationState(name);
    // Evaluate ONLY the requested clip.
    for (auto it = set->getAnimationStateIterator(); it.hasMoreElements(); it.moveNext())
        it.current()->second->setEnabled(false);
    st->setEnabled(true);
    st->setLoop(false);
    st->setTimePosition(time);
    entity->getSkeleton()->setAnimationState(*set);
    return true;
}

Result captureRestPose(Ogre::Entity* entity, const QStringList& bones, bool undoable)
{
    Result chk = needSkeleton(entity);
    if (!chk.ok) return chk;
    for (const QString& n : bones)
        if (!hasBone(entity, n)) return fail(QStringLiteral("Bone not found: %1").arg(n));
    crumb(QStringLiteral("rest_pose.capture"), QStringLiteral("rig capture-rest-pose"));
    if (undoable) {
        auto* cmd = new SetRestPoseCommand(entity->getName(),
            bones.isEmpty() ? SetRestPoseCommand::Op::CaptureAll
                            : SetRestPoseCommand::Op::SnapSelected, bones);
        UndoManager::getSingleton()->push(cmd);
        return cmd->applied() ? done() : fail(QStringLiteral("capture rest pose failed"));
    }
    return fromEditor(SkeletonEditor::captureRestPose(entity, bones));
}

Result resetRestPose(Ogre::Entity* entity, bool undoable)
{
    Result chk = needSkeleton(entity);
    if (!chk.ok) return chk;
    crumb(QStringLiteral("rest_pose.reset"), QStringLiteral("rig reset-rest-pose"));
    if (undoable) {
        auto* cmd = new SetRestPoseCommand(entity->getName(), SetRestPoseCommand::Op::Reset);
        UndoManager::getSingleton()->push(cmd);
        return cmd->applied() ? done() : fail(QStringLiteral("no imported rest pose cached"));
    }
    return fromEditor(SkeletonEditor::resetRestPose(entity));
}

Result weightOp(Ogre::Entity* entity, WeightOp op, int param)
{
    Result chk = needSkeleton(entity);
    if (!chk.ok) return chk;
    // Validate the parameter BEFORE extracting / building adjacency.
    if (op == WeightOp::Smooth && (param < 1 || param > 50))
        return fail(QStringLiteral("smooth iterations must be 1..50"));
    if (op == WeightOp::Limit && (param < 1 || param > 8))
        return fail(QStringLiteral("limit must be 1..8"));
    SkinEvaluate::EvalData data;
    QString err;
    if (!SkinEvaluate::extract(entity, data, &err))
        return fail(QStringLiteral("could not read skinning: %1").arg(err));
    if (data.weights.empty()) return fail(QStringLiteral("no skin weights on this mesh"));

    switch (op) {
    case WeightOp::Normalize:
        WeightPaintOps::normalize(data.weights);
        crumb(QStringLiteral("weight.normalize"), QStringLiteral("rig normalize-weights"));
        break;
    case WeightOp::Smooth: {
        const auto adj = SkinWeightsPost::buildAdjacency(
            static_cast<int>(data.weights.size()), data.indices.data(), data.indices.size());
        WeightPaintOps::smooth(data.weights, adj, param);
        crumb(QStringLiteral("weight.smooth"), QStringLiteral("rig smooth-weights"));
        break;
    }
    case WeightOp::Limit:
        if (param < 1 || param > 8) return fail(QStringLiteral("limit must be 1..8"));
        WeightPaintOps::limitInfluences(data.weights, param);
        crumb(QStringLiteral("weight.limit"), QStringLiteral("rig limit-weights"));
        break;
    }
    if (!SkinEvaluate::applyWeights(entity, data, &err))
        return fail(QStringLiteral("failed to write weights: %1").arg(err));
    Result r = done();
    r.data["vertices"] = static_cast<int>(data.weights.size());
    return r;
}

Result paintStrokes(Ogre::Entity* entity, const QJsonArray& strokes)
{
    Result chk = needSkeleton(entity);
    if (!chk.ok) return chk;
    if (strokes.isEmpty()) return fail(QStringLiteral("No strokes given"));
    SkinEvaluate::EvalData data;
    QString err;
    if (!SkinEvaluate::extract(entity, data, &err))
        return fail(QStringLiteral("could not read skinning: %1").arg(err));
    if (data.weights.empty()) return fail(QStringLiteral("no skin weights on this mesh"));

    const int vcount = static_cast<int>(data.weights.size());
    const auto adj = SkinWeightsPost::buildAdjacency(vcount, data.indices.data(), data.indices.size());
    Ogre::SkeletonInstance* skel = entity->getSkeleton();

    int touched = 0, index = 0;
    for (const QJsonValue& sv : strokes) {
        const QJsonObject st = sv.toObject();
        const QString boneName = st.value("bone").toString();
        if (boneName.isEmpty() || !skel->hasBone(boneName.toStdString()))
            return fail(QStringLiteral("stroke %1: unknown bone '%2'").arg(index).arg(boneName));
        const QJsonArray c = st.value("center").toArray();
        if (c.size() != 3 || !c[0].isDouble() || !c[1].isDouble() || !c[2].isDouble())
            return fail(QStringLiteral("stroke %1: 'center' must be [x,y,z]").arg(index));
        if (!st.value("radius").isDouble() || st.value("radius").toDouble() <= 0.0)
            return fail(QStringLiteral("stroke %1: 'radius' must be a positive number").arg(index));

        WeightPaintOps::DabOptions o;
        o.radius = st.value("radius").toDouble();
        o.strength = qBound(0.0, st.value("strength").toDouble(0.5), 1.0);
        o.falloff = qBound(0.0, st.value("falloff").toDouble(0.5), 1.0);
        o.maxInfluences = st.value("max_influences").toInt(4);
        const QString mode = st.value("mode").toString(QStringLiteral("add"));
        if (mode == "add") o.mode = WeightPaintOps::BrushMode::Add;
        else if (mode == "subtract") o.mode = WeightPaintOps::BrushMode::Subtract;
        else if (mode == "blur") o.mode = WeightPaintOps::BrushMode::Blur;
        else return fail(QStringLiteral("stroke %1: 'mode' must be add, subtract or blur").arg(index));
        const QString shape = st.value("shape").toString(QStringLiteral("round"));
        if (shape == "round") o.shape = WeightPaintOps::BrushShape::Round;
        else if (shape == "square") o.shape = WeightPaintOps::BrushShape::Square;
        else return fail(QStringLiteral("stroke %1: 'shape' must be round or square").arg(index));

        Ogre::Bone* bone = skel->getBone(boneName.toStdString());
        if (auto* parent = dynamic_cast<Ogre::Bone*>(bone->getParent())) o.fallbackBoneHandle = parent->getHandle();
        const double center[3] = { c[0].toDouble(), c[1].toDouble(), c[2].toDouble() };
        touched += WeightPaintOps::applyDab(data.positions.data(), vcount, data.weights,
                                            center, bone->getHandle(), o, {}, adj);
        ++index;
    }
    crumb(QStringLiteral("weight.paint"), QStringLiteral("rig paint-weights strokes=%1").arg(index));
    if (!SkinEvaluate::applyWeights(entity, data, &err))
        return fail(QStringLiteral("failed to write weights: %1").arg(err));
    Result r = done();
    r.data["strokes"] = index;
    r.data["verticesTouched"] = touched;
    return r;
}

} // namespace RigOps
