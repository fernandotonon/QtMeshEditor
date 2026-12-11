#pragma once

#include "SceneOps.h"

#include <QJsonObject>
#include <OgreVector3.h>
#include <map>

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
///          weighted_normals: "weight":"area|angle|area_angle"; auto_smooth: "angle", "weight"
///          sculpt: "mode":"grab|smooth|inflate|pinch|flatten|crease", "points":[[x,y,z]...], "radius", "strength",
///                  "falloff", "delta":[x,y,z] (grab), "mirror_axis"
///          proportional_move: "vertices":[v...], "delta":[x,y,z], "radius",
///                      "falloff", "connected_only", "mirror_axis":"x|y|z" }
namespace ModelingScene
{
QStringList opIds();
/// "Sculpt as new morph target": run the sculpt/proportional spec on a COPY of the
/// submesh and return the per-vertex deltas as a morph slice (the mesh itself is untouched).
/// `handle` is Ogre's 1-based submesh handle (0 = shared vertices).
bool morphFromSpec(Ogre::Entity* entity, const QJsonObject& spec, std::map<unsigned int, Ogre::Vector3>* offsets,
                   unsigned short* handle, QString* error);
SceneOps::Plan planOp(Ogre::Entity* entity, const QJsonObject& spec);
} // namespace ModelingScene
