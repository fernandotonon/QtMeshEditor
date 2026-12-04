// Slice A (#632): per-face shading modes + vertex split / merge.
#include <gtest/gtest.h>
#include <set>

#include "VertexPaintTestFixtures.h"
#include "VertexShading.h"

using namespace VertexPaintFixtures;
using VertexShading::modeOf;

namespace {

/// Number of faces (other than `except`) that use vertex `v`.
int usersOf(const EditableSubMesh& s, unsigned v, size_t except)
{
    int n = 0;
    for (size_t f = 0; f < VertexShading::faceCount(s); ++f) {
        if (f == except) continue;
        for (unsigned c : VertexShading::faceCorners(s, f)) if (c == v) ++n;
    }
    return n;
}

bool sameMesh(const EditableSubMesh& a, const EditableSubMesh& b)
{
    if (a.vertices.size() != b.vertices.size() || a.faces.size() != b.faces.size()
        || a.triangles.size() != b.triangles.size())
        return false;
    for (size_t i = 0; i < a.vertices.size(); ++i)
        if (a.vertices[i].position != b.vertices[i].position || a.vertices[i].color != b.vertices[i].color) return false;
    for (size_t i = 0; i < a.faces.size(); ++i)
        if (a.faces[i].indices != b.faces[i].indices) return false;
    for (size_t i = 0; i < a.triangles.size(); ++i)
        for (int k = 0; k < 3; ++k)
            if (a.triangles[i].indices[k] != b.triangles[i].indices[k]) return false;
    return a.originalPositions.size() == b.originalPositions.size();
}

} // namespace

TEST(VertexShadingMode, DefaultsToSmoothWithNoMetadata)
{
    EditableSubMesh cube = quadCube();
    EXPECT_TRUE(cube.faceShading.empty());
    for (size_t f = 0; f < 6; ++f) EXPECT_EQ(modeOf(cube, f), FaceShadingMode::Smooth);
    EXPECT_EQ(modeOf(cube, 99), FaceShadingMode::Smooth); // out of range is Smooth, not UB
}

TEST(VertexShadingMode, FlatOnCubeFaceGivesItPrivateCorners)
{
    EditableSubMesh cube = quadCube();
    const auto r = VertexShading::setMode(cube, 0, FaceShadingMode::Flat);
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(r.changed);
    EXPECT_EQ(r.verticesSplit, 4);            // every corner was shared with two other faces
    EXPECT_EQ(cube.vertices.size(), 12u);
    for (unsigned v : VertexShading::faceCorners(cube, 0)) EXPECT_EQ(usersOf(cube, v, 0), 0);
    EXPECT_EQ(modeOf(cube, 0), FaceShadingMode::Flat);
    EXPECT_EQ(modeOf(cube, 1), FaceShadingMode::Smooth);
}

TEST(VertexShadingMode, TrianglesStayInSyncWithFaces)
{
    EditableSubMesh cube = quadCube();
    VertexShading::setMode(cube, 2, FaceShadingMode::Flat);
    ASSERT_EQ(cube.triangles.size(), 12u);
    // The fan mirror must reference the rebound (split) vertices.
    const auto corners = VertexShading::faceCorners(cube, 2);
    EXPECT_EQ(cube.triangles[4].indices[0], corners[0]);
    EXPECT_EQ(cube.triangles[4].indices[1], corners[1]);
    EXPECT_EQ(cube.triangles[5].indices[2], corners[3]);
}

TEST(VertexShadingMode, PaintingAFlatFaceDoesNotBleedIntoNeighbours)
{
    EditableSubMesh cube = quadCube();
    VertexShading::setMode(cube, 0, FaceShadingMode::Flat);
    VertexShading::setFaceColour(cube, 0, Ogre::ColourValue(1, 0, 0, 1));
    for (unsigned v : VertexShading::faceCorners(cube, 0)) EXPECT_EQ(cube.vertices[v].color, Ogre::ColourValue(1, 0, 0, 1));
    for (size_t f = 1; f < 6; ++f)
        for (unsigned v : VertexShading::faceCorners(cube, f))
            EXPECT_EQ(cube.vertices[v].color, Ogre::ColourValue::White) << "face " << f;
}

TEST(VertexShadingMode, SmoothFlatSmoothRoundTripIsIdentical)
{
    const EditableSubMesh original = quadCube();
    EditableSubMesh cube = original;
    VertexShading::setMode(cube, 3, FaceShadingMode::Flat);
    const auto back = VertexShading::setMode(cube, 3, FaceShadingMode::Smooth);
    ASSERT_TRUE(back.ok);
    EXPECT_EQ(back.verticesMerged, 4);
    EXPECT_TRUE(sameMesh(original, cube));
    EXPECT_TRUE(cube.splitOrigin.empty());
}

TEST(VertexShadingMode, BulkRoundTripOnAllFacesIsIdentical)
{
    const EditableSubMesh original = quadCube();
    EditableSubMesh cube = original;
    const std::vector<size_t> all{0, 1, 2, 3, 4, 5};
    const auto r = VertexShading::setModes(cube, all, FaceShadingMode::Flat);
    EXPECT_EQ(cube.vertices.size(), 24u); // 6 faces x 4 private corners
    EXPECT_GE(r.verticesSplit, 16);
    VertexShading::setModes(cube, all, FaceShadingMode::Smooth);
    EXPECT_TRUE(sameMesh(original, cube));
}

TEST(VertexShadingMode, PaintedFlatFaceStaysSplitWhenColoursDisagree)
{
    EditableSubMesh cube = quadCube();
    VertexShading::setMode(cube, 0, FaceShadingMode::Flat);
    VertexShading::setFaceColour(cube, 0, Ogre::ColourValue(0, 1, 0, 1));
    const auto r = VertexShading::setMode(cube, 0, FaceShadingMode::Smooth);
    EXPECT_EQ(r.verticesMerged, 0);                       // merging would repaint the neighbours
    EXPECT_EQ(cube.vertices.size(), 12u);
    EXPECT_EQ(VertexShading::faceColour(cube, 0), Ogre::ColourValue(0, 1, 0, 1)); // user's paint survives
}

TEST(VertexShadingMode, MergeIsBlockedWhileAnotherFlatFaceStillOwnsTheSource)
{
    EditableSubMesh cube = quadCube();
    // Face 0 flat (corners split), then face 2 flat: it claims the ORIGINAL shared vertices it still holds.
    VertexShading::setMode(cube, 0, FaceShadingMode::Flat);
    VertexShading::setMode(cube, 2, FaceShadingMode::Flat);
    VertexShading::setMode(cube, 0, FaceShadingMode::Smooth);
    // Face 0 may merge only into sources no flat face uses; face 2's corners are private duplicates now,
    // so the originals are free -> everything merges back for face 0.
    for (unsigned v : VertexShading::faceCorners(cube, 2)) EXPECT_EQ(usersOf(cube, v, 2), 0);
    EXPECT_EQ(modeOf(cube, 2), FaceShadingMode::Flat);
    EXPECT_EQ(modeOf(cube, 0), FaceShadingMode::Smooth);
}

TEST(VertexShadingMode, DoesNotWeldLegitimateIdenticalTwins)
{
    // An unwelded import: two triangles with their own (identical-position) vertices.
    EditableSubMesh s;
    for (int i = 0; i < 6; ++i) s.vertices.push_back(vert(static_cast<float>(i % 3), static_cast<float>(i / 3), 0));
    s.triangles.push_back({{0, 1, 2}});
    s.triangles.push_back({{3, 4, 5}});
    const EditableSubMesh original = s;
    VertexShading::setMode(s, 0, FaceShadingMode::Flat);   // nothing is shared: no split
    EXPECT_EQ(s.vertices.size(), 6u);
    VertexShading::setMode(s, 0, FaceShadingMode::Smooth);  // and no merge into the twins
    EXPECT_EQ(s.vertices.size(), 6u);
    EXPECT_TRUE(sameMesh(original, s));
}

TEST(VertexShadingMode, PlaneAllFlatHasNoNeighbourBleed)
{
    EditableSubMesh p = plane(3);
    std::vector<size_t> all;
    for (size_t f = 0; f < p.triangles.size(); ++f) all.push_back(f);
    VertexShading::setModes(p, all, FaceShadingMode::Flat);
    EXPECT_EQ(p.vertices.size(), p.triangles.size() * 3); // every triangle owns its 3 vertices
    VertexShading::setFaceColour(p, 5, Ogre::ColourValue(0, 0, 1, 1));
    for (size_t f = 0; f < p.triangles.size(); ++f) {
        const Ogre::ColourValue want = (f == 5) ? Ogre::ColourValue(0, 0, 1, 1) : Ogre::ColourValue::White;
        EXPECT_EQ(VertexShading::faceColour(p, f), want) << f;
    }
}

TEST(VertexShadingMode, TexturedAndTexturedSmoothFollowTheirFlatness)
{
    EditableSubMesh cube = quadCube();
    EXPECT_TRUE(VertexShading::isFlatLike(FaceShadingMode::Textured));
    EXPECT_FALSE(VertexShading::isFlatLike(FaceShadingMode::TexturedSmooth));
    EXPECT_EQ(VertexShading::setMode(cube, 1, FaceShadingMode::Textured).verticesSplit, 4);
    const size_t n = cube.vertices.size();
    EXPECT_EQ(VertexShading::setMode(cube, 4, FaceShadingMode::TexturedSmooth).verticesSplit, 0);
    EXPECT_EQ(cube.vertices.size(), n);
    // Flat <-> Textured keeps the face split.
    EXPECT_EQ(VertexShading::setMode(cube, 1, FaceShadingMode::Flat).verticesSplit, 0);
    EXPECT_EQ(modeOf(cube, 1), FaceShadingMode::Flat);
}

TEST(VertexShadingMode, OutOfRangeFailsWithoutTouchingTheMesh)
{
    EditableSubMesh cube = quadCube();
    const EditableSubMesh original = cube;
    const auto r = VertexShading::setModes(cube, {0, 99}, FaceShadingMode::Flat);
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.error.empty());
    EXPECT_TRUE(sameMesh(original, cube));
    EXPECT_TRUE(cube.faceShading.empty());
}

TEST(VertexShadingMode, NoOpChangesNothing)
{
    EditableSubMesh cube = quadCube();
    const auto r = VertexShading::setMode(cube, 0, FaceShadingMode::Smooth);
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.changed);
    EXPECT_TRUE(cube.faceShading.empty()); // still "no metadata"
}

TEST(VertexShadingMode, MergeKeepsSeamsPinsAndOriginalPositionsConsistent)
{
    EditableSubMesh cube = quadCube();
    cube.pinnedVertices.insert(7);
    cube.seamEdges.insert((uint64_t(6) << 32) | 7u);
    VertexShading::setMode(cube, 0, FaceShadingMode::Flat);
    EXPECT_EQ(cube.originalPositions.size(), cube.vertices.size());
    VertexShading::setMode(cube, 0, FaceShadingMode::Smooth);
    EXPECT_EQ(cube.originalPositions.size(), cube.vertices.size());
    EXPECT_TRUE(cube.pinnedVertices.count(7));
    EXPECT_TRUE(cube.seamEdges.count((uint64_t(6) << 32) | 7u));
}

TEST(VertexShadingMode, FlattenFaceReplacesCornersByTheirMean)
{
    EditableSubMesh p = plane(1);
    p.vertices[0].color = Ogre::ColourValue(1, 0, 0, 1);
    p.vertices[1].color = Ogre::ColourValue(0, 0, 1, 1);
    VertexShading::flattenFace(p, 0);
    const Ogre::ColourValue c = VertexShading::faceColour(p, 0);
    for (unsigned v : VertexShading::faceCorners(p, 0)) EXPECT_EQ(p.vertices[v].color, c);
}

TEST(VertexShadingMode, SummaryCountsEveryMode)
{
    EditableSubMesh cube = quadCube();
    VertexShading::setMode(cube, 0, FaceShadingMode::Flat);
    VertexShading::setMode(cube, 1, FaceShadingMode::Textured);
    VertexShading::setMode(cube, 2, FaceShadingMode::TexturedSmooth);
    const auto s = VertexShading::summarize(cube);
    EXPECT_EQ(s.flat, 1);
    EXPECT_EQ(s.textured, 1);
    EXPECT_EQ(s.texturedSmooth, 1);
    EXPECT_EQ(s.smooth, 3);
    EXPECT_EQ(s.total, 6);
}

TEST(VertexShadingMode, ModeIdsRoundTripAndAcceptPs1Letters)
{
    for (auto m : {FaceShadingMode::Smooth, FaceShadingMode::Flat, FaceShadingMode::Textured, FaceShadingMode::TexturedSmooth}) {
        FaceShadingMode out;
        ASSERT_TRUE(VertexShading::modeFromId(VertexShading::modeId(m), &out));
        EXPECT_EQ(out, m);
    }
    FaceShadingMode out;
    EXPECT_TRUE(VertexShading::modeFromId("G", &out)); EXPECT_EQ(out, FaceShadingMode::Smooth);
    EXPECT_TRUE(VertexShading::modeFromId("F", &out)); EXPECT_EQ(out, FaceShadingMode::Flat);
    EXPECT_TRUE(VertexShading::modeFromId("D", &out)); EXPECT_EQ(out, FaceShadingMode::Textured);
    EXPECT_TRUE(VertexShading::modeFromId("H", &out)); EXPECT_EQ(out, FaceShadingMode::TexturedSmooth);
    EXPECT_TRUE(VertexShading::modeFromId("textured_smooth", &out));
    EXPECT_FALSE(VertexShading::modeFromId("bogus", &out));
}

TEST(VertexShadingMode, RunLengthCodecRoundTrips)
{
    std::vector<uint8_t> modes(1000, 0);
    for (size_t i = 100; i < 400; ++i) modes[i] = 1;
    modes[900] = 3;
    modes[901] = 2;
    const QString text = VertexShading::encodeModes(modes);
    EXPECT_LT(text.size(), 60); // runs, not 1000 bytes
    std::vector<uint8_t> back;
    ASSERT_TRUE(VertexShading::decodeModes(text, &back));
    EXPECT_EQ(back, modes);
}

TEST(VertexShadingMode, CodecHandlesLongRunsAndRejectsGarbage)
{
    std::vector<uint8_t> modes(1000, 1); // longer than one 255 run
    std::vector<uint8_t> back;
    ASSERT_TRUE(VertexShading::decodeModes(VertexShading::encodeModes(modes), &back));
    EXPECT_EQ(back, modes);
    EXPECT_FALSE(VertexShading::decodeModes("AQ==", &back));      // odd byte count
    EXPECT_FALSE(VertexShading::decodeModes("BwE=", &back));       // mode 7 is not a mode
    EXPECT_TRUE(VertexShading::decodeModes("", &back));
    EXPECT_TRUE(back.empty());
}

TEST(VertexShadingMode, NormalizeSizePadsAndTruncates)
{
    EditableSubMesh cube = quadCube();
    cube.faceShading = {1, 1};
    VertexShading::normalizeSize(cube);
    EXPECT_EQ(cube.faceShading.size(), 6u);
    EXPECT_EQ(modeOf(cube, 5), FaceShadingMode::Smooth);
    cube.faceShading.assign(20, 1);
    VertexShading::normalizeSize(cube);
    EXPECT_EQ(cube.faceShading.size(), 6u);
}

TEST(VertexShadingMode, SeparateFromRestKeepsTheRegionWeldedAndSplitsTheBoundary)
{
    EditableSubMesh p = plane(2); // 8 triangles, interior vertex shared by many
    std::vector<size_t> group{0, 1, 2, 3}; // the lower-left 2x1 strip of cells
    const size_t before = p.vertices.size();
    const int made = VertexShading::separateFromRest(p, group);
    EXPECT_GT(made, 0);
    EXPECT_EQ(p.vertices.size(), before + static_cast<size_t>(made));
    // Faces of the group may still share vertices with each other (cell 0's two triangles).
    std::set<unsigned> inGroup, rest;
    for (size_t f = 0; f < p.triangles.size(); ++f)
        for (unsigned c : VertexShading::faceCorners(p, f)) (f < 4 ? inGroup : rest).insert(c);
    for (unsigned v : inGroup) EXPECT_EQ(rest.count(v), 0u);
    bool shared = false;
    for (size_t a = 0; a < 4 && !shared; ++a)
        for (size_t b = a + 1; b < 4; ++b)
            for (unsigned va : VertexShading::faceCorners(p, a))
                for (unsigned vb : VertexShading::faceCorners(p, b)) shared |= (va == vb);
    EXPECT_TRUE(shared);
}
