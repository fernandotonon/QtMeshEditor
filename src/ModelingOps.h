/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef MODELINGOPS_H
#define MODELINGOPS_H

// Modeling ergonomics pack (epic #821, Track 3): pure-data operations on
// EditableSubMesh, shared by Edit Mode, the CLI and MCP.
//   A  symmetry: mirrorMap (vertex counterparts) + symmetrize (cut at a plane, mirror the half)
//   B  proportional editing: softWeights (+ applyWeighted)
//   C  inset faces, bridge edge loops, solidify
// Triangle meshes only: every op rewrites `triangles` and drops stale n-gon
// `faces` / seam metadata, so the result is always a consistent triangle mesh.

#include "EditableMesh.h"

#include <QString>
#include <functional>
#include <utility>
#include <vector>

namespace ModelingOps {

struct Result {
    bool ok = false;
    QString error;
    int created = 0; ///< triangles / vertices added, op-specific (see each op)
    static Result fail(const QString& e) { Result r; r.error = e; return r; }
    static Result success(int n = 0) { Result r; r.ok = true; r.created = n; return r; }
};

enum class Falloff { Smooth, Sphere, Linear, Sharp };
QString falloffId(Falloff f);
bool falloffFromId(const QString& id, Falloff* out);

/// Group vertices that share a position (UV-seam duplicates): result[i] = group id.
std::vector<int> weldIds(const EditableSubMesh& sm, float eps = 0.0f);

// ---- C: inset / bridge / solidify ------------------------------------------

/// Inset the given triangles (local indices). `individual` insets every
/// triangle on its own; otherwise the selection is treated as one region
/// (only its boundary is inset). `thickness` is the in-plane inset distance
/// (clamped so a face never inverts), `depth` pushes the inner faces along
/// their normal. Returns created = ring triangles added.
Result insetFaces(EditableSubMesh& sm, const std::vector<uint32_t>& tris, float thickness,
                  float depth = 0.0f, bool individual = false);

/// A chain of vertex indices extracted from selected edges.
struct EdgeLoop {
    std::vector<uint32_t> verts;
    bool closed = false;
};
/// Connected chains/cycles formed by the edges (vertex-index pairs). Branching
/// vertices (>2 edges) end a chain.
std::vector<EdgeLoop> edgeLoops(const std::vector<std::pair<uint32_t, uint32_t>>& edges);

/// Bridge two loops of EQUAL vertex count with `segments` quad rows (interpolated
/// in-between rings when segments > 1). Aligns the second loop (direction + start)
/// to minimise the connecting distance. created = triangles added.
Result bridgeLoops(EditableSubMesh& sm, const EdgeLoop& a, const EdgeLoop& b, int segments = 1);

/// Shell: give the submesh wall thickness (wraps SubMeshOps::solidify). created = wall quads.
Result solidify(EditableSubMesh& sm, float thickness = 0.0f);

// ---- A: symmetry ------------------------------------------------------------

/// For every vertex the index of its mirror counterpart across the plane
/// `axis` (0=X,1=Y,2=Z) at `offset` (spatial hash, tolerance `eps`), or -1.
/// A vertex on the plane maps to itself.
std::vector<int> mirrorMap(const EditableSubMesh& sm, int axis, float offset = 0.0f, float eps = 1e-4f);

/// One-shot "Symmetrize": cut the mesh at the plane, keep the `keepPositive`
/// side and append its mirror image. Refused for skinned submeshes (the mirror
/// copy would carry the wrong bone weights). created = triangles in the result.
Result symmetrize(EditableSubMesh& sm, int axis, bool keepPositive = true, float offset = 0.0f,
                  float eps = 1e-5f);

// ---- B: proportional editing -------------------------------------------------

/// Per-vertex influence in [0,1] around the selected vertices: 1 on the selection,
/// falling to 0 at `radius` by `falloff`. `connectedOnly` measures distance along
/// mesh edges (geodesic) instead of straight lines, so one limb does not drag the other.
std::vector<float> softWeights(const EditableSubMesh& sm, const std::vector<uint32_t>& selected,
                               float radius, Falloff falloff, bool connectedOnly);

/// p' = lerp(p, transform(p), weight[i]) for every vertex with weight > 0.
void applyWeighted(EditableSubMesh& sm, const std::vector<float>& weights,
                   const std::function<Ogre::Vector3(const Ogre::Vector3&)>& transform);

} // namespace ModelingOps

#endif // MODELINGOPS_H
