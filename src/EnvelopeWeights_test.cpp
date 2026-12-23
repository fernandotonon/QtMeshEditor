#include <gtest/gtest.h>

#include "EnvelopeWeights.h"

#include <cmath>
#include <vector>

using namespace EnvelopeWeights;

namespace {

// Three bones along Y: Hip(0) → Knee(1) → Ankle(2), unit-length segments.
std::vector<BoneSegment> threeBoneChain()
{
    return {
        { 0, 0, 0, 0, 1, 0 },
        { 0, 1, 0, 0, 2, 0 },
        { 0, 2, 0, 0, 3, 0 },
    };
}

std::vector<BoneEnvelope> uniformEnvelopes(std::size_t n, double inner, double outer)
{
    return std::vector<BoneEnvelope>(n, BoneEnvelope{ inner, inner, outer });
}

} // namespace

TEST(EnvelopeWeightsMath, DistanceAndInnerRadiusAlongBone)
{
    const BoneSegment seg { 0, 0, 0, 0, 2, 0 };
    double t = -1;
    EXPECT_NEAR(distSqToSegment(1, 1, 0, seg, &t), 1.0, 1e-9);
    EXPECT_NEAR(t, 0.5, 1e-9);

    BoneEnvelope env { 0.1, 0.3, 0.5 };
    EXPECT_NEAR(innerRadiusAt(env, 0.0), 0.1, 1e-9);
    EXPECT_NEAR(innerRadiusAt(env, 1.0), 0.3, 1e-9);
    EXPECT_NEAR(innerRadiusAt(env, 0.5), 0.2, 1e-9);
}

TEST(EnvelopeWeightsMath, FalloffIsOneInsideAndZeroOutside)
{
    EXPECT_DOUBLE_EQ(weightFromDistance(0.05, 0.1, 0.3, Falloff::Linear), 1.0);
    EXPECT_DOUBLE_EQ(weightFromDistance(0.4, 0.1, 0.3, Falloff::Linear), 0.0);
    const double mid = weightFromDistance(0.2, 0.1, 0.3, Falloff::Linear);
    EXPECT_NEAR(mid, 0.5, 1e-9);
    const double smoothMid = weightFromDistance(0.2, 0.1, 0.3, Falloff::Smooth);
    EXPECT_NEAR(smoothMid, 0.5, 1e-9); // smoothstep(0.5) == 0.5
}

TEST(EnvelopeWeightsCompute, ThreeBoneFixtureWeightsNearestBone)
{
    const auto bones = threeBoneChain();
    const auto envs = uniformEnvelopes(bones.size(), 0.15, 0.45);
    // One vertex beside the middle of each bone.
    const float verts[] = {
        0.05f, 0.5f, 0.f,
        0.05f, 1.5f, 0.f,
        0.05f, 2.5f, 0.f,
    };
    std::vector<VertexWeights> out;
    ASSERT_TRUE(computeWeights(verts, 3, bones, envs, Falloff::Smooth, 4, out));
    ASSERT_EQ(out.size(), 3u);
    for (int v = 0; v < 3; ++v) {
        ASSERT_GE(out[v].count, 1);
        EXPECT_EQ(out[v].boneIndices[0], v) << "vertex " << v;
        EXPECT_NEAR(out[v].weights[0], 1.0, 1e-6);
    }
}

TEST(EnvelopeWeightsCompute, PaintedMaskSkipsVertices)
{
    const auto bones = threeBoneChain();
    const auto envs = uniformEnvelopes(bones.size(), 0.2, 0.5);
    const float verts[] = { 0.f, 0.5f, 0.f, 0.f, 1.5f, 0.f };
    const std::uint8_t painted[] = { 1, 0 };
    std::vector<VertexWeights> out;
    ASSERT_TRUE(computeWeights(verts, 2, bones, envs, Falloff::Linear, 4, out, painted));
    EXPECT_EQ(out[0].count, 0); // skipped — painted
    EXPECT_GE(out[1].count, 1);
}

TEST(EnvelopeWeightsCompute, MaxInfluencesCapsContributors)
{
    // Three overlapping envelopes around one point → all three contribute,
    // but maxInfluences=1 keeps only the strongest.
    const auto bones = threeBoneChain();
    auto envs = uniformEnvelopes(bones.size(), 2.0, 3.0);
    const float verts[] = { 0.f, 1.5f, 0.f };
    std::vector<VertexWeights> out;
    ASSERT_TRUE(computeWeights(verts, 1, bones, envs, Falloff::Linear, 1, out));
    ASSERT_EQ(out[0].count, 1);
    EXPECT_NEAR(out[0].weights[0], 1.0, 1e-9);
}

TEST(EnvelopeWeightsAutoFit, FitsRadiiFromNearbyVerts)
{
    const BoneSegment seg { 0, 0, 0, 0, 2, 0 };
    // Ring of verts at radius 0.2 around the bone midline.
    std::vector<float> verts;
    for (int i = 0; i < 16; ++i) {
        const double a = 6.283185307179586 * i / 16.0;
        verts.push_back(static_cast<float>(std::cos(a) * 0.2));
        verts.push_back(1.0f);
        verts.push_back(static_cast<float>(std::sin(a) * 0.2));
    }
    BoneEnvelope env;
    ASSERT_TRUE(autoFitBone(verts.data(), 16, seg, &env));
    EXPECT_NEAR(env.headRadius, 0.2, 0.05);
    EXPECT_NEAR(env.tailRadius, 0.2, 0.05);
    EXPECT_GT(env.outerRadius, env.headRadius);
}

TEST(EnvelopeWeightsJson, RoundTripsDocument)
{
    Document doc;
    doc.falloff = Falloff::Bezier;
    doc.maxInfluences = 3;
    doc.bones.insert(QStringLiteral("Knee"), BoneEnvelope{ 0.12, 0.08, 0.4 });
    QString error;
    Document back;
    ASSERT_TRUE(fromJson(toJson(doc), &back, &error)) << error.toStdString();
    EXPECT_EQ(back.falloff, Falloff::Bezier);
    EXPECT_EQ(back.maxInfluences, 3);
    EXPECT_NEAR(boneOrDefault(back, QStringLiteral("Knee")).outerRadius, 0.4, 1e-9);
    EXPECT_FALSE(fromJson(QJsonObject{{QStringLiteral("schema"), QStringLiteral("nope")}},
                          &back, &error));
}
