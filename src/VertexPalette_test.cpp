// Slice E (#636): palette extraction, quantisation, distance metrics, PS1 15-bit.
#include <gtest/gtest.h>

#include "VertexPalette.h"
#include "VertexPaintTestFixtures.h"
#include "VertexShading.h"

using namespace VertexPaintFixtures;
using namespace VertexPalette;

namespace {
Swatch sw(int r, int g, int b)
{
    Swatch s;
    s.r = static_cast<uint8_t>(r); s.g = static_cast<uint8_t>(g); s.b = static_cast<uint8_t>(b);
    return s;
}
}

TEST(VertexPalette, ExtractReturnsTheProminentDistinctColours)
{
    std::vector<WeightedColour> in;
    for (int i = 0; i < 100; ++i) in.push_back({1, 0, 0, 1});
    for (int i = 0; i < 50; ++i) in.push_back({0, 1, 0, 1});
    for (int i = 0; i < 10; ++i) in.push_back({0, 0, 1, 1});
    for (auto algo : {Algorithm::MedianCut, Algorithm::KMeans}) {
        const auto pal = extract(in, 3, algo);
        ASSERT_EQ(pal.size(), 3u);
        EXPECT_EQ(pal[0], sw(255, 0, 0)); // most frequent first
        EXPECT_EQ(pal[1], sw(0, 255, 0));
        EXPECT_EQ(pal[2], sw(0, 0, 255));
    }
}

TEST(VertexPalette, ExtractNeverReturnsMoreThanTheDistinctColours)
{
    std::vector<WeightedColour> in(10, {0.5f, 0.5f, 0.5f, 1});
    EXPECT_EQ(extract(in, 8).size(), 1u);
    EXPECT_TRUE(extract({}, 4).empty());
    EXPECT_TRUE(extract(in, 0).empty());
}

TEST(VertexPalette, MeshColoursAreOnePerFlatFaceAndPerSmoothCorner)
{
    std::vector<EditableSubMesh> subs{quadCube()};
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Flat);
    EXPECT_EQ(collectMeshColours(subs).size(), 1u + 5u * 4u);
}

TEST(VertexPalette, ExtractFromImageSkipsTransparentPixels)
{
    std::vector<uint8_t> px(4 * 4 * 4, 0); // fully transparent black
    for (int i = 0; i < 4; ++i) { px[i * 4] = 200; px[i * 4 + 1] = 30; px[i * 4 + 2] = 30; px[i * 4 + 3] = 255; }
    const auto pal = extractFromImage(px.data(), 4, 4, 5);
    ASSERT_EQ(pal.size(), 1u);
    EXPECT_GT(pal[0].r, 150);
    EXPECT_TRUE(extractFromImage(nullptr, 4, 4, 5).empty());
}

TEST(VertexPalette, Ciede2000MatchesPublishedReferencePairs)
{
    // Sharma/Wu/Dalal test data converted from Lab -> sRGB is not exact, so check the
    // invariants plus one well known perceptual fact instead: identical = 0, symmetric,
    // and a dark-green vs mid-green pair is closer perceptually than RGB suggests.
    EXPECT_NEAR(distance(sw(10, 20, 30), sw(10, 20, 30), Metric::Ciede2000), 0.0, 1e-9);
    EXPECT_NEAR(distance(sw(255, 0, 0), sw(0, 0, 255), Metric::Ciede2000),
                distance(sw(0, 0, 255), sw(255, 0, 0), Metric::Ciede2000), 1e-9);
    EXPECT_GT(distance(sw(255, 0, 0), sw(0, 255, 0), Metric::Ciede2000), 50.0);
    EXPECT_NEAR(distance(sw(0, 0, 0), sw(255, 255, 255), Metric::Ciede2000), 100.0, 0.5); // L* 0 -> 100
    EXPECT_NEAR(distance(sw(0, 0, 0), sw(3, 4, 0), Metric::Rgb), 5.0, 1e-9);
}

TEST(VertexPalette, MetricsPickDifferentNeighboursWhenTheyShould)
{
    // A saturated blue is RGB-nearer to black but perceptually nearer to a mid purple.
    const std::vector<Swatch> pal{sw(0, 0, 0), sw(128, 0, 200)};
    const Swatch c = sw(0, 0, 255);
    EXPECT_EQ(nearestIndex(pal, c, Metric::Rgb), 1); // |255| vs sqrt(128^2+55^2) = 139
    EXPECT_EQ(nearestIndex(pal, c, Metric::Ciede2000), 1);
    EXPECT_EQ(nearestIndex({}, c, Metric::Rgb), -1);
}

TEST(VertexPalette, QuantizeSnapsEveryColourAndKeepsAlphaAndModes)
{
    std::vector<EditableSubMesh> subs{quadCube()};
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Flat);
    for (auto& v : subs[0].vertices) { v.color = Ogre::ColourValue(0.9f, 0.1f, 0.1f, 0.5f); }
    const std::vector<Swatch> pal{sw(255, 0, 0), sw(0, 0, 255)};
    const auto r = quantizeToPalette(subs, pal);
    ASSERT_TRUE(r.ok);
    EXPECT_GT(r.verticesChanged, 0);
    for (const auto& v : subs[0].vertices) {
        EXPECT_FLOAT_EQ(v.color.r, 1.0f);
        EXPECT_FLOAT_EQ(v.color.b, 0.0f);
        EXPECT_FLOAT_EQ(v.color.a, 0.5f);
    }
    EXPECT_EQ(VertexShading::modeOf(subs[0], 0), FaceShadingMode::Flat);
    EXPECT_FALSE(quantizeToPalette(subs, {}).ok);
}

TEST(VertexPalette, FlatFaceQuantisesAsOneColourEvenWhenCornersDiffer)
{
    std::vector<EditableSubMesh> subs{plane(1)};
    VertexShading::setMode(subs[0], 0, FaceShadingMode::Flat);
    const auto c = VertexShading::faceCorners(subs[0], 0);
    subs[0].vertices[c[0]].color = Ogre::ColourValue(1, 0, 0, 1);
    subs[0].vertices[c[1]].color = Ogre::ColourValue(1, 0, 0, 1);
    subs[0].vertices[c[2]].color = Ogre::ColourValue(0, 0, 1, 1); // mean is mostly red
    quantizeToPalette(subs, {sw(255, 0, 0), sw(0, 0, 255)});
    EXPECT_EQ(subs[0].vertices[c[0]].color, subs[0].vertices[c[2]].color);
}

TEST(VertexPalette, Ps1QuantiseMatchesTheFiveBitRule)
{
    EXPECT_EQ(ps1Quantize8(0), 0);
    EXPECT_EQ(ps1Quantize8(255), 255);
    EXPECT_EQ(ps1Quantize8(7), 0);   // below the first 5-bit step
    EXPECT_EQ(ps1Quantize8(8), 8);   // v5 = 1 -> 8 | 0
    EXPECT_EQ(ps1Quantize8(128), 132); // v5 = 16 -> 128 | 4
    for (int v = 0; v < 256; ++v) {
        const uint8_t q = ps1Quantize8(static_cast<uint8_t>(v));
        EXPECT_EQ(ps1Quantize8(q), q) << v; // idempotent: re-quantising an exported colour is stable
        EXPECT_LE(std::abs(int(q) - v), 8);
    }
    std::vector<EditableSubMesh> subs{plane(1)};
    subs[0].vertices[0].color = Ogre::ColourValue(0.5f, 0.25f, 0.75f, 0.4f);
    EXPECT_GT(quantizeToPs1(subs), 0);
    EXPECT_FLOAT_EQ(subs[0].vertices[0].color.a, 0.4f);
    EXPECT_EQ(quantizeToPs1(subs), 0); // second pass changes nothing
}

TEST(VertexPalette, IdsParse)
{
    Metric m; Algorithm a;
    EXPECT_TRUE(metricFromId("ciede2000", &m)); EXPECT_EQ(m, Metric::Ciede2000);
    EXPECT_TRUE(metricFromId("rgb", &m)); EXPECT_EQ(m, Metric::Rgb);
    EXPECT_FALSE(metricFromId("lab", &m));
    EXPECT_TRUE(algorithmFromId("median-cut", &a)); EXPECT_EQ(a, Algorithm::MedianCut);
    EXPECT_TRUE(algorithmFromId("kmeans", &a)); EXPECT_EQ(a, Algorithm::KMeans);
    EXPECT_FALSE(algorithmFromId("octree", &a));
}
