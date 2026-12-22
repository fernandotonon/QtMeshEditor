#pragma once

#include "MeshBoolean.h"
#include "SceneOps.h"

#include <QString>

namespace Ogre { class Entity; }

/// Scene side of the boolean epic (#821 T2): reads entities in WORLD space, runs
/// MeshBoolean, and returns an undoable SceneOps::Plan that replaces entity A's
/// mesh with the result (B is left alone; delete it separately).
namespace MeshBooleanOps
{
struct Input {
    MeshBoolean::Mesh mesh;
    std::vector<std::string> materials; ///< group index -> material name
};

/// World-space triangle soup with one group per distinct material. Fails for skinned meshes.
bool read(Ogre::Entity* entity, Input* out, QString* error);

/// Run `op`, writing the result into A's local space. `plan.ok` false carries the reason.
SceneOps::Plan plan(Ogre::Entity* a, Ogre::Entity* b, MeshBoolean::Op op);

/// Convert a boolean result into submeshes (one per material), positions mapped by `inverse`.
bool buildSubMeshes(const MeshBoolean::Result& r, const Input& a, const Input& b,
                    const Ogre::Matrix4& inverse, std::vector<EditableSubMesh>* out);
} // namespace MeshBooleanOps
