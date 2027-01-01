#include "AnimDiagnostics.h"
#include <gtest/gtest.h>
#include <cmath>

using namespace AnimDiagnostics;

namespace {
BoneTrack swing(const QString &bone, double degrees, int samples = 16)
{
    BoneTrack t;
    t.bone = bone;
    t.tracked = true;
    for (int i = 0; i < samples; ++i) {
        const double a = degrees * std::sin(6.2831853 * i / samples) / 2 * 3.14159265 / 180;
        Sample s;
        s.rotation = {float(std::cos(a / 2)), float(std::sin(a / 2)), 0, 0};
        t.samples.append(s);
    }
    return t;
}
}

TEST(AnimDiagnostics, RegionsFollowCommonRigNames)
{
    EXPECT_EQ(regionOf("mixamorig:LeftUpLeg"), Region::Leg);
    EXPECT_EQ(regionOf("RightForeArm"), Region::Arm);
    EXPECT_EQ(regionOf("LeftHandIndex2"), Region::Hand);
    EXPECT_EQ(regionOf("Spine2"), Region::Spine);
    EXPECT_EQ(regionOf("Hips"), Region::Root);
    EXPECT_EQ(regionOf("Head"), Region::Head);
}

TEST(AnimDiagnostics, FlagsLegsWalkingUnderAFrozenUpperBody)
{
    Clip carry;
    carry.name = "Run";
    carry.length = 0.6;
    carry.bones = {swing("LeftUpLeg", 60), swing("RightUpLeg", 60), swing("LeftArm", 8), swing("Spine1", 4),
                   BoneTrack{"Jaw", false, {}}};
    const auto r = analyze(carry);
    EXPECT_TRUE(r.rigidUpperBody);
    EXPECT_NEAR(r.lowerMotion, 60, 2);
    EXPECT_TRUE(r.untracked.contains("Jaw"));
    EXPECT_FALSE(r.warnings.isEmpty());
    Clip walk = carry;
    walk.bones = {swing("LeftUpLeg", 50), swing("LeftArm", 35), swing("Spine1", 10)};
    EXPECT_FALSE(analyze(walk).rigidUpperBody);
}

TEST(AnimDiagnostics, ReportsConstantScaledAndTranslatedChannels)
{
    Clip clip;
    clip.name = "Odd";
    auto still = swing("Neck", 0);
    auto stretched = swing("LeftArm", 20);
    stretched.samples[3].scale = {1.4f, 1, 1};
    auto sliding = swing("LeftForeArm", 20);
    sliding.samples[5].translation = {0.3f, 0, 0};
    auto root = swing("Hips", 5);
    root.samples[7].translation = {0, 0, 1.2f};
    clip.bones = {still, stretched, sliding, root};
    const auto r = analyze(clip);
    EXPECT_TRUE(r.constant.contains("Neck"));
    EXPECT_TRUE(r.scaled.contains("LeftArm"));
    EXPECT_TRUE(r.translated.contains("LeftForeArm"));
    EXPECT_FALSE(r.translated.contains("Hips"));
    EXPECT_NEAR(r.rootTravel, 1.2, 1e-5);
    EXPECT_TRUE(r.toJson().contains("rigidUpperBody"));
}

TEST(AnimDiagnostics, NamespacesDoNotDecideTheRegion)
{
    EXPECT_EQ(regionOf("Armature:LeftUpLeg"), Region::Leg);   // not "arm" from Armature
    EXPECT_EQ(regionOf("Rig:Root"), Region::Root);
    EXPECT_EQ(regionOf("Armature|Spine"), Region::Spine);
}

TEST(AnimDiagnostics, RootTravelIsTheSampledRange)
{
    BoneTrack hips;
    hips.bone = "Hips";
    hips.tracked = true;
    for (float x : {0.f, 1.f, -1.f, 0.f}) {
        Sample s;
        s.translation = {x, 0, 0};
        hips.samples.append(s);
    }
    Clip clip;
    clip.name = "Sway";
    clip.length = 1;
    clip.bones = {hips};
    EXPECT_DOUBLE_EQ(analyze(clip).rootTravel, 2.0);
}

TEST(AnimDiagnostics, AScaleOnlyTrackIsNotConstant)
{
    BoneTrack grow;
    grow.bone = "Prop";
    grow.tracked = true;
    for (float k : {1.f, 1.2f, 1.4f}) {
        Sample s;
        s.scale = {k, k, k};
        grow.samples.append(s);
    }
    Clip clip;
    clip.name = "Grow";
    clip.length = 1;
    clip.bones = {grow};
    const auto r = analyze(clip);
    EXPECT_FALSE(r.constant.contains("Prop"));
    EXPECT_TRUE(r.scaled.contains("Prop"));
}
