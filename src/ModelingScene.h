#pragma once

#include "SceneOps.h"

#include <QJsonObject>

namespace Ogre { class Entity; }

/// Scene side of the modeling ergonomics pack (#821 T3): applies one ModelingOps
/// operation, described by a JSON spec, to a submesh of an entity and returns an
/// undoable SceneOps::Plan (the mesh is rebuilt). Shared by MCP and the CLI.
///
/// spec = { "op": "inset"|"bridge"|"solidify"|"symmetrize"|"proportional_move",
///          "submesh": 0,
///          inset:      "faces":[tri...], "thickness", "depth", "individual"
///          bridge:     "loop_a":[v...], "loop_b":[v...], "closed", "segments"
///          solidify:   "thickness"
///          symmetrize: "axis":"x|y|z", "keep":"positive|negative", "offset"
///          proportional_move: "vertices":[v...], "delta":[x,y,z], "radius",
///                      "falloff", "connected_only", "mirror_axis":"x|y|z" }
namespace ModelingScene
{
QStringList opIds();
SceneOps::Plan planOp(Ogre::Entity* entity, const QJsonObject& spec);
} // namespace ModelingScene
