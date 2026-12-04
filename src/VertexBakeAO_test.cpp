// Slice F (#637): AO + alpha bakes.
#include <gtest/gtest.h>

#include "VertexBake.h"
#include "VertexPaintTestFixtures.h"
#include "VertexShading.h"

using namespace VertexPaintFixtures;
using namespace VertexBake;

namespace {

/// Two perpendicular walls meeting along the x axis (an inner 90 degree corner), plus a lone far plane.
EditableSubMesh cornerRoom()
{
    EditableSubMesh s;
    s.materialName = "Room";
    // floor: y=0, z in [0,2]; wall: z=0, y in [0,2]; both x in [0,2]. Normals face the room (+y, +z).
    for (int i = 0; i < 3; ++i) s.vertices.push_back(vert(static_cast<float>(i), 0, 0)); // 0..2 along the crease
    for (int i = 0; i < 3; ++i) s.vertices.push_back(vert(static_cast<float>(i), 0, 2)); // 3..5 floor far edge
    for (int i = 0; i < 3; ++i) s.vertices.push_back(vert(static_cast<float>(i), 2, 0)); // 6..8 wall top edge
    // Wound so the floor normal is +y and the wall normal is +z (both face the room).
    for (int i = 0; i < 2; ++i) {
        const auto u = [](int v) { return static_cast<unsigned>(v); };
        s.triangles.push_back({{u(i), u(3 + i), u(3 + i + 1)}});       // floor
        s.triangles.push_back({{u(i), u(3 + i + 1), u(i + 1)}});
        s.triangles.push_back({{u(i), u(i + 1), u(6 + i)}});           // wall
        s.triangles.push_back({{u(i + 1), u(6 + i + 1), u(6 + i)}});
    }
    for (const auto& v : s.vertices) s.originalPositions.push_back(v.position);
    return s;
}

} // namespace

TEST(VertexBakeAO, InteriorCornerIsDarkerThanExposedEdges)
{
    std::vector<EditableSubMesh> subs{cornerRoom()};
    const auto ao = computeAo(subs, 64, 0.5f);
    ASSERT_EQ(ao.size(), 1u);
    const float crease = ao[0][1];      // on the crease: both walls close by
    const float freeEdge = ao[0][4];    // floor far edge: open above
    EXPECT_LT(crease, freeEdge);
    EXPECT_GT(freeEdge, 0.9f);
    EXPECT_LT(crease, 0.9f);
}

TEST(VertexBakeAO, FlatPlaneIsFullyOpen)
{
    std::vector<EditableSubMesh> subs{plane(4)};
    const auto ao = computeAo(subs, 32, 0.2f); // keep the vector alive (a range-for over a temporary dangles)
    for (float v : ao[0]) EXPECT_FLOAT_EQ(v, 1.0f);
}

TEST(VertexBakeAO, IsDeterministic)
{
    std::vector<EditableSubMesh> subs{cornerRoom()};
    EXPECT_EQ(computeAo(subs, 24, 0.5f), computeAo(subs, 24, 0.5f));
}

TEST(VertexBakeAO, TargetRgbWritesOnlyColour)
{
    std::vector<EditableSubMesh> subs{cornerRoom()};
    AoOptions o;
    o.samples = 64; o.distanceFraction = 0.5f; o.target = AoTarget::Rgb; o.multiply = true;
    const auto r = bakeAo(subs, o);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.verticesBaked, 9);
    for (const auto& v : subs[0].vertices) EXPECT_FLOAT_EQ(v.color.a, 1.0f);
    EXPECT_LT(subs[0].vertices[1].color.r, subs[0].vertices[4].color.r);
}

TEST(VertexBakeAO, TargetAlphaWritesOnlyAlpha)
{
    std::vector<EditableSubMesh> subs{cornerRoom()};
    AoOptions o;
    o.samples = 64; o.distanceFraction = 0.5f; o.target = AoTarget::Alpha;
    bakeAo(subs, o);
    for (const auto& v : subs[0].vertices) { EXPECT_FLOAT_EQ(v.color.r, 1.0f); EXPECT_FLOAT_EQ(v.color.g, 1.0f); }
    EXPECT_LT(subs[0].vertices[1].color.a, subs[0].vertices[4].color.a);
}

TEST(VertexBakeAO, MultiplyKeepsExistingColourReplaceDoesNot)
{
    std::vector<EditableSubMesh> a{cornerRoom()}, b{cornerRoom()};
    for (auto& v : a[0].vertices) v.color = Ogre::ColourValue(1, 0.5f, 0.25f, 1);
    for (auto& v : b[0].vertices) v.color = Ogre::ColourValue(1, 0.5f, 0.25f, 1);
    AoOptions mul;  mul.samples = 32; mul.distanceFraction = 0.5f; mul.target = AoTarget::Rgb; mul.multiply = true;
    AoOptions rep = mul; rep.multiply = false;
    bakeAo(a, mul);
    bakeAo(b, rep);
    EXPECT_NEAR(a[0].vertices[4].color.g, 0.5f * a[0].vertices[4].color.r / 1.0f, 1e-5f); // hue preserved
    EXPECT_FLOAT_EQ(b[0].vertices[4].color.g, b[0].vertices[4].color.r);                   // grey
}

TEST(VertexBakeAO, FlatFacesStayOneColour)
{
    std::vector<EditableSubMesh> subs{cornerRoom()};
    VertexShading::setModes(subs[0], {0, 1, 2, 3, 4, 5, 6, 7}, FaceShadingMode::Flat);
    AoOptions o; o.samples = 32; o.distanceFraction = 0.5f;
    bakeAo(subs, o);
    for (size_t f = 0; f < 8; ++f) {
        const auto c = VertexShading::faceCorners(subs[0], f);
        for (unsigned v : c) EXPECT_EQ(subs[0].vertices[v].color, subs[0].vertices[c[0]].color) << f;
    }
}

TEST(VertexBakeAO, EmptyMeshFailsCleanly)
{
    std::vector<EditableSubMesh> subs{EditableSubMesh{}};
    EXPECT_FALSE(bakeAo(subs, AoOptions{}).ok);
}

TEST(VertexBakeAO, AlphaResetAndDetection)
{
    std::vector<EditableSubMesh> subs{plane(1)};
    EXPECT_FALSE(hasVertexAlpha(subs));
    subs[0].vertices[0].color.a = 0.3f;
    EXPECT_TRUE(hasVertexAlpha(subs));
    EXPECT_EQ(resetAlpha(subs, 1.0f), 1);
    EXPECT_FALSE(hasVertexAlpha(subs));
    EXPECT_FLOAT_EQ(subs[0].vertices[0].color.r, 1.0f); // RGB untouched
    EXPECT_EQ(resetAlpha(subs, 1.0f), 0);
}

TEST(VertexBakeAO, TargetIdsParse)
{
    AoTarget t;
    EXPECT_TRUE(aoTargetFromId("rgb", &t)); EXPECT_EQ(t, AoTarget::Rgb);
    EXPECT_TRUE(aoTargetFromId("alpha", &t)); EXPECT_EQ(t, AoTarget::Alpha);
    EXPECT_TRUE(aoTargetFromId("both", &t)); EXPECT_EQ(t, AoTarget::Both);
    EXPECT_FALSE(aoTargetFromId("blue", &t));
}
