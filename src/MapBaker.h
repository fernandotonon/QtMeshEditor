/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef MAPBAKER_H
#define MAPBAKER_H

// High-poly -> low-poly map transfer (epic #821, Track 1, slices A + B).
//
// For every texel of the LOW mesh's UV layout a ray is cast along the
// (cage-expanded) surface normal into the HIGH mesh; whatever the hit point
// says (normal, occlusion, position, thickness, id, height) is written into
// the texel. Pure data (Ogre math types + QImage, no scene, no GL), so every
// map is unit-testable on small known geometry. The acceleration structure is
// an in-house BVH (the epic allows Embree later if perf demands it).

#include <OgreVector2.h>
#include <OgreVector3.h>
#include <QImage>
#include <functional>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <map>
#include <vector>

namespace MapBaker {

/// Triangle mesh in the form the baker needs. Normals/UVs are optional per
/// vertex array (empty = derived / unused).
struct Mesh {
    std::vector<Ogre::Vector3> positions;
    std::vector<Ogre::Vector3> normals;   ///< per vertex; empty -> face normals
    std::vector<Ogre::Vector2> uvs;       ///< per vertex; REQUIRED on the low mesh
    std::vector<uint32_t> indices;        ///< 3 per triangle
    std::vector<int> triMaterial;         ///< per triangle (optional, for the ID map)
};

enum class MapType {
    NormalTangent, ///< tangent-space normal (+Y up, OpenGL / MikkTSpace-style)
    NormalObject,  ///< object-space normal
    AO,            ///< ambient occlusion sampled on the high mesh
    Position,      ///< hit position normalised to the high mesh bounds
    Thickness,     ///< distance travelled inward through the high mesh
    Height,        ///< 0.5 = on the low surface, >0.5 = high is above it
    MaterialId,    ///< flat colour per high-poly material
    Curvature      ///< convex/concave from the high normal's divergence
};

QString mapId(MapType t);
bool mapFromId(const QString& id, MapType* out);
QStringList allMapIds();

/// How each texel's tangent frame is derived for the tangent-space normal map.
enum class TangentBasis {
    Mikk, ///< MikkTSpace (Blender/Substance/Unity/glTF standard): decodes correctly in those tools
    Uv    ///< per-triangle frame from the UV parametrisation (the pre-MikkTSpace behaviour)
};

struct Options {
    TangentBasis tangents = TangentBasis::Mikk; ///< falls back to Uv (reported in Result) if MikkTSpace fails
    int resolution = 1024;
    int paddingPixels = 8;      ///< dilation past the UV islands (kills edge bleed)
    float cageDistance = 0.0f;  ///< ray start offset; <= 0 -> auto (2 % of the high bounds diagonal)
    int aoSamples = 32;
    float aoDistance = 0.0f;    ///< <= 0 -> auto (10 % of the high bounds diagonal)
    bool averageNormals = true; ///< interpolate low vertex normals (anti-skew); false = face normal
    bool flipGreen = false;     ///< DirectX (+Y down) normal maps
    bool keepFloat = false;     ///< also return the un-quantised float RGBA (Result::floatMaps), for EXR output
    /// Optional progress hook, fraction 0..1 (called about 100 times). Returning false cancels the bake (Result::error = "cancelled").
    std::function<bool(float)> progress;
};

struct Result {
    std::map<MapType, QImage> maps; ///< RGBA8888, resolution^2
    std::map<MapType, std::vector<float>> floatMaps; ///< RGBA32F, resolution^2*4, row 0 = top (only with Options::keepFloat)
    int texelsCovered = 0;          ///< texels inside a UV island
    int texelsHit = 0;              ///< ... whose ray reached the high mesh
    float cageDistance = 0.0f;      ///< the value actually used
    TangentBasis tangentsUsed = TangentBasis::Uv; ///< what the normal map was really encoded against
    QString error;
    bool ok() const { return error.isEmpty(); }
};

/// Bake `maps` of `high` onto `low`. Never throws; sets Result::error on bad input.
Result bake(const Mesh& low, const Mesh& high, const std::vector<MapType>& maps,
            const Options& options);

// ---- `_low` / `_high` name groups (epic #821 T1) -------------------------------

/// Objects whose names differ only by a low/high marker bake together:
/// `Rock_low` + `Rock_high` (or `_lp`/`_hp`, `.low`/`.high`, `-low`/`-high`,
/// ` low`/` high`, case-insensitive; a trailing `.001`-style copy suffix is
/// ignored). Several lows or highs of one base form ONE group (a prop made of
/// parts). A base with only one side is reported in `unpaired`.
struct NameGroup {
    QString base;
    std::vector<int> low;   ///< indices into the input name list
    std::vector<int> high;
};
struct NamePairing {
    std::vector<NameGroup> groups;  ///< bases that have both sides, sorted by base
    QStringList unpaired;           ///< "Base (no high)" / "Base (no low)"
};
NamePairing pairByName(const std::vector<QString>& names);

/// Append `src` to `dst` (indices re-based, material ids kept).
void appendMesh(Mesh& dst, const Mesh& src);

// ---- exposed for tests -------------------------------------------------------

struct Hit {
    float t = 0.0f;
    int tri = -1;
    float u = 0.0f, v = 0.0f; ///< barycentrics of vertices 1 and 2
};

/// Bounding-volume hierarchy over a mesh's triangles.
class Bvh {
public:
    explicit Bvh(const Mesh& mesh);
    /// Nearest hit with t in [0, maxT]; false on a miss.
    bool closest(const Ogre::Vector3& origin, const Ogre::Vector3& dir, float maxT, Hit* hit) const;
    /// Any hit with t in [0, maxT].
    bool occluded(const Ogre::Vector3& origin, const Ogre::Vector3& dir, float maxT) const;
    Ogre::Vector3 boundsMin() const { return m_min; }
    Ogre::Vector3 boundsMax() const { return m_max; }

private:
    struct Node {
        Ogre::Vector3 lo, hi;
        int left = -1, right = -1;  ///< children, or -1 for a leaf
        int first = 0, count = 0;   ///< leaf triangle range into m_order
    };
    int build(int first, int count);
    bool intersectTri(int tri, const Ogre::Vector3& o, const Ogre::Vector3& d, float maxT, Hit* h) const;

    const Mesh& m_mesh;
    std::vector<int> m_order;
    std::vector<Node> m_nodes;
    std::vector<Ogre::Vector3> m_centroid;
    Ogre::Vector3 m_min, m_max;
};

/// Interpolated (smooth) or face normal of triangle `tri` at barycentrics (u,v).
Ogre::Vector3 normalAt(const Mesh& m, int tri, float u, float v, bool smooth);

} // namespace MapBaker

#endif // MAPBAKER_H
