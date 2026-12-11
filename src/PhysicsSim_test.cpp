/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "PhysicsSim.h"

using namespace PhysicsSim;
using Ogre::Vector3;

namespace {
Body ground()
{
    Body g; g.name = "ground"; g.type = BodyType::Static; g.shape = ShapeType::Box;
    g.halfExtents = Vector3(20, 0.5f, 20); g.position = Vector3(0, -0.5f, 0);
    return g;
}
Body ball(float y)
{
    Body b; b.name = "ball"; b.shape = ShapeType::Sphere; b.radius = 0.5f; b.position = Vector3(0, y, 0);
    b.linearDamping = 0; b.angularDamping = 0;
    return b;
}
}

TEST(PhysicsSim, Ids)
{
    ShapeType s; BodyType t;
    EXPECT_TRUE(shapeFromId("capsule", &s)); EXPECT_EQ(s, ShapeType::Capsule);
    EXPECT_TRUE(bodyTypeFromId("KINEMATIC", &t)); EXPECT_EQ(t, BodyType::Kinematic);
    EXPECT_FALSE(shapeFromId("torus", &s));
}

#ifdef ENABLE_BULLET
TEST(PhysicsSim, FreeFallMatchesKinematics)
{
    Body b = ball(100.0f);
    Settings s; s.fps = 30; s.frames = 31; // t = 1 s
    Result r = simulate({b}, {}, s);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    ASSERT_EQ(r.frames.size(), 31u);
    EXPECT_NEAR(r.frames.back().position[0].y, 100.0f - 0.5f * 9.81f, 0.15f);
    EXPECT_NEAR(r.frames[0].position[0].y, 100.0f, 1e-5f);
}

TEST(PhysicsSim, BallLandsAndRestsOnTheGround)
{
    Settings s; s.fps = 30; s.frames = 120;
    Result r = simulate({ground(), ball(3.0f)}, {}, s);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    EXPECT_NEAR(r.frames.back().position[1].y, 0.5f, 0.05f);   // sits on the ground, radius 0.5
    EXPECT_NEAR(r.frames.back().position[0].y, -0.5f, 1e-5f);  // static body never moves
}

TEST(PhysicsSim, ABoxStaysStackedOnAnotherBox)
{
    Body lower; lower.name = "lower"; lower.position = Vector3(0, 0.5f, 0);
    Body upper; upper.name = "upper"; upper.position = Vector3(0, 1.5f, 0);
    Settings s; s.frames = 90;
    Result r = simulate({ground(), lower, upper}, {}, s);
    ASSERT_TRUE(r.ok());
    EXPECT_NEAR(r.frames.back().position[2].y, 1.5f, 0.06f);
    EXPECT_NEAR(r.frames.back().position[2].x, 0.0f, 0.05f);
}

TEST(PhysicsSim, HingePendulumKeepsItsLength)
{
    Body anchor; anchor.name = "anchor"; anchor.type = BodyType::Static; anchor.position = Vector3(0, 5, 0);
    anchor.halfExtents = Vector3(0.1f, 0.1f, 0.1f);
    Body bob = ball(5.0f); bob.name = "bob"; bob.position = Vector3(2, 5, 0); bob.radius = 0.2f;
    Joint j; j.type = JointType::Point; j.a = 0; j.b = 1; j.anchor = Vector3(0, 5, 0);
    Settings s; s.frames = 60;
    Result r = simulate({anchor, bob}, {j}, s);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    for (const Frame& f : r.frames)
        EXPECT_NEAR((f.position[1] - Vector3(0, 5, 0)).length(), 2.0f, 0.08f);
    EXPECT_LT(r.frames.back().position[1].y, 5.0f); // swung down
}

TEST(PhysicsSim, ConeTwistChainHangsWithoutExploding)
{
    Body a; a.name = "a"; a.type = BodyType::Static; a.position = Vector3(0, 6, 0); a.halfExtents = Vector3(0.1f, 0.1f, 0.1f);
    Body b; b.name = "b"; b.shape = ShapeType::Capsule; b.radius = 0.1f; b.height = 1.0f; b.position = Vector3(0, 5.2f, 0);
    Joint j; j.type = JointType::ConeTwist; j.a = 0; j.b = 1; j.anchor = Vector3(0, 6, 0); j.axis = Vector3(0, -1, 0);
    Settings s; s.frames = 60;
    Result r = simulate({a, b}, {j}, s);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    EXPECT_NEAR(r.frames.back().position[1].y, 5.2f, 0.4f);
}

TEST(PhysicsSim, IsDeterministic)
{
    Settings s; s.frames = 60;
    Result a = simulate({ground(), ball(4.0f)}, {}, s);
    Result b = simulate({ground(), ball(4.0f)}, {}, s);
    ASSERT_TRUE(a.ok() && b.ok());
    for (size_t i = 0; i < a.frames.size(); ++i) EXPECT_EQ(a.frames[i].position[1], b.frames[i].position[1]);
}

TEST(PhysicsSim, ConvexHullBodyFallsOnATriangleMeshFloor)
{
    Body floorMesh; floorMesh.name = "floor"; floorMesh.type = BodyType::Static; floorMesh.shape = ShapeType::TriMesh;
    floorMesh.points = {{-10, 0, -10}, {10, 0, -10}, {10, 0, 10}, {-10, 0, 10}};
    floorMesh.indices = {0, 2, 1, 0, 3, 2};
    Body hull; hull.name = "hull"; hull.shape = ShapeType::ConvexHull; hull.position = Vector3(0, 2, 0);
    for (int i = 0; i < 8; ++i) hull.points.push_back(Vector3((i & 1) ? 0.3f : -0.3f, (i & 2) ? 0.3f : -0.3f, (i & 4) ? 0.3f : -0.3f));
    Settings s; s.frames = 120;
    Result r = simulate({floorMesh, hull}, {}, s);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    EXPECT_NEAR(r.frames.back().position[1].y, 0.3f, 0.08f);
}

TEST(PhysicsSim, ValidationFailsCleanly)
{
    Settings s;
    EXPECT_FALSE(simulate({}, {}, s).ok());
    Body bad = ball(1); bad.mass = 0;
    EXPECT_FALSE(simulate({bad}, {}, s).ok());
    Body mesh; mesh.shape = ShapeType::TriMesh; mesh.points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}; mesh.indices = {0, 1, 2};
    EXPECT_FALSE(simulate({mesh}, {}, s).ok()); // dynamic tri-mesh refused
    Joint j; j.a = 0; j.b = 5;
    EXPECT_FALSE(simulate({ball(1)}, {j}, s).ok());
    Settings bad2; bad2.fps = 0;
    EXPECT_FALSE(simulate({ball(1)}, {}, bad2).ok());
}
#endif
