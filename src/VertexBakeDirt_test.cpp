// Slice F (#637): cavity / dirt-mask bake.
#include <gtest/gtest.h>

#include "VertexBake.h"
#include "VertexPaintTestFixtures.h"
#include "VertexShading.h"

using namespace VertexPaintFixtures;
using namespace VertexBake;

namespace {

/// Open box: floor + two walls meeting at a concave corner at the origin, normals facing the room.
EditableSubMesh innerCorner()
{
    EditableSubMesh s;
    s.materialName = "Corner";
    s.vertices.push_back(vert(0, 0, 0));      // 0 corner
    s.vertices.push_back(vert(1, 0, 0));      // 1 along x on floor and wall-x? (floor)
    s.vertices.push_back(vert(0, 0, 1));      // 2
    s.vertices.push_back(vert(0, 1, 0));      // 3
    s.vertices.push_back(vert(1, 0, 1));      // 4
    s.vertices.push_back(vert(1, 1, 0));      // 5 (wall z=0)
    s.vertices.push_back(vert(0, 1, 1));      // 6 (wall x=0)
    // floor y=0 (normal +y), wall z=0 (normal +z), wall x=0 (normal +x)
    s.triangles.push_back({{0, 2, 4}});
    s.triangles.push_back({{0, 4, 1}});
    s.triangles.push_back({{0, 1, 5}});
    s.triangles.push_back({{0, 5, 3}});
    s.triangles.push_back({{0, 3, 6}});
    s.triangles.push_back({{0, 6, 2}});
    for (const auto& v : s.vertices) s.originalPositions.push_back(v.position);
    return s;
}

} // namespace

TEST(VertexBakeDirt, ConcaveCornerHasCavityFlatPlaneHasNone)
{
    std::vector<EditableSubMesh> corner{innerCorner()};
    const auto cav = computeCavity(corner);
    EXPECT_GT(cav[0][0], 0.5f);
    std::vector<EditableSubMesh> flat{plane(3)};
    const auto flatCav = computeCavity(flat);
    for (float v : flatCav[0]) EXPECT_FLOAT_EQ(v, 0.0f);
}

TEST(VertexBakeDirt, ConvexRidgeHasNoCavity)
{
    // Roof ridge: normals face outward/up, neighbours fall away below the tangent plane.
    EditableSubMesh s;
    s.vertices = {vert(0, 1, 0), vert(-1, 0, 0), vert(1, 0, 0), vert(0, 1, 1), vert(-1, 0, 1), vert(1, 0, 1)};
    s.triangles = {{{0, 1, 4}}, {{0, 4, 3}}, {{0, 3, 5}}, {{0, 5, 2}}};
    std::vector<EditableSubMesh> subs{s};
    EXPECT_FLOAT_EQ(computeCavity(subs)[0][0], 0.0f);
}

TEST(VertexBakeDirt, DirtTintsConcaveVerticesOnly)
{
    std::vector<EditableSubMesh> subs{innerCorner()};
    DirtOptions o;
    o.colour = Ogre::ColourValue(0, 0, 0, 1);
    o.strength = 1.0f;
    o.threshold = 0.2f;
    const auto r = bakeDirt(subs, o);
    ASSERT_TRUE(r.ok);
    EXPECT_GT(r.verticesBaked, 0);
    EXPECT_LT(subs[0].vertices[0].color.r, 0.5f);          // corner darkened
    EXPECT_FLOAT_EQ(subs[0].vertices[4].color.r, 1.0f);    // outer vertex untouched
}

TEST(VertexBakeDirt, StrengthZeroAndHighThresholdChangeNothing)
{
    std::vector<EditableSubMesh> a{innerCorner()}, b{innerCorner()};
    DirtOptions none; none.strength = 0.0f;
    bakeDirt(a, none);
    EXPECT_FLOAT_EQ(a[0].vertices[0].color.r, 1.0f);
    DirtOptions hard; hard.threshold = 0.999f; hard.strength = 1.0f;
    bakeDirt(b, hard);
    EXPECT_GT(b[0].vertices[0].color.r, 0.0f);
}

TEST(VertexBakeDirt, AlphaIsPreserved)
{
    std::vector<EditableSubMesh> subs{innerCorner()};
    subs[0].vertices[0].color.a = 0.4f;
    DirtOptions o; o.strength = 1.0f; o.threshold = 0.1f;
    bakeDirt(subs, o);
    EXPECT_FLOAT_EQ(subs[0].vertices[0].color.a, 0.4f);
}

TEST(VertexBakeDirt, FlatFacesStayOneColour)
{
    std::vector<EditableSubMesh> subs{innerCorner()};
    VertexShading::setModes(subs[0], {0, 1, 2, 3, 4, 5}, FaceShadingMode::Flat);
    DirtOptions o; o.strength = 1.0f; o.threshold = 0.1f;
    bakeDirt(subs, o);
    for (size_t f = 0; f < 6; ++f) {
        const auto c = VertexShading::faceCorners(subs[0], f);
        for (unsigned v : c) EXPECT_EQ(subs[0].vertices[v].color, subs[0].vertices[c[0]].color) << f;
    }
}
