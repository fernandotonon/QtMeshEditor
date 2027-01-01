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
#include <map>
#include <utility>
#include <vector>

namespace ModelingOps {

struct Result {
    bool ok = false;
    QString error;
    int created = 0; ///< triangles / vertices added, op-specific (see each op)
    QString warning; ///< succeeded, but with something the caller should report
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

/// Voxel remesh (epic #821 T6): rebuild the submesh as ONE closed, manifold
/// surface by voxelising it and re-extracting (QuadRemesh::voxelRemesh).
/// `resolution` = cells along the longest bounding-box axis (16..512). Good for
/// merging intersecting parts, closing holes and getting even topology before
/// sculpting; the surface lands up to ~a voxel off the original and UVs, colours
/// and normal metadata are NOT carried over (re-unwrap afterwards). created =
/// triangles in the result.
Result voxelRemesh(EditableSubMesh& sm, int resolution = 96);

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

/// "Bisect": cut the mesh with an arbitrary plane {p : normal·p == offset}, keep the
/// side the normal points to (`keepPositive`) or the other one, and drop the rest.
/// With `fill`, every closed loop the cut leaves open is capped with a flat face
/// facing out of the kept half, so a hollow shell reads as solid at the cut.
/// Cut vertices interpolate every attribute; skin weights are kept (no mirror copy).
/// created = triangles in the result.
Result bisect(EditableSubMesh& sm, const Ogre::Vector3& normal, float offset = 0.0f, bool keepPositive = true,
              bool fill = true, float eps = 1e-5f);

// ---- B: proportional editing -------------------------------------------------

/// Per-vertex influence in [0,1] around the selected vertices: 1 on the selection,
/// falling to 0 at `radius` by `falloff`. `connectedOnly` measures distance along
/// mesh edges (geodesic) instead of straight lines, so one limb does not drag the other.
std::vector<float> softWeights(const EditableSubMesh& sm, const std::vector<uint32_t>& selected,
                               float radius, Falloff falloff, bool connectedOnly);

/// p' = lerp(p, transform(p), weight[i]) for every vertex with weight > 0.
void applyWeighted(EditableSubMesh& sm, const std::vector<float>& weights,
                   const std::function<Ogre::Vector3(const Ogre::Vector3&)>& transform);


// ---- 6b: custom vertex normals ----------------------------------------------

enum class NormalWeight { Area, Angle, AreaAngle };
QString normalWeightId(NormalWeight w);
bool normalWeightFromId(const QString& id, NormalWeight* out);

/// Replace every vertex normal by the face-normal average around its WELDED
/// position, weighted by face area / corner angle / both ("weighted normals").
/// Keeps flat faces flat on beveled hard-surface models (Area) and avoids
/// triangulation bias (Angle). created = vertices rewritten.
Result weightedNormals(EditableSubMesh& sm, NormalWeight weight = NormalWeight::AreaAngle);

/// Hard/soft edges by angle: every edge sharper than `angleDeg` becomes hard
/// (the vertices along it are split per smoothing group) and normals are set
/// from the smooth groups. created = vertices added.
Result autoSmooth(EditableSubMesh& sm, float angleDeg = 30.0f, NormalWeight weight = NormalWeight::AreaAngle);

/// Transfer normals from `source` by nearest surface point (positions only; same space).
Result transferNormals(EditableSubMesh& sm, const EditableSubMesh& source);

// ---- 6a: sculpt brushes -------------------------------------------------------

enum class SculptMode { Grab, Smooth, Inflate, Pinch, Flatten, Crease };
QString sculptModeId(SculptMode m);
bool sculptModeFromId(const QString& id, SculptMode* out);

struct SculptDab {
    SculptMode mode = SculptMode::Inflate;
    Ogre::Vector3 center = Ogre::Vector3::ZERO;
    float radius = 0.5f;
    float strength = 0.5f;            ///< 0..1 (Grab ignores it; the delta is the strength)
    Falloff falloff = Falloff::Smooth;
    Ogre::Vector3 delta = Ogre::Vector3::ZERO; ///< Grab: how far the centre is dragged
    int mirrorAxis = -1;              ///< also apply the mirrored dab (X/Y/Z = 0/1/2)
};
/// One brush dab. created = vertices moved.
Result sculptDab(EditableSubMesh& sm, const SculptDab& dab);

/// Per-vertex offsets (current - before) as a sparse map, for "sculpt as new morph target".
std::map<unsigned int, Ogre::Vector3> morphOffsets(const EditableSubMesh& before, const EditableSubMesh& after, float epsilon = 1e-7f);

} // namespace ModelingOps

#endif // MODELINGOPS_H
