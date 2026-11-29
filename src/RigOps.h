/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

#ifndef RIGOPS_H
#define RIGOPS_H

// Shared, surface-agnostic rig-editing operations (#564, epic #554 Slice J).
//
// `qtmesh rig` (CLI) and the MCP rig tools both call these, so the two cannot
// drift. Each takes an explicit Ogre::Entity (no selection state). With
// `undoable` true the edit is pushed as the same QUndoCommand the Inspector
// uses (one Ctrl+Z step, entity resolved by name); with false it runs the
// SkeletonEditor static directly (CLI: the process exits right after).
// (The MCP normalize/smooth/limit tools instead go through SkinWeightController
// so they are one undo step; weightOp is the headless/CLI path.)

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <OgreVector.h>

#include <optional>

namespace Ogre { class Entity; }

namespace RigOps {

struct Result {
    bool ok = false;
    QString error;
    QJsonObject data;
};

// Bone listing: name, parent, local TRS, child count, weighted-vertex count.
Result listBones(Ogre::Entity* entity);

Result addBone(Ogre::Entity* entity, const QString& name, const QString& parent,
               const std::optional<Ogre::Vector3>& localPos, bool undoable);
Result removeBone(Ogre::Entity* entity, const QString& name, bool removeChildren,
                  bool transferWeights, bool undoable);
Result renameBone(Ogre::Entity* entity, const QString& oldName,
                  const QString& newName, bool undoable);
Result duplicateBone(Ogre::Entity* entity, const QString& name, bool undoable);
Result reparentBone(Ogre::Entity* entity, const QString& name,
                    const QString& newParent, bool keepWorld, bool undoable);
// Copies the bones (and their descendants) onto `dst`; the source keeps them.
Result attachBones(Ogre::Entity* src, const QStringList& srcBones,
                   Ogre::Entity* dst, bool undoable);

// bones empty → every bone. Reads the entity's CURRENT pose (pose it first).
Result captureRestPose(Ogre::Entity* entity, const QStringList& bones, bool undoable);
Result resetRestPose(Ogre::Entity* entity, bool undoable);

// Pose the entity at `time` of `animation` (so captureRestPose sees it).
bool poseAt(Ogre::Entity* entity, const QString& animation, float time, QString* error);

// Whole-mesh weight clean-ups on the EXISTING weights (not undoable here: the
// GUI/MCP-live path goes through SkinWeightController for undo).
enum class WeightOp { Normalize, Smooth, Limit };
Result weightOp(Ogre::Entity* entity, WeightOp op, int param);

// Offline weight painting: each stroke is
//   {"bone":"Name","center":[x,y,z] (mesh-local),"radius":r,"strength":0..1,
//    "falloff":0..1,"mode":"add|subtract|blur","shape":"round|square",
//    "max_influences":N}
// Applied in order through WeightPaintOps::applyDab — the brush the viewport uses.
Result paintStrokes(Ogre::Entity* entity, const QJsonArray& strokes);

} // namespace RigOps

#endif
