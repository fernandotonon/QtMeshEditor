/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "MeshCompare.h"

#include <random>

using MapBaker::Mesh;
using Ogre::Vector3;

namespace {
// Closed tetrahedron-like pyramid over a unit square, optionally shifted.
Mesh pyramid(const Vector3& offset = Vector3::ZERO, float height = 1.0f)
{
    Mesh m;
    m.positions = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0.5f, 0.5f, height}};
    for (auto& p : m.positions) p += offset;
    m.indices = {0, 2, 1, 0, 3, 2, 0, 1, 4, 1, 2, 4, 2, 3, 4, 3, 0, 4};
    m.triMaterial.assign(6, 0);
    return m;
}
}

TEST(MeshCompare, IdenticalMeshesHaveZeroDeviation)
{
    const auto r = MeshCompare::compare(pyramid(), pyramid());
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    EXPECT_TRUE(r.identical);
    EXPECT_TRUE(r.sameTopologyCounts);
    EXPECT_NEAR(r.maxPct, 0.0, 1e-4);
    EXPECT_TRUE(MeshCompare::toJson(r).value("changed").toObject().isEmpty());
}

TEST(MeshCompare, ShiftedMeshReportsTheShift)
{
    const auto r = MeshCompare::compare(pyramid(), pyramid({0, 0, 0.25f}));
    ASSERT_TRUE(r.ok);
    EXPECT_FALSE(r.identical);
    EXPECT_TRUE(r.sameTopologyCounts);
    // The shift is along Z, so the worst surface point is at most 0.25 away.
    EXPECT_LE(r.aToB.max, 0.25 + 1e-4);
    EXPECT_GT(r.aToB.max, 0.05);
    EXPECT_GT(r.maxPct, 1.0);
}

TEST(MeshCompare, ExtraPartIsSeenFromTheSideThatCarriesIt)
{
    Mesh withExtra = pyramid();
    Mesh far = pyramid({5, 0, 0});
    MapBaker::appendMesh(withExtra, far);
    const auto r = MeshCompare::compare(pyramid(), withExtra);
    ASSERT_TRUE(r.ok);
    EXPECT_FALSE(r.sameTopologyCounts);
    EXPECT_LT(r.aToB.max, 1e-3);       // everything in A exists in B
    EXPECT_GT(r.bToA.max, 3.0);        // the far copy has no counterpart in A
    EXPECT_GT(r.maxPct, 30.0);
}

TEST(MeshCompare, GridMatchesBruteForceFromOutsideAndInside)
{
    Mesh m = pyramid();
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> d(-2.0f, 3.0f);
    // The comparison against a displaced copy exercises the grid with points outside its bounds.
    const auto r = MeshCompare::compare(pyramid({1.7f, -0.4f, 0.3f}), m, 2000);
    ASSERT_TRUE(r.ok);
    double worst = 0.0;
    const Mesh moved = pyramid({1.7f, -0.4f, 0.3f});
    for (const Vector3& p : moved.positions) worst = std::max(worst, MeshCompare::nearestDistanceBruteForce(m, p));
    EXPECT_GE(r.aToB.max + 1e-4, worst);  // samples include the vertices
    for (int i = 0; i < 50; ++i) {
        const Vector3 p(d(rng), d(rng), d(rng));
        Mesh single;
        single.positions = {p, p + Vector3(1e-3f, 0, 0), p + Vector3(0, 1e-3f, 0)};
        single.indices = {0, 1, 2};
        const auto probe = MeshCompare::compare(single, m, 100);
        ASSERT_TRUE(probe.ok);
        EXPECT_GE(probe.aToB.max + 1e-3, MeshCompare::nearestDistanceBruteForce(m, p) - 2e-3);
        EXPECT_LE(probe.aToB.mean, MeshCompare::nearestDistanceBruteForce(m, p) + 2e-3);
    }
}

TEST(MeshCompare, StatsCountOpenEdgesDegeneratesAndWeldedSeams)
{
    Mesh quad;
    quad.positions = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
    quad.indices = {0, 1, 2, 0, 2, 3};
    auto s = MeshCompare::statsOf(quad);
    EXPECT_EQ(s.boundaryEdges, 4);
    EXPECT_EQ(s.nonManifoldEdges, 0);
    EXPECT_EQ(s.degenerateTriangles, 0);
    // A duplicated vertex (UV seam / flat split) must not open the edge.
    quad.positions.push_back({1, 0, 0});
    quad.indices = {0, 4, 2, 0, 2, 3};
    EXPECT_EQ(MeshCompare::statsOf(quad).boundaryEdges, 4);
    quad.indices.insert(quad.indices.end(), {0, 0, 1});
    EXPECT_EQ(MeshCompare::statsOf(quad).degenerateTriangles, 1);
    const auto closed = MeshCompare::statsOf(pyramid());
    EXPECT_EQ(closed.boundaryEdges, 0);
    EXPECT_NEAR(closed.surfaceArea, 1.0 + 4 * 0.5 * std::sqrt(1.25) * 1.0, 1e-3);
}

TEST(MeshCompare, RejectsEmptyAndBrokenInput)
{
    EXPECT_FALSE(MeshCompare::compare(Mesh{}, pyramid()).ok);
    Mesh bad = pyramid();
    bad.indices[0] = 99;
    const auto r = MeshCompare::compare(bad, pyramid());
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.error.isEmpty());
}

TEST(MeshCompare, CollapsedTrianglesAndUnusedVerticesDoNotBreakSelfComparison)
{
    Mesh collapsed;
    collapsed.positions = {{0, 0, 0}, {0, 0, 0}, {1, 0, 0}, {0, 0, 10}};  // last vertex is unused
    collapsed.indices = {0, 1, 2};
    EXPECT_NEAR(MeshCompare::nearestDistanceBruteForce(collapsed, {0.5f, 1.0f, 0.0f}), 1.0, 1e-5);
    const auto r = MeshCompare::compare(collapsed, collapsed);
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(r.identical);
    EXPECT_EQ(r.a.degenerateTriangles, 1);
}

TEST(MeshCompare, DistantMeshesStayFastAndExact)
{
    // Two fine planes ten units apart: every sample is far outside the other mesh's grid.
    Mesh a, b;
    const int n = 60;
    for (Mesh* m : {&a, &b})
        for (int y = 0; y <= n; ++y)
            for (int x = 0; x <= n; ++x) m->positions.push_back({float(x) / n, float(y) / n, m == &b ? 10.0f : 0.0f});
    for (Mesh* m : {&a, &b})
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const uint32_t i = uint32_t(y * (n + 1) + x);
                m->indices.insert(m->indices.end(), {i, i + 1, i + n + 1, i + 1, i + n + 2, i + n + 1});
            }
    const auto r = MeshCompare::compare(a, b, 20000);
    ASSERT_TRUE(r.ok);
    EXPECT_NEAR(r.aToB.mean, 10.0, 1e-3);
    EXPECT_NEAR(r.bToA.max, 10.0, 1e-3);
}
