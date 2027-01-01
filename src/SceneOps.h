#ifndef SCENEOPS_H
#define SCENEOPS_H

#include "EditableMesh.h"

#include <OgreMesh.h>

#include <QString>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Ogre {
class Entity;
class SceneNode;
}

/**
 * @brief SceneOps (epic #623): scene-tree / submesh hierarchy operations.
 *
 * Two layers, like PartOps:
 *  - a pure-data core over `SubMeshSet` (EditableSubMesh + display name) that
 *    joins / splits / removes / moves submeshes without touching Ogre buffers,
 *    so every rule is unit-testable headless;
 *  - an Ogre adapter that reads an entity into a `SubMeshSet`, runs an op and
 *    builds a fresh `Ogre::Mesh` (Ogre 14.5 has no removeSubMesh, so every
 *    structural edit rebuilds the mesh — this is the shared "MeshRebuilder"
 *    scaffold), returning a `Plan` of mesh swaps the undo commands (and the
 *    CLI / MCP surfaces) apply.
 */
namespace SceneOps {

/** Submeshes of one mesh plus their display names (parallel vectors). */
struct SubMeshSet {
    std::vector<EditableSubMesh> subs;
    std::vector<QString> names;
};

struct SetResult {
    bool ok = false;
    QString error;
    SubMeshSet set;
    int changedIndex = -1; ///< index of the new/merged submesh, when meaningful.
    /** For each submesh of `set`, the indices (in the INPUT set) it was built
     *  from — used to carry per-submesh visibility across the rebuild. */
    std::vector<std::vector<int>> origin;
};

// ---- pure core ------------------------------------------------------------

/** Merge `indices` (>= 2 distinct, in range) into ONE submesh placed at the
 *  lowest index. Vertices are concatenated (a re-weld by epsilon is NOT done,
 *  so UV seams and hard edges survive), bone assignments preserved. `material`
 *  empty = the first merged submesh's material wins. */
SetResult joinSubMeshes(const SubMeshSet& in, const std::vector<int>& indices,
                        const std::string& material = std::string());

/** Extract the given polygons (face indices when the submesh carries n-gon
 *  faces, otherwise triangle indices) of submesh `index` into a NEW submesh
 *  inserted right after it. Fails when the selection is empty, out of range,
 *  or covers every polygon (nothing would remain). */
SetResult splitSubMeshBySelection(const SubMeshSet& in, int index,
                                  const std::vector<uint32_t>& polygons);

/** One submesh per connected island (vertices that share a POSITION count as
 *  connected, so UV-seam duplicates do not shatter a shell). No-op error when
 *  the submesh is a single island. The first island keeps `index`. */
SetResult splitSubMeshByConnectedComponent(const SubMeshSet& in, int index);

/** Ogre submeshes carry exactly one material, so there is never anything to
 *  split by material; always returns ok=false with an explanatory error. Kept
 *  as an explicit entry point so the CLI / MCP / GUI report it uniformly. */
SetResult splitSubMeshByMaterial(const SubMeshSet& in, int index);

/** Drop submesh `index`. Fails if it is the only one. */
SetResult removeSubMesh(const SubMeshSet& in, int index);

/** Map LOCAL triangle indices of `sub` to the polygon indices
 *  `splitSubMeshBySelection` addresses (identity when it has no n-gon faces). */
std::vector<uint32_t> polygonsForTriangles(const EditableSubMesh& sub,
                                           const std::vector<uint32_t>& localTriangles);

/** Number of polygons `splitSubMeshBySelection` addresses for `index`. */
size_t polygonCount(const EditableSubMesh& sub);

// ---- Ogre adapter ---------------------------------------------------------

/** One entity whose mesh is replaced. */
struct Swap {
    std::string entityName;
    Ogre::MeshPtr before; ///< resident original (for undo).
    Ogre::MeshPtr after;  ///< freshly built replacement.
    /** For each submesh of `after`: the (swap index, old submesh index) pairs
     *  it descends from, so hidden submeshes stay hidden (empty = unknown,
     *  treated as visible). */
    std::vector<std::vector<std::pair<int, int>>> origin;
};

struct Plan {
    bool ok = false;
    QString error;
    QString warning; ///< succeeded, with something to tell the user (e.g. an uncapped cut)
    std::vector<Swap> swaps;
    /** Visibility of every swapped entity's submeshes captured by applyPlan
     *  (restored by revertPlan). */
    mutable std::vector<std::vector<bool>> visBefore;
    /** Live per-SubEntity material names captured by applyPlan (restored by revertPlan). */
    mutable std::vector<std::vector<std::string>> matBefore;
    int newSubMeshIndex = -1; ///< see SetResult::changedIndex.
};

Ogre::Entity* findEntity(const std::string& entityName);

bool readSet(Ogre::Entity* entity, SubMeshSet& out);

/** Build a mesh from `set`, bound to `skeletonName` when non-empty. */
Ogre::MeshPtr buildMesh(const SubMeshSet& set, const std::string& baseName,
                        const QString& skeletonName);

Plan planJoin(Ogre::Entity* entity, const std::vector<int>& indices,
              const std::string& material = std::string());
Plan planSplitBySelection(Ogre::Entity* entity, int index,
                          const std::vector<uint32_t>& polygons);
/** Split off the faces whose GLOBAL triangle indices (submesh-then-local, the
 *  EditModeController selection convention) are given. All must belong to one
 *  submesh; n-gon faces are taken whole when any of their triangles is named. */
Plan planSplitByGlobalTriangles(Ogre::Entity* entity, const std::vector<uint32_t>& triangles);
Plan planSplitByComponent(Ogre::Entity* entity, int index);
Plan planSplitByMaterial(Ogre::Entity* entity, int index);
Plan planRemove(Ogre::Entity* entity, int index);
/** Move submesh `index` of `src` into `dst` (appended). The skeleton must
 *  match by name when the moved submesh carries bone weights. */
Plan planMove(Ogre::Entity* src, int index, Ogre::Entity* dst);

/** Replace the entity's mesh in place (same node, same entity name). Clears
 *  every SelectionSet reference first and re-selects the node. Returns the
 *  new entity or null. Used by the commands and by headless callers. */
Ogre::Entity* swapEntityMesh(const std::string& entityName, const Ogre::MeshPtr& mesh);
bool applyPlan(const Plan& plan);
bool revertPlan(const Plan& plan);

/** Per-SubEntity visibility (in-scene authoring state, never exported). */
bool setSubEntityVisible(const std::string& entityName, int index, bool visible);

/// Visibility listeners: called after ANY submesh visibility change (tree
/// toggle, undo/redo, MCP, mesh rebuild). Returns an id for removal.
int addVisibilityListener(std::function<void()> fn);
void removeVisibilityListener(int id);
bool isSubEntityVisible(const std::string& entityName, int index);

/** Plan for moving an entity onto another scene node. An Ogre entity has no
 *  transform of its own (it takes its node's), so "keep world" works by BAKING
 *  the relative node transform (source world -> target local) into the mesh;
 *  "keep local" just re-attaches and the model jumps with the new node.
 *  Skinned meshes cannot be baked (keepWorld is refused for them). */
Plan planMoveEntity(Ogre::Entity* entity, Ogre::SceneNode* target, bool keepWorld);

/** Detach the entity from its node and attach it to `nodeName`. */
bool attachEntityToNode(const std::string& entityName, const std::string& nodeName);

} // namespace SceneOps

#endif // SCENEOPS_H
