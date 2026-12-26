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
    EXPECT_FALSE(MeshVariants::generate(v, f, o, QImage(), {}).isEmpty());
    o.count = 2; o.strength = 0.0f;
    EXPECT_FALSE(MeshVariants::generate(v, f, o, QImage(), {}).isEmpty());
}
