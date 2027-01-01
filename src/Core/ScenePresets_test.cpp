#include "ScenePresets.h"
#include <gtest/gtest.h>

using namespace QtMesh;

namespace {
QJsonObject sceneWith(const QJsonObject &extra)
{
    QJsonObject scene{{"version", 1}, {"fps", 24},
                      {"objects", QJsonArray{QJsonObject{{"id", "a"}}, QJsonObject{{"id", "b"}}, QJsonObject{{"id", "c"}}}},
                      {"lightTracks", QJsonArray{QJsonObject{{"id", "glow"}, {"type", "point"},
                          {"keys", QJsonArray{QJsonObject{{"frame", 0}, {"position", QJsonArray{0, 1, 0}},
                                                          {"color", QJsonArray{0.2, 0.6, 1.0}}, {"range", 6}}}}}}}};
    for (auto it = extra.begin(); it != extra.end(); ++it) scene[it.key()] = it.value();
    return scene;
}

QJsonObject object(const QJsonObject &scene, const QString &id)
{
    for (const auto &v : scene["objects"].toArray())
        if (v.toObject()["id"] == id) return v.toObject();
    return {};
}
}

TEST(ScenePresets, SceneWithoutShorthandIsUnchanged)
{
    const auto scene = sceneWith({});
    QJsonObject out;
    EXPECT_TRUE(expandScene(scene, out).isEmpty());
    EXPECT_EQ(out, scene);
}

TEST(ScenePresets, TracksApplyToGroupsWithStagger)
{
    const auto scene = sceneWith({{"groups", QJsonObject{{"robots", QJsonArray{"a", "b"}}}},
        {"tracks", QJsonArray{QJsonObject{{"targets", "@robots"}, {"stagger", 0.5},
            {"materialKeys", QJsonArray{QJsonObject{{"frame", 10}, {"emission", QJsonArray{1, 0, 0}}}}}}}}});
    QJsonObject out;
    ASSERT_TRUE(expandScene(scene, out).isEmpty());
    EXPECT_FALSE(out.contains("tracks"));
    EXPECT_FALSE(out.contains("groups"));
    EXPECT_EQ(object(out, "a")["materialKeys"].toArray()[0].toObject()["frame"].toInt(), 10);
    EXPECT_EQ(object(out, "b")["materialKeys"].toArray()[0].toObject()["frame"].toInt(), 22); // + 0.5 s
    EXPECT_FALSE(object(out, "c").contains("materialKeys"));
}

TEST(ScenePresets, UnknownTargetsAndTypesAreErrors)
{
    QJsonObject out;
    EXPECT_FALSE(expandScene(sceneWith({{"tracks", QJsonArray{QJsonObject{{"targets", "zzz"}}}}}), out).isEmpty());
    EXPECT_FALSE(expandScene(sceneWith({{"tracks", QJsonArray{QJsonObject{{"targets", "@none"}}}}}), out).isEmpty());
    EXPECT_FALSE(expandScene(sceneWith({{"presets", QJsonArray{QJsonObject{{"type", "explode"}, {"targets", "a"},
                                                                            {"frame", 1}}}}}), out).isEmpty());
}

TEST(ScenePresets, FlickerIsSeededAndEndsAsRequested)
{
    auto make = [](int seed, const char *end) {
        return sceneWith({{"presets", QJsonArray{QJsonObject{{"type", "flicker"}, {"targets", "a"}, {"frame", 24},
            {"duration", 1.0}, {"seed", seed}, {"end", end}, {"color", QJsonArray{0, 0.5, 1}}, {"emission", 2}}}}});
    };
    QJsonObject one, two, reseeded, other;
    ASSERT_TRUE(expandScene(make(3, "off"), one).isEmpty());
    ASSERT_TRUE(expandScene(make(3, "off"), two).isEmpty());
    ASSERT_TRUE(expandScene(make(4, "off"), reseeded).isEmpty());   // only the seed differs
    ASSERT_TRUE(expandScene(make(4, "on"), other).isEmpty());
    const auto keys = object(one, "a")["materialKeys"].toArray();
    EXPECT_EQ(keys, object(two, "a")["materialKeys"].toArray());
    EXPECT_NE(keys, object(reseeded, "a")["materialKeys"].toArray());
    ASSERT_GT(keys.size(), 3);
    double rgb[3];
    ASSERT_TRUE(sampleKeyedVector(keys, "emission", 24, rgb));
    EXPECT_DOUBLE_EQ(rgb[2], 2.0);
    ASSERT_TRUE(sampleKeyedVector(keys, "emission", 100, rgb));
    EXPECT_DOUBLE_EQ(rgb[2], 0.0);
    ASSERT_TRUE(sampleKeyedVector(object(other, "a")["materialKeys"].toArray(), "emission", 100, rgb));
    EXPECT_DOUBLE_EQ(rgb[2], 2.0);
}

TEST(ScenePresets, PowerDownFreezesAndPowerUpResumes)
{
    const auto scene = sceneWith({{"presets", QJsonArray{
        QJsonObject{{"type", "powerDown"}, {"targets", QJsonArray{"a", "light:glow"}}, {"frame", 24}, {"duration", 0.5}},
        QJsonObject{{"type", "powerUp"}, {"targets", "a"}, {"frame", 72}, {"duration", 0.5}, {"color", QJsonArray{1, 0, 0}}}}}});
    QJsonObject out;
    ASSERT_TRUE(expandScene(scene, out).isEmpty());
    const auto a = object(out, "a");
    const auto speed = a["speedKeys"].toArray();
    EXPECT_DOUBLE_EQ(sampleKeyedScalar(speed, "speed", 40, 1), 0.0);
    EXPECT_DOUBLE_EQ(sampleKeyedScalar(speed, "speed", 90, 1), 1.0);
    // Clip time stops advancing while frozen.
    const double t1 = integratedSpeed(speed, 1, 40, 24), t2 = integratedSpeed(speed, 1, 60, 24);
    EXPECT_NEAR(t1, t2, 1e-9);
    double rgb[3];
    ASSERT_TRUE(sampleKeyedVector(a["materialKeys"].toArray(), "emission", 90, rgb));
    EXPECT_DOUBLE_EQ(rgb[0], 1.0);
    // The light keeps its position and fades its colour to black.
    const auto lamp = out["lightTracks"].toArray()[0].toObject()["keys"].toArray();
    ASSERT_GE(lamp.size(), 2);
    EXPECT_EQ(lamp.last().toObject()["position"].toArray().size(), 3);
    ASSERT_TRUE(sampleKeyedVector(lamp, "color", 60, rgb));
    EXPECT_DOUBLE_EQ(rgb[2], 0.0);
}

TEST(ScenePresets, SequentialActivationIsStaggered)
{
    const auto scene = sceneWith({{"presets", QJsonArray{QJsonObject{{"type", "activate"}, {"targets", QJsonArray{"a", "b", "c"}},
        {"frame", 0}, {"duration", 0.25}, {"stagger", 0.5}, {"color", QJsonArray{1, 0.1, 0}}, {"emission", 3}}}}});
    QJsonObject out;
    ASSERT_TRUE(expandScene(scene, out).isEmpty());
    double rgb[3];
    sampleKeyedVector(object(out, "c")["materialKeys"].toArray(), "emission", 20, rgb);
    EXPECT_DOUBLE_EQ(rgb[0], 0.0); // c starts at frame 24
    sampleKeyedVector(object(out, "a")["materialKeys"].toArray(), "emission", 20, rgb);
    EXPECT_DOUBLE_EQ(rgb[0], 3.0);
}

TEST(ScenePresets, SpeedIntegrationAndVisibility)
{
    EXPECT_DOUBLE_EQ(integratedSpeed({}, 0.5, 48, 24), 1.0);
    const QJsonArray ramp{QJsonObject{{"frame", 0}, {"speed", 1}}, QJsonObject{{"frame", 24}, {"speed", 0}}};
    EXPECT_DOUBLE_EQ(integratedSpeed(ramp, 1, 24, 24), 0.5); // triangle area
    EXPECT_DOUBLE_EQ(integratedSpeed(ramp, 1, 48, 24), 0.5); // held at zero
    const QJsonArray vis{QJsonObject{{"frame", 10}, {"visible", false}}, QJsonObject{{"frame", 20}, {"visible", true}}};
    EXPECT_TRUE(sampleVisibility(vis, 5, true));
    EXPECT_FALSE(sampleVisibility(vis, 15, true));
    EXPECT_TRUE(sampleVisibility(vis, 25, false));
}

TEST(ScenePresets, StepKeysSwitchInsteadOfBlending)
{
    const QJsonArray keys{QJsonObject{{"frame", 0}, {"color", QJsonArray{0, 0, 0}}},
                          QJsonObject{{"frame", 10}, {"color", QJsonArray{1, 1, 1}}, {"step", true}},
                          QJsonObject{{"frame", 20}, {"color", QJsonArray{0, 0, 0}}}};
    double rgb[3];
    sampleKeyedVector(keys, "color", 9, rgb);
    EXPECT_DOUBLE_EQ(rgb[0], 0.0);
    sampleKeyedVector(keys, "color", 15, rgb);
    EXPECT_DOUBLE_EQ(rgb[0], 0.5);
}

TEST(ScenePresets, ReadingDefaultsNeverAddsFieldsToTargets)
{
    // A power cycle on a prop (no "speed") must not leave "speed": null behind,
    // which the scene validator would reject.
    const auto scene = sceneWith({{"presets", QJsonArray{
        QJsonObject{{"type", "powerDown"}, {"targets", "a"}, {"frame", 0}},
        QJsonObject{{"type", "powerUp"}, {"targets", "a"}, {"frame", 30}}}}});
    QJsonObject out;
    ASSERT_TRUE(expandScene(scene, out).isEmpty());
    EXPECT_FALSE(object(out, "a").contains("speed"));
}

TEST(ScenePresets, CyclicGroupsAreRejectedNotRecursed)
{
    QJsonObject out;
    auto self = sceneWith({{"groups", QJsonObject{{"units", QJsonArray{"@units"}}}},
                           {"tracks", QJsonArray{QJsonObject{{"targets", "@units"}}}}});
    EXPECT_TRUE(expandScene(self, out).contains("refers to itself"));
    auto mutual = sceneWith({{"groups", QJsonObject{{"x", QJsonArray{"a", "@y"}}, {"y", QJsonArray{"@x"}}}},
                             {"tracks", QJsonArray{QJsonObject{{"targets", "@x"}}}}});
    EXPECT_TRUE(expandScene(mutual, out).contains("refers to itself"));
    // A group used twice side by side is not a cycle.
    auto twice = sceneWith({{"groups", QJsonObject{{"x", QJsonArray{"a"}}, {"y", QJsonArray{"@x", "@x"}}}},
                            {"tracks", QJsonArray{QJsonObject{{"targets", "@y"}}}}});
    EXPECT_TRUE(expandScene(twice, out).isEmpty());
}

TEST(ScenePresets, HugePresetsAreRefusedBeforeExpanding)
{
    QJsonObject out;
    auto pulse = sceneWith({{"presets", QJsonArray{QJsonObject{{"type", "pulse"}, {"targets", "a"}, {"frame", 0},
        {"duration", 1000000.0}, {"period", 1.0 / 12}}}}});
    EXPECT_FALSE(expandScene(pulse, out).isEmpty());
    auto flicker = sceneWith({{"presets", QJsonArray{QJsonObject{{"type", "flicker"}, {"targets", "a"}, {"frame", 0},
        {"duration", 3600.0}}}}});
    EXPECT_FALSE(expandScene(flicker, out).isEmpty());
}

TEST(ScenePresets, StaggerFollowsAuthoredOrderAcrossLights)
{
    const auto scene = sceneWith({{"presets", QJsonArray{QJsonObject{{"type", "activate"},
        {"targets", QJsonArray{"light:glow", "a"}}, {"frame", 0}, {"duration", 0.25}, {"stagger", 1.0},
        {"color", QJsonArray{1, 0, 0}}}}}});
    QJsonObject out;
    ASSERT_TRUE(expandScene(scene, out).isEmpty());
    // The light is first (frame 0), the object second (frame 24).
    EXPECT_EQ(object(out, "a")["materialKeys"].toArray().first().toObject()["frame"].toInt(), 24);
}

TEST(ScenePresets, FlickerTimingFollowsTheSceneRate)
{
    auto make = [](int fps) {
        auto s = sceneWith({{"presets", QJsonArray{QJsonObject{{"type", "flicker"}, {"targets", "a"}, {"frame", 0},
            {"duration", 2.0}, {"seed", 5}}}}});
        s["fps"] = fps;
        return s;
    };
    QJsonObject slow, fast;
    ASSERT_TRUE(expandScene(make(24), slow).isEmpty());
    ASSERT_TRUE(expandScene(make(60), fast).isEmpty());
    // The same seed switches the same number of times per second at either rate.
    const int a = object(slow, "a")["materialKeys"].toArray().size();
    const int b = object(fast, "a")["materialKeys"].toArray().size();
    EXPECT_NEAR(a, b, 2);
}

TEST(ScenePresets, ColourPresetsKeepAMovingLightsPath)
{
    auto scene = sceneWith({{"presets", QJsonArray{QJsonObject{{"type", "powerDown"}, {"targets", "light:glow"},
        {"frame", 12}, {"duration", 0.5}}}}});
    auto lights = scene["lightTracks"].toArray();
    auto glow = lights[0].toObject();
    glow["keys"] = QJsonArray{QJsonObject{{"frame", 0}, {"position", QJsonArray{0, 1, 0}}, {"color", QJsonArray{1, 1, 1}}},
                              QJsonObject{{"frame", 24}, {"position", QJsonArray{24, 1, 0}}, {"color", QJsonArray{1, 1, 1}}}};
    lights[0] = glow;
    scene["lightTracks"] = lights;
    QJsonObject out;
    ASSERT_TRUE(expandScene(scene, out).isEmpty());
    double p[3];
    ASSERT_TRUE(sampleKeyedVector(out["lightTracks"].toArray()[0].toObject()["keys"].toArray(), "position", 12, p));
    EXPECT_NEAR(p[0], 12.0, 1e-9);
}
