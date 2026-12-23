/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef VERTEX_PAINT_OPS_H
#define VERTEX_PAINT_OPS_H

#include "BrushEngine.h"
#include "BrushFootprint.h"
#include "EditableMesh.h"
#include "GradientRamp.h"

#include <functional>
#include <string>
#include <vector>

/**
 * Shading-mode-aware vertex paint (epic #631, Slices B #633 / C #634 / D #635 /
 * E #636 eyedropper). Pure data over `std::vector<EditableSubMesh>` — no Ogre
 * buffers, no singletons — so every behaviour is unit-tested headlessly. The
 * Ogre-facing controller and the CLI/MCP front ends only translate to and from
 * this layer.
 *
 * `BrushEngine`/`BrushFootprint` (Paint v2) stay shading-agnostic; this layer
 * is where "which corners does a stroke write" is decided.
 */
namespace VertexPaint {

/// A face addressed across submeshes.
struct FaceRef {
    size_t sub = 0;
    size_t face = 0;
    bool operator==(const FaceRef& o) const { return sub == o.sub && face == o.face; }
    bool operator<(const FaceRef& o) const { return sub != o.sub ? sub < o.sub : face < o.face; }
};

/// Stroke-level shading override (Slice B).
enum class StrokeShading {
    Inherit = 0, ///< touched flat faces take one colour, smooth faces per-corner
    Flat = 1,    ///< force every touched face Flat
    Smooth = 2,  ///< force every touched face Smooth
};
const char* strokeShadingId(StrokeShading s);
bool strokeShadingFromId(const std::string& id, StrokeShading* out);

/// Colour channels a stroke may write (Slice C sub-channel picker).
enum Channel : uint8_t {
    ChR = 1, ChG = 2, ChB = 4, ChA = 8,
    ChColour = ChR | ChG | ChB,
    ChAll = ChColour | ChA,
};
/// "colour" | "alpha" | "r" | "g" | "b" | "all".
bool channelsFromId(const std::string& id, uint8_t* out);

struct BrushParams {
    Ogre::Vector3 center = Ogre::Vector3::ZERO;
    Ogre::Vector3 normal = Ogre::Vector3::UNIT_Y; ///< surface normal at the hit (stamp / gradient orientation)
    float radius = 0.1f;
    Ogre::ColourValue colour = Ogre::ColourValue::White;
    float strength = 0.5f;   ///< 0..1
    float falloff = 0.5f;    ///< 0..1, exponent curve [1..6] like the legacy brush
    bool square = false;
    StrokeShading shading = StrokeShading::Inherit;
    uint8_t channels = ChAll;
    /// Pen pressure 0..1, scales BOTH radius and strength (1 = no tablet).
    float pressure = 1.0f;

    /// Optional colour source (gradient ramp). `colourSource.solid` is ignored
    /// when `useColourSource` is false; `dx`/`dy` are filled per vertex.
    bool useColourSource = false;
    BrushEngine::SampleParams colourSource;

    /// Optional stamp: its alpha multiplies the per-vertex weight.
    const BrushFootprint::ImageRgba* stamp = nullptr;
    float stampRotationRad = 0.0f;
};

struct StrokeResult {
    bool changed = false;
    bool topologyChanged = false; ///< vertices were split / merged (needs a full buffer rebuild)
    int facesTouched = 0;
    int verticesTouched = 0;
};

/// Apply one dab. On a mesh with no shading metadata and the Inherit override
/// this is arithmetically identical to the legacy brush.
StrokeResult applyBrush(std::vector<EditableSubMesh>& subs, const BrushParams& p);

/// Mirror `p.center` / `p.normal` across the local planes through `pivot` for
/// every non-empty subset of `axesMask` (bit0 = X, bit1 = Y, bit2 = Z): 1 axis
/// gives 1 extra dab, 3 axes 7. The original is NOT included.
std::vector<BrushParams> mirroredDabs(const BrushParams& p, const Ogre::Vector3& pivot, int axesMask);

/// applyBrush on the dab and on each mirror, merged into one result.
StrokeResult applyBrushSymmetric(std::vector<EditableSubMesh>& subs, const BrushParams& p,
                                 const Ogre::Vector3& pivot, int axesMask);

// ---------------------------------------------------------------- fills (D)

Ogre::Vector3 faceCentroid(const EditableSubMesh& sub, size_t f);
size_t totalFaces(const std::vector<EditableSubMesh>& subs);

struct IslandOptions {
    bool stopAtShadingBoundary = true;
    bool stopAtMaterialBoundary = true;
    bool stopAtSharpEdge = false;
    float sharpAngleDeg = 30.0f;
    /// >= 0: only join faces whose mean colour is within this per-channel (L-inf) distance of the SEED face's.
    float colourTolerance = -1.0f;
};
/// Flood-fill the faces connected to `seed`. Adjacency is by shared WELDED
/// position (a UV-seam duplicate or a flat-face split vertex does not cut the
/// island). Returned in ascending order, seed included.
std::vector<FaceRef> selectIsland(const std::vector<EditableSubMesh>& subs, FaceRef seed,
                                  const IslandOptions& opt);

/// Every face of every submesh using the same material as `subs[sub]`.
std::vector<FaceRef> facesByMaterial(const std::vector<EditableSubMesh>& subs, size_t sub);

using FaceColourFn = std::function<Ogre::ColourValue(const FaceRef&, const Ogre::Vector3& centroid)>;

struct FillResult {
    int facesFilled = 0;
    bool topologyChanged = false;
};
/// Shading-aware fill: a flat face takes one colour; a smooth face's corners
/// all take the colour, after the region is separated from its neighbours so
/// they keep theirs. `channels` restricts what is written.
FillResult fillFaces(std::vector<EditableSubMesh>& subs, const std::vector<FaceRef>& faces,
                     const FaceColourFn& colourFor, uint8_t channels = ChAll);
FillResult fillFacesSolid(std::vector<EditableSubMesh>& subs, const std::vector<FaceRef>& faces,
                          const Ogre::ColourValue& colour, uint8_t channels = ChAll);

/// Reproducible: the same seed and inputs always give the same colours.
FillResult fillFacesRandomPalette(std::vector<EditableSubMesh>& subs, const std::vector<FaceRef>& faces,
                                  const std::vector<Ogre::ColourValue>& palette, uint32_t seed);

enum class GradientShape { Linear = 0, Radial = 1 };
/// Ramp indexed by distance from `anchor` (Radial) or by the projection onto the
/// anchor -> farthest-centroid axis (Linear), normalised over the selection.
FillResult fillFacesGradient(std::vector<EditableSubMesh>& subs, const std::vector<FaceRef>& faces,
                             const GradientRamp::Ramp& ramp, const Ogre::Vector3& anchor,
                             GradientShape shape);

// --------------------------------------------------------- eyedropper (E)

struct Sample {
    bool ok = false;
    Ogre::ColourValue colour = Ogre::ColourValue::White;
    FaceShadingMode mode = FaceShadingMode::Smooth;
    std::string error;
};
/// Flat-like face -> its single colour. Smooth face -> corner colours blended
/// at `localPoint` (the fan triangle containing / nearest the point).
Sample sampleFace(const std::vector<EditableSubMesh>& subs, FaceRef f, const Ogre::Vector3& localPoint);
/// Same, with explicit barycentric weights over the face's first three corners.
Sample sampleFaceBarycentric(const std::vector<EditableSubMesh>& subs, FaceRef f, float b0, float b1, float b2);
/// The corner of `f` nearest `localPoint`, regardless of mode (Alt+Shift).
Sample sampleNearestCorner(const std::vector<EditableSubMesh>& subs, FaceRef f, const Ogre::Vector3& localPoint);

/// The face whose surface is nearest `p` (mesh-local). False for an empty mesh.
bool faceAtLocalPoint(const std::vector<EditableSubMesh>& subs, const Ogre::Vector3& p, FaceRef* out,
                      float* distance = nullptr);

/// All faces of the mesh, in submesh order.
std::vector<FaceRef> allFaces(const std::vector<EditableSubMesh>& subs);
/// Resolve a face index in the GLOBAL face space (submeshes concatenated).
bool resolveGlobalFace(const std::vector<EditableSubMesh>& subs, size_t globalIndex, FaceRef* out);

} // namespace VertexPaint

#endif // VERTEX_PAINT_OPS_H
