/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "Ragdoll.h"

using namespace Ragdoll;
using Ogre::Vector3;

namespace {
// A small T-posed humanoid, ~1.8 m, Mixamo-style names, parents first.
std::vector<Bone> humanoid(float lift = 0.0f)
{
    struct B { const char* n; int p; float x, y; };
    const B t[] = {
        {"mixamorig:Hips", -1, 0, 1.0f}, {"mixamorig:Spine", 0, 0, 1.2f}, {"mixamorig:Spine2", 1, 0, 1.4f},
        {"mixamorig:Neck", 2, 0, 1.55f}, {"mixamorig:Head", 3, 0, 1.65f}, {"mixamorig:HeadTop", 4, 0, 1.85f},
        {"mixamorig:LeftArm", 2, 0.2f, 1.5f}, {"mixamorig:LeftForeArm", 6, 0.5f, 1.5f}, {"mixamorig:LeftHand", 7, 0.8f, 1.5f},
        {"mixamorig:LeftFinger", 8, 0.82f, 1.5f},
        {"mixamorig:LeftUpLeg", 0, 0.1f, 0.95f}, {"mixamorig:LeftLeg", 10, 0.1f, 0.5f}, {"mixamorig:LeftFoot", 11, 0.1f, 0.08f},
        {"mixamorig:LeftToe", 12, 0.1f, 0.0f},
    };
    std::vector<Bone> out;
    for (const B& b : t) { Bone x; x.name = b.n; x.parent = b.p; x.position = Vector3(b.x, b.y + lift, 0); out.push_back(x); }
    return out;
}
}

TEST(Ragdoll, RolesFromCommonNamingConventions)
{
    EXPECT_EQ(roleOfBone("mixamorig:LeftForeArm"), Role::Elbow);
    EXPECT_EQ(roleOfBone("mixamorig:LeftArm"), Role::UpperArm);
    EXPECT_EQ(roleOfBone("mixamorig:LeftUpLeg"), Role::Hip);
    EXPECT_EQ(roleOfBone("mixamorig:LeftLeg"), Role::Knee);
    EXPECT_EQ(roleOfBone("thigh_l"), Role::Hip);
    EXPECT_EQ(roleOfBone("calf_r"), Role::Knee);
    EXPECT_EQ(roleOfBone("Bip01 Head"), Role::Head);
    EXPECT_EQ(roleOfBone("mixamorig:Hips"), Role::Root);
    EXPECT_EQ(roleOfBone("frobnicator"), Role::Other);
}

TEST(Ragdoll, BuildsCapsulesAndJointsAndSkipsTinyBones)
{
    Rig r = build(humanoid());
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    EXPECT_GE(r.bodies.size(), 8u);
    EXPECT_EQ(r.joints.size(), r.bodies.size() - 1); // every body but the root is jointed
    float mass = 0; for (auto& b : r.bodies) { EXPECT_EQ(b.shape, PhysicsSim::ShapeType::Capsule); mass += b.mass; }
    EXPECT_NEAR(mass, 70.0f, 3.0f);
    // The finger / toe / head-top leaf bones get no body but follow an ancestor.
    for (size_t i = 0; i < humanoid().size(); ++i) EXPECT_GE(r.bodyOfBone[i], 0) << i;
    int hinges = 0; for (auto& j : r.joints) hinges += j.type == PhysicsSim::JointType::Hinge;
    EXPECT_EQ(hinges, 2); // elbow + knee
}

TEST(Ragdoll, StartPoseRoundTripsThroughWorldAndLocal)
{
    const std::vector<Bone> bones = humanoid();
    Rig r = build(bones);
    ASSERT_TRUE(r.ok());
    PhysicsSim::Frame f;
    for (auto& b : r.bodies) { f.position.push_back(b.position); f.orientation.push_back(b.orientation); }
    const auto world = worldPoses(r, bones, f);
    for (size_t i = 0; i < bones.size(); ++i) {
        EXPECT_NEAR((world[i].position - bones[i].position).length(), 0.0f, 1e-4f) << bones[i].name.toStdString();
        EXPECT_NEAR(world[i].orientation.Norm(), 1.0f, 1e-4f);
    }
    const auto local = toLocal(bones, world);
    EXPECT_NEAR(local[7].position.length(), (bones[7].position - bones[6].position).length(), 1e-4f);
}

TEST(Ragdoll, RejectsBadSkeletons)
{
    EXPECT_FALSE(build({}).ok());
    std::vector<Bone> bad = humanoid(); bad[1].parent = 5; // parent after child
    EXPECT_FALSE(build(bad).ok());
}

#ifdef ENABLE_BULLET
TEST(Ragdoll, FallsToTheGroundAndStaysInOnePieceAndLimbsKeepTheirLengths)
{
    const std::vector<Bone> bones = humanoid(0.3f);
    Rig r = build(bones);
    ASSERT_TRUE(r.ok());
    PhysicsSim::Body ground; ground.name = "ground"; ground.type = PhysicsSim::BodyType::Static;
    ground.halfExtents = Vector3(20, 0.5f, 20); ground.position = Vector3(0, -0.5f, 0);
    std::vector<PhysicsSim::Body> bodies = r.bodies;
    bodies.push_back(ground);
    PhysicsSim::Settings s; s.frames = 120; s.fps = 30;
    PhysicsSim::Result sim = PhysicsSim::simulate(bodies, r.joints, s);
    ASSERT_TRUE(sim.ok()) << sim.error.toStdString();
    PhysicsSim::Frame last = sim.frames.back();
    last.position.resize(r.bodies.size()); last.orientation.resize(r.bodies.size());
    const auto world = worldPoses(r, bones, last);
    float minY = 1e9f; for (auto& w : world) minY = std::min(minY, w.position.y);
    EXPECT_GT(minY, -0.1f);   // nothing fell through the floor
    EXPECT_LT(world[0].position.y, 0.6f); // the hips came down from 1.3 m
    const auto local = toLocal(bones, world);
    for (size_t i = 1; i < bones.size(); ++i)
        EXPECT_NEAR(local[i].position.length(), (bones[i].position - bones[size_t(bones[i].parent)].position).length(), 0.03f) << bones[i].name.toStdString();
}
#endif

TEST(Ragdoll, JointRangeIsWidenedToWhatTheRigsClipsActuallyDo)
{
    const std::vector<Bone> bones = humanoid();
    Config plain;
    const Rig base = build(bones, plain);
    Config observed;
    observed.observedAngle.assign(bones.size(), 0.0f);
    int upperArm = -1;
    for (size_t i = 0; i < bones.size(); ++i) if (bones[i].name == "mixamorig:LeftArm") upperArm = int(i);
    ASSERT_GE(upperArm, 0);
    observed.observedAngle[size_t(upperArm)] = 2.0f; // the clips raise the arm 2 rad
    const Rig wide = build(bones, observed);
    ASSERT_TRUE(base.ok() && wide.ok());
    auto swing = [&](const Rig& r) {
        for (const auto& j : r.joints) if (j.name == "mixamorig:LeftArm") return j.swing1;
        return -1.0f;
    };
    EXPECT_NEAR(swing(base), 1.2f, 1e-4f);
    EXPECT_NEAR(swing(wide), 2.4f, 1e-4f); // 2.0 * 1.2
    // a bone the clips never move keeps its table range
    auto neck = [&](const Rig& r) { for (const auto& j : r.joints) if (j.name == "mixamorig:Neck") return j.swing1; return -1.0f; };
    EXPECT_NEAR(neck(wide), neck(base), 1e-5f);
}
