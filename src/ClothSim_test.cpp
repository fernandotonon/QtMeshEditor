/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "ClothSim.h"

using namespace ClothSim;
using Ogre::Vector3;

namespace {
// n x n quads, size x size, in the XY plane (hanging flag), top edge at y = size.
Cloth flag(int n, float size)
{
    Cloth c;
    for (int y = 0; y <= n; ++y)
        for (int x = 0; x <= n; ++x)
            c.positions.push_back(Vector3(size * float(x) / n, size * (1.0f - float(y) / n), 0));
    auto id = [&](int x, int y) { return uint32_t(y * (n + 1) + x); };
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            c.indices.insert(c.indices.end(), {id(x, y), id(x, y + 1), id(x + 1, y + 1)});
            c.indices.insert(c.indices.end(), {id(x, y), id(x + 1, y + 1), id(x + 1, y)});
        }
    return c;
}
float maxEdgeStretch(const Cloth& c, const std::vector<Vector3>& f)
{
    float worst = 0;
    for (size_t t = 0; t + 2 < c.indices.size(); t += 3)
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = c.indices[t + k], b = c.indices[t + (k + 1) % 3];
            const float rest = (c.positions[a] - c.positions[b]).length();
            worst = std::max(worst, std::fabs((f[a] - f[b]).length() / rest - 1.0f));
        }
    return worst;
}
}

TEST(ClothSim, PinnedCornersHoldAndTheEdgesStayInextensible)
{
    Cloth c = flag(10, 2.0f);
    c.pinned = {0, 10}; // the two top corners
    Settings s; s.frames = 90; s.iterations = 8;
    Result r = simulate(c, {}, s);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    EXPECT_NEAR(r.frames.back()[0].y, 2.0f, 1e-5f);
    EXPECT_NEAR(r.frames.back()[10].x, 2.0f, 1e-5f);
    EXPECT_LT(r.frames.back()[60].y, 1.0f); // the middle sagged
    EXPECT_LT(maxEdgeStretch(c, r.frames.back()), 0.15f);
}

TEST(ClothSim, FreeClothFallsOntoAPlaneAndRestsOnIt)
{
    Cloth c = flag(6, 1.0f);
    for (auto& p : c.positions) { p.z = p.y; p.y = 1.0f; } // lay it flat at height 1
    Collider ground; ground.type = Collider::Type::Plane; ground.normal = Vector3(0, 1, 0); ground.offset = 0.0f;
    Settings s; s.frames = 120;
    Result r = simulate(c, {ground}, s);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    for (const Vector3& p : r.frames.back()) { EXPECT_GE(p.y, -1e-3f); EXPECT_LT(p.y, 0.1f); }
}

TEST(ClothSim, ASphereHoldsTheClothUp)
{
    Cloth c = flag(8, 2.0f);
    for (auto& p : c.positions) { p.z = p.y - 1.0f; p.y = 1.0f; p.x -= 1.0f; }
    Collider ball; ball.type = Collider::Type::Sphere; ball.center = Vector3(0, 0.2f, 0); ball.radius = 0.5f;
    Settings s; s.frames = 90;
    Result r = simulate(c, {ball}, s);
    ASSERT_TRUE(r.ok());
    for (const Vector3& p : r.frames.back())
        EXPECT_GE((p - ball.center).length(), 0.5f - 0.02f); // nothing inside the ball
}

TEST(ClothSim, SeamSplitVerticesStayTogether)
{
    Cloth c = flag(2, 1.0f);
    // duplicate vertex 4 (centre) and reference the copy from the last two triangles -> unwelded seam
    c.positions.push_back(c.positions[4]);
    const uint32_t dup = uint32_t(c.positions.size() - 1);
    for (size_t t = c.indices.size() - 6; t < c.indices.size(); ++t) if (c.indices[t] == 4) c.indices[t] = dup;
    c.pinned = {0, 2};
    Settings s; s.frames = 40;
    Result r = simulate(c, {}, s);
    ASSERT_TRUE(r.ok());
    EXPECT_EQ(r.frames.back()[4], r.frames.back()[dup]);
}

TEST(ClothSim, IsDeterministic)
{
    Cloth c = flag(6, 1.0f); c.pinned = {0};
    Settings s; s.frames = 30;
    Result a = simulate(c, {}, s), b = simulate(c, {}, s);
    ASSERT_TRUE(a.ok() && b.ok());
    EXPECT_EQ(a.frames.back()[20], b.frames.back()[20]);
}

TEST(ClothSim, RejectsBadInput)
{
    Settings s;
    EXPECT_FALSE(simulate(Cloth{}, {}, s).ok());
    Cloth c = flag(2, 1.0f); c.pinned = {999};
    EXPECT_FALSE(simulate(c, {}, s).ok());
    c = flag(2, 1.0f); c.positions[0].x = std::nanf("");
    EXPECT_FALSE(simulate(c, {}, s).ok());
    c = flag(2, 1.0f); s.fps = 0;
    EXPECT_FALSE(simulate(c, {}, s).ok());
}

#include "PhysicsCLI.h"
#include "PhysicsScene.h"

TEST(PhysicsScene, RejectsUnknownModeAndNeedsAScene)
{
    EXPECT_FALSE(PhysicsScene::run(QJsonObject{{"mode", "plasma"}}).ok);
    EXPECT_FALSE(PhysicsScene::run(QJsonObject{}).ok);
}

TEST(PhysicsCLI, ArgumentGates)
{
    auto run = [](std::initializer_list<const char*> a) {
        std::vector<char*> v;
        for (const char* s : a) v.push_back(const_cast<char*>(s));
        return PhysicsCLI::run(int(v.size()), v.data());
    };
    EXPECT_EQ(run({"qtmesh", "sim"}), 2);
    EXPECT_EQ(run({"qtmesh", "sim", "a.glb", "--mode", "cloth"}), 2);          // no -o
    EXPECT_EQ(run({"qtmesh", "sim", "a.glb", "--mode", "cloth", "--pin", "x", "-o", "/tmp/x"}), 2);
    EXPECT_EQ(run({"qtmesh", "sim", "/nonexistent/a.glb", "--mode", "rigid", "-o", "/tmp/x"}), 1);
}

TEST(ClothSim, SelfCollisionKeepsAFallingLayerAboveAPinnedOne)
{
    // Two stacked, unconnected triangles: A is pinned, B starts 2 cm above it and falls through it
    // unless the particles of the two parts repel each other.
    Cloth c;
    const Vector3 q[3] = {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};
    for (int layer = 0; layer < 2; ++layer)
        for (const Vector3& p : q) c.positions.push_back(p + Vector3(0, layer * 0.02f, 0));
    c.indices = {0, 1, 2, 3, 4, 5};
    c.pinned = {0, 1, 2};
    Settings s;
    s.frames = 40;
    s.thickness = 0.0f;
    const Result off = simulate(c, {}, s);
    s.selfCollision = true;
    s.selfDistance = 0.05f;
    const Result on = simulate(c, {}, s);
    ASSERT_TRUE(off.ok() && on.ok());
    EXPECT_LT(off.frames.back()[3].y, -0.1f);   // fell through the pinned layer
    EXPECT_GT(on.frames.back()[3].y, 0.04f);    // held above it (~ selfDistance)
}
