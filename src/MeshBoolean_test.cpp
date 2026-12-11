/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "MeshBoolean.h"
#include <map>
#include <set>
#include <tuple>
#include <cmath>

using namespace MeshBoolean;
using Ogre::Vector3;

namespace {
// Axis-aligned box [lo,hi], outward winding, material group `g`.
Mesh box(Vector3 lo, Vector3 hi, int g)
{
    Mesh m;
    for (int i = 0; i < 8; ++i)
        m.positions.push_back(Vector3((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z));
    const uint32_t q[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
    for (auto& f : q) {
        for (uint32_t k : {f[0], f[1], f[2], f[0], f[2], f[3]}) m.indices.push_back(k);
        m.triGroup.push_back(g); m.triGroup.push_back(g);
    }
    return m;
}
double volume(const Mesh& m)
{
    double v = 0;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const Vector3 &a = m.positions[m.indices[t]], &b = m.positions[m.indices[t + 1]], &c = m.positions[m.indices[t + 2]];
        v += a.dotProduct(b.crossProduct(c)) / 6.0;
    }
    return v;
}
bool watertight(const Mesh& m)
{
    using K = std::tuple<long, long, long>;
    auto key = [&](uint32_t i) {
        const Vector3& p = m.positions[i];
        return K(std::lround(p.x * 1e4), std::lround(p.y * 1e4), std::lround(p.z * 1e4));
    };
    std::map<std::pair<K, K>, int> e;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3)
        for (int k = 0; k < 3; ++k) e[{key(m.indices[t + k]), key(m.indices[t + (k + 1) % 3])}]++;
    for (auto& kv : e) if (kv.second != 1 || !e.count({kv.first.second, kv.first.first})) return false;
    return true;
}
}

TEST(MeshBoolean, OpIds)
{
    Op o;
    EXPECT_TRUE(opFromId("subtract", &o)); EXPECT_EQ(o, Op::Difference);
    EXPECT_TRUE(opFromId("UNION", &o));    EXPECT_EQ(o, Op::Union);
    EXPECT_FALSE(opFromId("xor", &o));
}

#ifdef ENABLE_MANIFOLD
TEST(MeshBoolean, UnionVolumeAndWatertight)
{
    Result r = run(box({0, 0, 0}, {2, 2, 2}, 0), box({1, 1, 1}, {3, 3, 3}, 1), Op::Union);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    EXPECT_NEAR(volume(r.mesh), 8 + 8 - 1, 1e-4);
    EXPECT_TRUE(watertight(r.mesh));
}

TEST(MeshBoolean, DifferenceAndIntersectVolumes)
{
    Mesh a = box({0, 0, 0}, {2, 2, 2}, 0), b = box({1, 1, 1}, {3, 3, 3}, 1);
    EXPECT_NEAR(volume(run(a, b, Op::Difference).mesh), 7, 1e-4);
    EXPECT_NEAR(volume(run(a, b, Op::Intersect).mesh), 1, 1e-4);
}

TEST(MeshBoolean, CutFacesCarryTheirOperandsMaterial)
{
    Result r = run(box({0, 0, 0}, {2, 2, 2}, 10), box({1, 1, 1}, {3, 3, 3}, 20), Op::Difference);
    ASSERT_TRUE(r.ok());
    std::set<std::pair<int, int>> seen;
    for (size_t t = 0; t < r.mesh.triGroup.size(); ++t) seen.insert({r.mesh.triOperand[t], r.mesh.triGroup[t]});
    EXPECT_TRUE(seen.count({0, 10}));  // A's own faces
    EXPECT_TRUE(seen.count({1, 20}));  // the cut faces come from B and keep B's material
    EXPECT_EQ(seen.size(), 2u);
}

TEST(MeshBoolean, DisjointIntersectionIsAnActionableError)
{
    Result r = run(box({0, 0, 0}, {1, 1, 1}, 0), box({5, 5, 5}, {6, 6, 6}, 0), Op::Intersect);
    EXPECT_FALSE(r.ok());
    EXPECT_TRUE(r.error.contains("empty"));
}

TEST(MeshBoolean, OpenMeshNamesTheOffendingOperand)
{
    Mesh bad = box({0, 0, 0}, {1, 1, 1}, 0);
    bad.indices.resize(bad.indices.size() - 6); // drop a face -> hole
    bad.triGroup.resize(bad.indices.size() / 3);
    Result r = run(box({0, 0, 0}, {2, 2, 2}, 0), bad, Op::Union);
    EXPECT_FALSE(r.ok());
    EXPECT_TRUE(r.error.contains("mesh B"));
}

TEST(MeshBoolean, RejectsGarbageWithoutCrashing)
{
    Mesh nan = box({0, 0, 0}, {1, 1, 1}, 0);
    nan.positions[0].x = std::nanf("");
    EXPECT_FALSE(run(nan, box({0, 0, 0}, {1, 1, 1}, 0), Op::Union).ok());
    EXPECT_FALSE(run(Mesh{}, box({0, 0, 0}, {1, 1, 1}, 0), Op::Union).ok());
}
#endif
