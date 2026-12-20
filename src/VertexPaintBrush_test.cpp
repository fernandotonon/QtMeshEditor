// Slices B/C/D + eyedropper (#633 #634 #635 #636): brush, stroke override, channels,
// symmetry, gradient/stamp sources, fills, islands, eyedropper.
#include <gtest/gtest.h>

#include "BrushEngine.h"
#include "GradientRamp.h"
#include "VertexPaintOps.h"
#include "VertexPaintTestFixtures.h"
#include "VertexShading.h"

using namespace VertexPaintFixtures;
using namespace VertexPaint;
using VertexShading::modeOf;

namespace {

BrushParams brushAt(const Ogre::Vector3& c, float r = 0.4f)
{
    BrushParams p;
    p.center = c;
    p.radius = r;
    p.colour = Ogre::ColourValue(1, 0, 0, 1);
    p.strength = 1.0f;
    p.falloff = 0.0f;
    return p;
}

std::vector<EditableSubMesh> one(EditableSubMesh s) { return {std::move(s)}; }

} // namespace

// ---- regression: all-smooth + inherit == the legacy brush -----------------

TEST(VertexPaintBrush, AllSmoothInheritMatchesLegacyArithmetic)
{
    auto subs = one(plane(4));
    auto legacy = subs;
    const BrushParams p = brushAt({2, 0, 2}, 1.5f);
    applyBrush(subs, p);
    // Re-derive what the legacy applyVertexColorBrush computes.
    const float exp = 1.0f + p.falloff * 5.0f;
    for (auto& v : legacy[0].vertices) {
        const float d = v.position.distance(p.center);
        if (d > p.radius) continue;
        const float a = p.strength * std::pow(std::max(0.0f, 1.0f - d / p.radius), exp);
        v.color.r += (p.colour.r - v.color.r) * a;
        v.color.g += (p.colour.g - v.color.g) * a;
        v.color.b += (p.colour.b - v.color.b) * a;
        v.color.a += (p.colour.a - v.color.a) * a;
    }
    for (size_t i = 0; i < subs[0].vertices.size(); ++i) {
        EXPECT_NEAR(subs[0].vertices[i].color.r, legacy[0].vertices[i].color.r, 1e-6f);
        EXPECT_NEAR(subs[0].vertices[i].color.g, legacy[0].vertices[i].color.g, 1e-6f);
    }
    EXPECT_TRUE(subs[0].faceShading.empty());
}

TEST(VertexPaintBrush, OutsideRadiusIsUntouchedAndZeroStrengthIsNoOp)
{
    auto subs = one(plane(4));
    BrushParams p = brushAt({0, 0, 0}, 0.5f);
    EXPECT_TRUE(applyBrush(subs, p).changed);
    EXPECT_EQ(subs[0].vertices[24].color, Ogre::ColourValue::White);
    p.strength = 0.0f;
    EXPECT_FALSE(applyBrush(subs, p).changed);
    p.strength = 1.0f;
    p.pressure = 0.0f; // pen lifted
    EXPECT_FALSE(applyBrush(subs, p).changed);
}

// ---- Slice B: stroke override + inherit ------------------------------------

TEST(VertexPaintBrush, InheritPaintsAFlatFaceAsOneColourAndSmoothPerCorner)
{
    auto subs = one(quadCube());
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Flat);
    // Brush centred on the flat face's corner, covering part of it only.
    BrushParams p = brushAt({-0.5f, -0.5f, -0.5f}, 0.3f);
    p.strength = 0.5f;
    applyBrush(subs, p);
    const auto c = VertexShading::faceCorners(subs[0], 0);
    for (unsigned v : c) EXPECT_EQ(subs[0].vertices[v].color, subs[0].vertices[c[0]].color); // one colour
    EXPECT_NE(subs[0].vertices[c[0]].color, Ogre::ColourValue::White);
    // A smooth neighbour touched by the same dab got per-corner (differing) colours.
    bool differs = false;
    const auto n = VertexShading::faceCorners(subs[0], 2);
    for (unsigned v : n) differs |= (subs[0].vertices[v].color != subs[0].vertices[n[0]].color);
    EXPECT_TRUE(differs);
}

TEST(VertexPaintBrush, PaintAsFlatConvertsTouchedFacesAndWritesTheBrushColour)
{
    auto subs = one(quadCube());
    BrushParams p = brushAt({0, 0, -0.5f}, 0.2f); // middle of face 0 (z = -0.5 side)
    p.shading = StrokeShading::Flat;
    p.strength = 1.0f;
    const StrokeResult r = applyBrush(subs, p);
    EXPECT_TRUE(r.changed);
    EXPECT_TRUE(r.topologyChanged);
    const auto& s = subs[0];
    ASSERT_EQ(VertexShading::faceCount(s), 6u);
    int flat = 0;
    for (size_t f = 0; f < 6; ++f) flat += VertexShading::isFlatLike(modeOf(s, f));
    EXPECT_GE(flat, 1);
    // The face under the brush now carries exactly the brush colour.
    bool found = false;
    for (size_t f = 0; f < 6; ++f)
        if (modeOf(s, f) == FaceShadingMode::Flat && VertexShading::faceColour(s, f) == Ogre::ColourValue(1, 0, 0, 1)) found = true;
    EXPECT_TRUE(found);
}

TEST(VertexPaintBrush, PaintAsSmoothConvertsTouchedFlatFacesBack)
{
    auto subs = one(quadCube());
    std::vector<size_t> all{0, 1, 2, 3, 4, 5};
    VertexShading::setModes(subs[0], all, FaceShadingMode::Flat);
    BrushParams p = brushAt({0, 0, 0}, 5.0f); // covers everything
    p.shading = StrokeShading::Smooth;
    p.strength = 0.5f;
    const StrokeResult r = applyBrush(subs, p);
    EXPECT_TRUE(r.changed);
    for (size_t f = 0; f < 6; ++f) EXPECT_EQ(modeOf(subs[0], f), FaceShadingMode::Smooth) << f;
}

TEST(VertexPaintBrush, StrokeOverrideNeverDropsTheTextureBit)
{
    auto subs = one(quadCube());
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Textured);
    BrushParams p = brushAt({0, 0, 0}, 5.0f);
    p.shading = StrokeShading::Flat; // already flat-like: Textured must stay Textured
    applyBrush(subs, p);
    EXPECT_EQ(modeOf(subs[0], 0), FaceShadingMode::Textured);
}

// ---- Slice C: channels, pressure, symmetry, gradient, stamp ---------------

TEST(VertexPaintBrush, ChannelRestrictionWritesOnlyThatChannel)
{
    auto subs = one(plane(2));
    BrushParams p = brushAt({1, 0, 1}, 3.0f);
    p.colour = Ogre::ColourValue(0.2f, 0.4f, 0.6f, 0.25f);
    p.channels = ChA;
    applyBrush(subs, p);
    for (const auto& v : subs[0].vertices) {
        EXPECT_EQ(v.color.r, 1.0f); EXPECT_EQ(v.color.g, 1.0f); EXPECT_EQ(v.color.b, 1.0f);
        EXPECT_LT(v.color.a, 1.0f);
    }
    uint8_t m = 0;
    ASSERT_TRUE(channelsFromId("colour", &m)); EXPECT_EQ(m, ChColour);
    ASSERT_TRUE(channelsFromId("alpha", &m)); EXPECT_EQ(m, ChA);
    ASSERT_TRUE(channelsFromId("g", &m)); EXPECT_EQ(m, ChG);
    EXPECT_FALSE(channelsFromId("nope", &m));
}

TEST(VertexPaintBrush, ChannelRestrictionOnAFlatFaceKeepsTheOtherChannelsPerCorner)
{
    auto subs = one(plane(1));
    subs[0].vertices[0].color.g = 0.1f;
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Flat);
    BrushParams p = brushAt({0.5f, 0, 0.5f}, 3.0f);
    p.colour = Ogre::ColourValue(0, 0, 0, 1);
    p.channels = ChR;
    applyBrush(subs, p);
    const auto c = VertexShading::faceCorners(subs[0], 0);
    for (unsigned v : c) {
        EXPECT_FLOAT_EQ(subs[0].vertices[v].color.r, subs[0].vertices[c[0]].color.r); // one red for the face
        EXPECT_LT(subs[0].vertices[v].color.r, 0.2f);                                  // and it moved toward 0
    }
    EXPECT_FLOAT_EQ(subs[0].vertices[0].color.g, 0.1f); // green untouched (still per-corner)
}

TEST(VertexPaintBrush, PressureScalesStrengthAndRadius)
{
    auto a = one(plane(4)), b = one(plane(4));
    BrushParams p = brushAt({2, 0, 2}, 1.5f);
    p.colour = Ogre::ColourValue(1, 0, 0, 1);
    p.strength = 1.0f;
    p.falloff = 0.0f;
    applyBrush(a, p);
    p.pressure = 0.5f;
    applyBrush(b, p);
    // Centre vertex: full pressure paints it fully (g -> 0); half pressure halves the strength (g -> 0.5).
    EXPECT_NEAR(a[0].vertices[12].color.g, 0.0f, 1e-5f);
    EXPECT_NEAR(b[0].vertices[12].color.g, 0.5f, 1e-5f);
    // A vertex 1.0 away is inside the full-pressure radius (1.5) but outside the halved one (0.75).
    EXPECT_LT(a[0].vertices[13].color.g, 1.0f);
    EXPECT_EQ(b[0].vertices[13].color.g, 1.0f);
}

TEST(VertexPaintBrush, SymmetryMirrorsAcrossEveryEnabledAxisSubset)
{
    const BrushParams p = brushAt({1, 2, 3});
    EXPECT_EQ(mirroredDabs(p, {0, 0, 0}, 1).size(), 1u);
    EXPECT_EQ(mirroredDabs(p, {0, 0, 0}, 3).size(), 3u);
    EXPECT_EQ(mirroredDabs(p, {0, 0, 0}, 7).size(), 7u);
    EXPECT_EQ(mirroredDabs(p, {0, 0, 0}, 0).size(), 0u);
    const auto x = mirroredDabs(p, {0.5f, 0, 0}, 1)[0];
    EXPECT_FLOAT_EQ(x.center.x, 0.0f);   // reflected about the pivot, not about 0
    EXPECT_FLOAT_EQ(x.center.y, 2.0f);
    EXPECT_FLOAT_EQ(x.normal.x, -p.normal.x);
}

TEST(VertexPaintBrush, SymmetricStrokePaintsBothSides)
{
    auto subs = one(plane(4));
    BrushParams p = brushAt({0, 0, 2}, 0.5f);
    applyBrushSymmetric(subs, p, {2, 0, 2}, 1); // X mirror about x = 2
    EXPECT_LT(subs[0].vertices[2 * 5 + 0].color.g, 1.0f);
    EXPECT_LT(subs[0].vertices[2 * 5 + 4].color.g, 1.0f);
    EXPECT_EQ(subs[0].vertices[2 * 5 + 2].color.g, 1.0f);
}

TEST(VertexPaintBrush, GradientColourSourceVariesAcrossTheFootprint)
{
    auto subs = one(plane(4));
    GradientRamp::Ramp ramp = GradientRamp::fromFgBg({1, 0, 0, 1}, {0, 0, 1, 1});
    BrushParams p = brushAt({2, 0, 2}, 2.0f);
    p.normal = Ogre::Vector3::UNIT_Y;
    p.useColourSource = true;
    p.colourSource.source = BrushEngine::ColorSource::Gradient;
    p.colourSource.ramp = &ramp;
    p.colourSource.mode = BrushEngine::GradientMode::Radial;
    applyBrush(subs, p);
    const auto& centre = subs[0].vertices[12].color;   // t = 0 -> red
    const auto& edge = subs[0].vertices[12 + 2].color; // 2 away -> t = 1 -> blue-ish (weight 0 at the rim)
    EXPECT_GT(centre.r, 0.9f);
    EXPECT_LT(centre.b, 0.1f);
    const auto& mid = subs[0].vertices[12 + 1].color;  // halfway
    EXPECT_LT(mid.r, centre.r + 1e-3f);
    EXPECT_GT(mid.b, centre.b);
    (void)edge;
}

TEST(VertexPaintBrush, StampAlphaModulatesTheWeight)
{
    BrushFootprint::ImageRgba stamp;
    stamp.width = stamp.height = 2;
    // Alpha 0 falls back to luminance in sampleStampAlpha (grayscale stamps), so "nothing" is black + alpha 0.
    stamp.pixels.assign(16, 0);
    auto subs = one(plane(2));
    BrushParams p = brushAt({1, 0, 1}, 3.0f);
    p.stamp = &stamp;
    EXPECT_FALSE(applyBrush(subs, p).changed);
    stamp.pixels.assign(16, 255); // opaque white
    EXPECT_TRUE(applyBrush(subs, p).changed);
}

// ---- Slice D: fills --------------------------------------------------------

TEST(VertexPaintFill, FlatFaceTakesOneColourSmoothNeighboursKeepTheirs)
{
    auto subs = one(quadCube());
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Flat);
    const auto r = fillFacesSolid(subs, {{0, 0}}, Ogre::ColourValue(0, 1, 0, 1));
    EXPECT_EQ(r.facesFilled, 1);
    EXPECT_FALSE(r.topologyChanged); // already private
    EXPECT_EQ(VertexShading::faceColour(subs[0], 0), Ogre::ColourValue(0, 1, 0, 1));
    for (size_t f = 1; f < 6; ++f) EXPECT_EQ(VertexShading::faceColour(subs[0], f), Ogre::ColourValue::White);
}

TEST(VertexPaintFill, SmoothFaceFillSplitsSoNeighboursKeepTheirColour)
{
    auto subs = one(quadCube());
    const auto r = fillFacesSolid(subs, {{0, 1}}, Ogre::ColourValue(0, 0, 1, 1));
    EXPECT_TRUE(r.topologyChanged);
    EXPECT_EQ(VertexShading::faceColour(subs[0], 1), Ogre::ColourValue(0, 0, 1, 1));
    for (size_t f = 0; f < 6; ++f)
        if (f != 1) EXPECT_EQ(VertexShading::faceColour(subs[0], f), Ogre::ColourValue::White) << f;
    EXPECT_EQ(modeOf(subs[0], 1), FaceShadingMode::Smooth); // a fill does not change the mode
}

TEST(VertexPaintFill, RegionFillKeepsTheRegionWeldedInternally)
{
    auto subs = one(plane(2));
    const size_t before = subs[0].vertices.size();
    fillFacesSolid(subs, {{0, 0}, {0, 1}, {0, 2}, {0, 3}}, Ogre::ColourValue(1, 1, 0, 1));
    // Only boundary vertices were duplicated, not one set per face.
    EXPECT_LT(subs[0].vertices.size(), before + 4 * 3);
}

TEST(VertexPaintFill, MixedModeSelectionColoursEachAccordingToItsMode)
{
    auto subs = one(quadCube());
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Flat);
    fillFacesSolid(subs, {{0, 0}, {0, 1}}, Ogre::ColourValue(0.5f, 0.5f, 0, 1));
    EXPECT_EQ(VertexShading::faceColour(subs[0], 0), Ogre::ColourValue(0.5f, 0.5f, 0, 1));
    EXPECT_EQ(VertexShading::faceColour(subs[0], 1), Ogre::ColourValue(0.5f, 0.5f, 0, 1));
    EXPECT_EQ(VertexShading::faceColour(subs[0], 2), Ogre::ColourValue::White);
}

TEST(VertexPaintFill, RandomPaletteIsReproducibleAndSeedSensitive)
{
    const std::vector<Ogre::ColourValue> pal{Ogre::ColourValue(1, 0, 0, 1), Ogre::ColourValue(0, 1, 0, 1),
                                             Ogre::ColourValue(0, 0, 1, 1), Ogre::ColourValue(1, 1, 0, 1)};
    const auto faces = allFaces(one(plane(3)));
    auto a = one(plane(3)), b = one(plane(3)), c = one(plane(3));
    fillFacesRandomPalette(a, faces, pal, 42);
    fillFacesRandomPalette(b, faces, pal, 42);
    fillFacesRandomPalette(c, faces, pal, 43);
    bool diff = false;
    ASSERT_EQ(a[0].vertices.size(), b[0].vertices.size());
    for (size_t i = 0; i < a[0].vertices.size(); ++i) EXPECT_EQ(a[0].vertices[i].color, b[0].vertices[i].color);
    ASSERT_EQ(a[0].vertices.size(), c[0].vertices.size());
    for (size_t i = 0; i < a[0].vertices.size(); ++i) diff |= (a[0].vertices[i].color != c[0].vertices[i].color);
    EXPECT_TRUE(diff);
    EXPECT_EQ(fillFacesRandomPalette(a, faces, {}, 1).facesFilled, 0);
}

TEST(VertexPaintFill, GradientRampsAcrossTheSelection)
{
    auto subs = one(plane(4));
    std::vector<size_t> all;
    for (size_t f = 0; f < subs[0].triangles.size(); ++f) all.push_back(f);
    std::vector<FaceRef> faces;
    for (size_t f : all) faces.push_back({0, f});
    VertexShading::setModes(subs[0], all, FaceShadingMode::Flat);
    const GradientRamp::Ramp ramp = GradientRamp::fromFgBg({1, 0, 0, 1}, {0, 0, 1, 1});
    fillFacesGradient(subs, faces, ramp, {0, 0, 0}, GradientShape::Linear);
    float nearR = 0, farR = 0, nearD = 1e9f, farD = 0;
    for (size_t f = 0; f < subs[0].triangles.size(); ++f) {
        const float d = faceCentroid(subs[0], f).length();
        const float r = VertexShading::faceColour(subs[0], f).r;
        if (d < nearD) { nearD = d; nearR = r; }
        if (d > farD) { farD = d; farR = r; }
    }
    EXPECT_GT(nearR, 0.8f);
    EXPECT_LT(farR, 0.2f);
}

TEST(VertexPaintFill, IslandStopsAtShadingMaterialAndSharpBoundaries)
{
    // Two coplanar cells; make cell 1 flat -> an island from cell 0 stops there.
    auto subs = one(plane(2));
    VertexShading::setModes(subs[0], {4, 5, 6, 7}, FaceShadingMode::Flat);
    IslandOptions opt;
    opt.stopAtShadingBoundary = true;
    const auto stopped = selectIsland(subs, {0, 0}, opt);
    EXPECT_EQ(stopped.size(), 4u);
    opt.stopAtShadingBoundary = false;
    EXPECT_EQ(selectIsland(subs, {0, 0}, opt).size(), 8u);

    // Sharp edge: a cube's faces are 90 degrees apart.
    auto cube = one(quadCube());
    IslandOptions sharp;
    sharp.stopAtSharpEdge = true;
    sharp.sharpAngleDeg = 30.0f;
    EXPECT_EQ(selectIsland(cube, {0, 0}, sharp).size(), 1u);
    sharp.sharpAngleDeg = 100.0f;
    EXPECT_EQ(selectIsland(cube, {0, 0}, sharp).size(), 6u);

    // Material boundary across submeshes.
    std::vector<EditableSubMesh> two{plane(1), plane(1)};
    two[1].materialName = "Other";
    for (auto& v : two[1].vertices) v.position.x += 1.0f; // adjacent: shares the x = 1 edge
    IslandOptions mat;
    mat.stopAtMaterialBoundary = true;
    EXPECT_EQ(selectIsland(two, {0, 0}, mat).size(), 2u);
    mat.stopAtMaterialBoundary = false;
    EXPECT_EQ(selectIsland(two, {0, 0}, mat).size(), 4u);
}

TEST(VertexPaintFill, IslandIgnoresSplitVerticesAndUvSeams)
{
    auto subs = one(quadCube());
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Smooth);
    VertexShading::setModes(subs[0], {0, 1, 2, 3, 4, 5}, FaceShadingMode::Flat); // all private vertices
    IslandOptions opt; // shading boundary does not apply: every face is flat
    EXPECT_EQ(selectIsland(subs, {0, 0}, opt).size(), 6u); // welded by position, not by index
}

TEST(VertexPaintFill, ByMaterialCollectsEverySubmeshWithThatMaterial)
{
    std::vector<EditableSubMesh> subs{plane(1), plane(1), plane(1)};
    subs[1].materialName = "B";
    EXPECT_EQ(facesByMaterial(subs, 0).size(), 4u);
    EXPECT_EQ(facesByMaterial(subs, 1).size(), 2u);
    EXPECT_TRUE(facesByMaterial(subs, 9).empty());
}

// ---- eyedropper -----------------------------------------------------------

TEST(VertexPaintEyedropper, FlatFaceReturnsItsSingleColour)
{
    auto subs = one(quadCube());
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Flat);
    VertexShading::setFaceColour(subs[0], 0, Ogre::ColourValue(0.2f, 0.4f, 0.6f, 1));
    const Sample s = sampleFace(subs, {0, 0}, {0, 0, 0});
    ASSERT_TRUE(s.ok);
    EXPECT_EQ(s.mode, FaceShadingMode::Flat);
    EXPECT_EQ(s.colour, Ogre::ColourValue(0.2f, 0.4f, 0.6f, 1));
}

TEST(VertexPaintEyedropper, SmoothFaceBlendsCornersAtThePoint)
{
    auto subs = one(plane(1)); // triangle 0 = (0,0) (0,1) (1,1) in xz
    subs[0].vertices[0].color = Ogre::ColourValue(1, 0, 0, 1);
    subs[0].vertices[2].color = Ogre::ColourValue(0, 1, 0, 1);
    subs[0].vertices[3].color = Ogre::ColourValue(0, 0, 1, 1);
    const unsigned a = subs[0].triangles[0].indices[0], b = subs[0].triangles[0].indices[1], c = subs[0].triangles[0].indices[2];
    const Sample atA = sampleFace(subs, {0, 0}, subs[0].vertices[a].position);
    EXPECT_NEAR(atA.colour.r, subs[0].vertices[a].color.r, 1e-4f);
    const Ogre::Vector3 mid = (subs[0].vertices[a].position + subs[0].vertices[b].position + subs[0].vertices[c].position) / 3.0f;
    const Sample m = sampleFace(subs, {0, 0}, mid);
    const Ogre::ColourValue expect = (subs[0].vertices[a].color + subs[0].vertices[b].color + subs[0].vertices[c].color) * (1.0f / 3.0f);
    EXPECT_NEAR(m.colour.r, expect.r, 1e-3f);
    EXPECT_NEAR(m.colour.g, expect.g, 1e-3f);
    EXPECT_NEAR(m.colour.b, expect.b, 1e-3f);
    const Sample bary = sampleFaceBarycentric(subs, {0, 0}, 1, 1, 1);
    EXPECT_NEAR(bary.colour.r, expect.r, 1e-5f);
    EXPECT_FALSE(sampleFaceBarycentric(subs, {0, 0}, 0, 0, 0).ok);
}

TEST(VertexPaintEyedropper, NearestCornerIgnoresMode)
{
    auto subs = one(quadCube());
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Flat);
    subs[0].vertices[VertexShading::faceCorners(subs[0], 0)[0]].color = Ogre::ColourValue(1, 0, 0, 1);
    const Ogre::Vector3 p = subs[0].vertices[VertexShading::faceCorners(subs[0], 0)[0]].position;
    EXPECT_EQ(sampleNearestCorner(subs, {0, 0}, p).colour, Ogre::ColourValue(1, 0, 0, 1));
    EXPECT_FALSE(sampleFace(subs, {0, 99}, p).ok);
    EXPECT_FALSE(sampleFace(subs, {5, 0}, p).ok);
}

TEST(VertexPaintEyedropper, GlobalFaceIndexResolvesAcrossSubmeshes)
{
    std::vector<EditableSubMesh> subs{plane(1), plane(2)}; // 2 + 8 faces
    FaceRef r;
    ASSERT_TRUE(resolveGlobalFace(subs, 1, &r)); EXPECT_EQ(r.sub, 0u); EXPECT_EQ(r.face, 1u);
    ASSERT_TRUE(resolveGlobalFace(subs, 2, &r)); EXPECT_EQ(r.sub, 1u); EXPECT_EQ(r.face, 0u);
    ASSERT_TRUE(resolveGlobalFace(subs, 9, &r)); EXPECT_EQ(r.face, 7u);
    EXPECT_FALSE(resolveGlobalFace(subs, 10, &r));
    EXPECT_EQ(totalFaces(subs), 10u);
}
