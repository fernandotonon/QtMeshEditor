#include <gtest/gtest.h>
#include "MeshVariants.h"
#include <cmath>

namespace {
// Axis-aligned box 2 x 1 x 0.5 centred at (10, 5, -3).
void box(std::vector<float>& v, std::vector<int>& f)
{
    const float x0 = 9, x1 = 11, y0 = 4.5f, y1 = 5.5f, z0 = -3.25f, z1 = -2.75f;
    v = {x0,y0,z0, x1,y0,z0, x1,y1,z0, x0,y1,z0, x0,y0,z1, x1,y0,z1, x1,y1,z1, x0,y1,z1};
    f = {0,2,1, 0,3,2, 4,5,6, 4,6,7, 0,1,5, 0,5,4, 2,3,7, 2,7,6, 1,2,6, 1,6,5, 0,4,7, 0,7,3};
}
}

TEST(MeshVariants, SamplingNormalisesIntoTheModelBox)
{
    std::vector<float> v; std::vector<int> f; box(v, f);
    const auto c = MeshVariants::sampleSurface(v, f, 4096, 7);
    ASSERT_EQ(c.data.size(), size_t(4096) * 6);
    EXPECT_NEAR(c.norm.center[0], 10, 1e-4); EXPECT_NEAR(c.norm.center[1], 5, 1e-4);
    EXPECT_NEAR(c.norm.scale, 2 * 0.95f / 2.0f, 1e-4);   // longest side 2 -> 1.9
    float mx = 0;
    for (size_t i = 0; i < c.data.size(); i += 6) {
        for (int a = 0; a < 3; ++a) mx = std::max(mx, std::abs(c.data[i + a]));
        const float n = std::sqrt(c.data[i+3]*c.data[i+3] + c.data[i+4]*c.data[i+4] + c.data[i+5]*c.data[i+5]);
        EXPECT_NEAR(n, 1.0f, 1e-3);
    }
    EXPECT_LE(mx, 0.95f + 1e-4f);
    EXPECT_GT(mx, 0.9f);
}

TEST(MeshVariants, SamplingIsDeterministicPerSeed)
{
    std::vector<float> v; std::vector<int> f; box(v, f);
    const auto a = MeshVariants::sampleSurface(v, f, 512, 3), b = MeshVariants::sampleSurface(v, f, 512, 3), c = MeshVariants::sampleSurface(v, f, 512, 4);
    EXPECT_EQ(a.data, b.data);
    EXPECT_NE(a.data, c.data);
}

TEST(MeshVariants, FrameRoundTripReturnsSourcePositions)
{
    std::vector<float> v; std::vector<int> f; box(v, f);
    const auto c = MeshVariants::sampleSurface(v, f, 64, 1);
    // forward transform of the source verts (what sampleSurface applies), then back
    std::vector<float> p;
    for (size_t i = 0; i < v.size(); i += 3) {
        float q[3] = {(v[i]-c.norm.center[0])*c.norm.scale, (v[i+1]-c.norm.center[1])*c.norm.scale, (v[i+2]-c.norm.center[2])*c.norm.scale};
        p.insert(p.end(), {-q[0], q[1], -q[2]});
    }
    MeshVariants::toSourceFrame(p, c.norm);
    for (size_t i = 0; i < v.size(); ++i) EXPECT_NEAR(p[i], v[i], 1e-4);
}

TEST(MeshVariants, QueriesAreSpreadOut)
{
    std::vector<float> v; std::vector<int> f; box(v, f);
    const auto c = MeshVariants::sampleSurface(v, f, 8192, 5);
    const auto q = MeshVariants::selectQueries(c, 256, 9);
    ASSERT_EQ(q.size(), size_t(256) * 6);
    // farthest-point sampling keeps distinct, well separated points
    float minD = 1e9f;
    for (size_t i = 0; i < 256; ++i)
        for (size_t j = i + 1; j < 256; ++j) {
            const float dx = q[i*6]-q[j*6], dy = q[i*6+1]-q[j*6+1], dz = q[i*6+2]-q[j*6+2];
            minD = std::min(minD, dx*dx + dy*dy + dz*dz);
        }
    EXPECT_GT(minD, 1e-4f);
}

TEST(MeshVariants, StartStepFollowsStrength)
{
    EXPECT_EQ(MeshVariants::startStep(1.0f, 25), 0);          // pure noise: full schedule
    EXPECT_EQ(MeshVariants::startStep(0.4f, 25), 15);          // sigma_15 = 0.4
    EXPECT_EQ(MeshVariants::startStep(0.0f, 25), 24);          // clamped: at least one step
    EXPECT_LT(MeshVariants::startStep(0.7f, 50), MeshVariants::startStep(0.3f, 50));
}

TEST(MeshVariants, DegenerateInputGivesNoCloud)
{
    EXPECT_TRUE(MeshVariants::sampleSurface({}, {}, 100, 1).data.empty());
    std::vector<float> v = {0,0,0, 1,0,0, 2,0,0}; std::vector<int> f = {0,1,2};   // zero area
    EXPECT_TRUE(MeshVariants::sampleSurface(v, f, 100, 1).data.empty());
}

TEST(MeshVariants, GenerateRejectsBadOptionsBeforeTouchingModels)
{
    std::vector<float> v; std::vector<int> f; box(v, f);
    MeshVariants::Options o; o.count = 0;
    EXPECT_TRUE(MeshVariants::generate(v, f, o, QImage(), {}).contains("count"));
    o.count = 2; o.strength = 0.0f;
    EXPECT_TRUE(MeshVariants::generate(v, f, o, QImage(), {}).contains("strength"));
}

// ---- Slice G: DetailGen3D enhance ------------------------------------------------------------------

TEST(MeshEnhance, SampleLatentIsDeterministicAndFollowsTheDistribution)
{
    std::vector<float> mean(2048 * 64, 0.5f), lv(2048 * 64, std::log(0.04f));   // sigma = 0.2
    const auto a = MeshVariants::sampleLatent(mean, lv, 7);
    const auto b = MeshVariants::sampleLatent(mean, lv, 7);
    const auto c = MeshVariants::sampleLatent(mean, lv, 8);
    EXPECT_EQ(a, b);
    EXPECT_NE(a, c);
    double m = 0, s = 0;
    for (float x : a) m += x;
    m /= a.size();
    for (float x : a) s += (x - m) * (x - m);
    s = std::sqrt(s / a.size());
    EXPECT_NEAR(m, 0.5, 0.01);
    EXPECT_NEAR(s, 0.2, 0.01);
}

TEST(MeshEnhance, SampleLatentWithZeroVarianceIsTheMean)
{
    std::vector<float> mean = {1, 2, 3, 4}, lv(4, -100.0f);   // clamped to -30: exp(-15) ~ 3e-7
    const auto z = MeshVariants::sampleLatent(mean, lv, 1);
    for (size_t i = 0; i < mean.size(); ++i) EXPECT_NEAR(z[i], mean[i], 1e-5f);
    EXPECT_EQ(MeshVariants::sampleLatent(mean, {}, 1), mean);   // missing logvar: the mean itself
}

TEST(MeshEnhance, RejectsMissingImageAndBadStepsBeforeTouchingModels)
{
    std::vector<float> v; std::vector<int> f; box(v, f);
    MeshGenPredictor::Result r;
    MeshVariants::EnhanceOptions o;
    EXPECT_TRUE(MeshVariants::enhance(v, f, o, QImage(), r).contains("reference image"));
    QImage img(8, 8, QImage::Format_RGB888); img.fill(Qt::white);
    o.steps = 0;
    EXPECT_TRUE(MeshVariants::enhance(v, f, o, img, r).contains("steps"));
    EXPECT_FALSE(r.ok);
}

// ---- Slice H: localized edits ---------------------------------------------------------------------

TEST(MeshRegion, ParsesBoxAndNamedSlabs)
{
    std::vector<float> v; std::vector<int> f; box(v, f);   // x 9..11, y 4.5..5.5, z -3.25..-2.75
    std::vector<float> b;
    EXPECT_TRUE(MeshVariants::parseRegion("9,4.5,-3.25,10,5,-3", v, b).isEmpty());
    ASSERT_EQ(b.size(), 6u);
    EXPECT_FLOAT_EQ(b[3], 10.0f);

    EXPECT_TRUE(MeshVariants::parseRegion("top:0.25", v, b).isEmpty());
    EXPECT_NEAR(b[1], 5.25f, 1e-5f);      // top quarter of the 1.0 tall box
    EXPECT_NEAR(b[4], 5.5f, 1e-5f);
    EXPECT_NEAR(b[0], 9.0f, 1e-5f);       // the other axes stay full

    EXPECT_TRUE(MeshVariants::parseRegion("left", v, b).isEmpty());   // default 0.3, -X side
    EXPECT_NEAR(b[3], 9.0f + 2.0f * 0.3f, 1e-5f);
    EXPECT_TRUE(MeshVariants::parseRegion("front:1", v, b).isEmpty());
}

TEST(MeshRegion, RejectsBadSpecs)
{
    std::vector<float> v; std::vector<int> f; box(v, f);
    std::vector<float> b;
    EXPECT_FALSE(MeshVariants::parseRegion("", v, b).isEmpty());
    EXPECT_FALSE(MeshVariants::parseRegion("middle", v, b).isEmpty());
    EXPECT_FALSE(MeshVariants::parseRegion("top:0", v, b).isEmpty());
    EXPECT_FALSE(MeshVariants::parseRegion("top:1.5", v, b).isEmpty());
    EXPECT_FALSE(MeshVariants::parseRegion("1,2,3,4,5", v, b).isEmpty());
    EXPECT_FALSE(MeshVariants::parseRegion("5,0,0,1,1,1", v, b).isEmpty());   // min above max
    EXPECT_FALSE(MeshVariants::parseRegion("a,b,c,d,e,f", v, b).isEmpty());
}

TEST(MeshRegion, PinMaskFreesOnlyTheTokensInsideTheRegion)
{
    std::vector<float> v; std::vector<int> f; box(v, f);
    const MeshVariants::Cloud c = MeshVariants::sampleSurface(v, f, 4096, 3);
    const std::vector<float> q = MeshVariants::selectQueries(c, 256, 4);
    std::vector<float> region;
    ASSERT_TRUE(MeshVariants::parseRegion("top:0.25", v, region).isEmpty());
    // the sampled points all lie ON the box surface, so a zero margin would exclude them by rounding
    const float margin = 0.01f;
    const float diag = std::sqrt((region[3]-region[0])*(region[3]-region[0]) + (region[4]-region[1])*(region[4]-region[1])
                               + (region[5]-region[2])*(region[5]-region[2]));
    const float m = margin * diag;
    const std::vector<float> pin = MeshVariants::pinMaskForRegion(q, c.norm, region, margin);
    ASSERT_EQ(pin.size(), 256u);
    size_t freeCount = 0;
    for (size_t i = 0; i < pin.size(); ++i) {
        // map the query back to the source frame by hand and compare with the box
        const float p[3] = {-q[i*6] / c.norm.scale + c.norm.center[0], q[i*6+1] / c.norm.scale + c.norm.center[1],
                            -q[i*6+2] / c.norm.scale + c.norm.center[2]};
        bool near = false, inside = true;
        for (int a = 0; a < 3; ++a) {
            near = near || std::abs(p[a] - (region[a] - m)) < 1e-3f || std::abs(p[a] - (region[a+3] + m)) < 1e-3f;
            inside = inside && p[a] >= region[a] - m && p[a] <= region[a+3] + m;
        }
        if (near) continue;   // samples on the box faces: float rounding decides
        EXPECT_EQ(pin[i] < 0.5f, inside) << "token " << i;
        freeCount += pin[i] < 0.5f;
    }
    EXPECT_GT(freeCount, 0u);
    EXPECT_LT(freeCount, pin.size());
    // a margin frees more tokens, never fewer
    const std::vector<float> wide = MeshVariants::pinMaskForRegion(q, c.norm, region, 0.5f);
    size_t wideFree = 0; for (float x : wide) wideFree += x < 0.5f;
    EXPECT_GE(wideFree, freeCount);
}

TEST(MeshRegion, GenerateRejectsAnEmptyRegionBeforeModels)
{
    std::vector<float> v; std::vector<int> f; box(v, f);
    MeshVariants::Options o; o.count = 1;
    o.regionBox = {1, 2, 3};   // wrong size
    EXPECT_TRUE(MeshVariants::generate(v, f, o, QImage(), {}).contains("region"));
}
