#include <gtest/gtest.h>
#include "MeshWrap.h"
#include <cmath>

namespace {
// UV-sphere with DUPLICATED seam vertices (like an exported mesh) scaled per axis.
struct Mesh { std::vector<float> V; std::vector<int> F; };
Mesh sphere(int seg, int rings, float rx, float ry, float rz)
{
    Mesh m;
    const float pi = 3.14159265f;
    for (int r = 0; r <= rings; ++r)
        for (int s = 0; s <= seg; ++s) {   // s == seg duplicates s == 0 (seam)
            const float th = pi * r / rings, ph = 2 * pi * s / seg;
            m.V.insert(m.V.end(), {rx*std::sin(th)*std::cos(ph), ry*std::cos(th), rz*std::sin(th)*std::sin(ph)});
        }
    for (int r = 0; r < rings; ++r)
        for (int s = 0; s < seg; ++s) {
            const int a = r*(seg+1)+s, b = a+1, c = a+seg+1, d = c+1;
            if (r != 0) m.F.insert(m.F.end(), {a, c, b});
            if (r != rings-1) m.F.insert(m.F.end(), {b, c, d});
        }
    return m;
}
}

TEST(MeshWrap, SphereWrapsOntoEllipsoidAndKeepsSeamsClosed)
{
    const Mesh src = sphere(24, 16, 1, 1, 1), tgt = sphere(32, 20, 1.4f, 0.8f, 1.0f);
    const auto r = MeshWrap::wrap(src.V, src.F, tgt.V, tgt.F);
    ASSERT_TRUE(r.ok) << r.error;
    ASSERT_EQ(r.positions.size(), src.V.size());
    EXPECT_LT(r.meanResidualPct, 2.0);
    EXPECT_LT(r.weldedVertices, int(src.V.size() / 3));   // seam + pole duplicates were welded
    // duplicated seam vertices (s=0 and s=seg of ring 5) stay together
    const int a = 5*25, b = 5*25+24;
    for (int k = 0; k < 3; ++k) EXPECT_FLOAT_EQ(r.positions[a*3+k], r.positions[b*3+k]);
    // the x extent grew toward the target's 1.4
    float maxX = 0; for (size_t i = 0; i < r.positions.size(); i += 3) maxX = std::max(maxX, std::abs(r.positions[i]));
    EXPECT_GT(maxX, 1.25f);
}

TEST(MeshWrap, LandmarkPinsVertex)
{
    const Mesh src = sphere(24, 16, 1, 1, 1), tgt = sphere(32, 20, 1, 1, 1);
    MeshWrap::Options o;
    o.landmarks.push_back({8*25+3, {0.3f, 0.2f, 0.9f}});
    const auto r = MeshWrap::wrap(src.V, src.F, tgt.V, tgt.F, o);
    ASSERT_TRUE(r.ok) << r.error;
    const int i = 8*25+3;
    const float dx = r.positions[i*3]-0.3f, dy = r.positions[i*3+1]-0.2f, dz = r.positions[i*3+2]-0.9f;
    EXPECT_LT(std::sqrt(dx*dx+dy*dy+dz*dz), 0.35f);
}

TEST(MeshWrap, RejectsBadInput)
{
    const Mesh s = sphere(8, 6, 1, 1, 1);
    EXPECT_FALSE(MeshWrap::wrap({}, {}, s.V, s.F).ok);
    std::vector<int> bad = s.F; bad[0] = 99999;
    EXPECT_FALSE(MeshWrap::wrap(s.V, bad, s.V, s.F).ok);
    MeshWrap::Options o; o.landmarks.push_back({-4, {0,0,0}});
    EXPECT_FALSE(MeshWrap::wrap(s.V, s.F, s.V, s.F, o).ok);
}

TEST(MeshWrap, LandmarkJson)
{
    std::vector<MeshWrap::Landmark> l; std::string e;
    ASSERT_TRUE(MeshWrap::parseLandmarksJson(R"([{"source":3,"target":[1,2,3]}])", l, e));
    ASSERT_EQ(l.size(), 1u); EXPECT_EQ(l[0].sourceVertex, 3); EXPECT_FLOAT_EQ(l[0].target[2], 3.f);
    EXPECT_FALSE(MeshWrap::parseLandmarksJson(R"([{"source":"x"}])", l, e));
    EXPECT_FALSE(MeshWrap::parseLandmarksJson("{}", l, e));
}
