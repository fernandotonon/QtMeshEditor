#pragma once

#include <QJsonObject>
#include <QString>

/// Scene side of the physics epic (#821 T4): builds bodies from entities, runs
/// PhysicsSim / ClothSim / Ragdoll, and writes the BAKE into the scene.
///
/// spec = { "mode": "rigid" | "ragdoll" | "cloth",
///          "frames": 120, "fps": 30, "substeps": 8, "clip": "Physics",
///          "gravity": [0,-9.81,0],
///          rigid:   "entities": [names, default all], "static": [names or substrings], "shape": "box|sphere|capsule|hull",
///                   "ground": true|height, "restitution", "friction", "mass"
///                   -> a node-animation clip (TRS keys on each dynamic node)
///          ragdoll: "entity": name, "ground_height", "ground_angle" (deg about Z), "total_mass", "limit_scale"
///                   -> a skeletal animation clip on the entity's skeleton
///          cloth:   "entity": name (single submesh), "pin": [vertex...], "pin_top": fraction,
///                   "colliders": [{"type":"sphere","center":[..],"radius":r} | {"type":"plane","normal":[..],"offset":d}
///                                 | {"type":"capsule","a":[..],"b":[..],"radius":r}], "ground": height,
///                   "stretch_compliance", "bend_compliance", "wind": [x,y,z]
///                   -> a vertex-animation (VAT_POSE) clip on the mesh (mesh-local space) }
namespace PhysicsScene
{
struct Outcome {
    bool ok = false;
    QString error;
    QJsonObject info; ///< clip name, frame count, bodies...
};

Outcome run(const QJsonObject& spec);
} // namespace PhysicsScene
