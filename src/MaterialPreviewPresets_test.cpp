#include <gtest/gtest.h>

#include "MaterialPreviewPresets.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QDir>
#include <QStandardPaths>

using namespace MaterialPreview;

namespace {

// A PBR-ish material: pass 0 with base/normal/rough/metal/ao/emissive, plus an
// outline pass 1.
void fixture(QVector<PassInfo>& passes, QVector<UnitInfo>& units)
{
    passes = {{0, false}, {1, true}};
    units = {{0, 0, Role::BaseColor}, {0, 1, Role::Normal}, {0, 2, Role::Roughness},
             {0, 3, Role::Metallic},  {0, 4, Role::AO},     {0, 5, Role::Emissive}};
}

Preset byId(const QString& id)
{
    Preset p;
    EXPECT_TRUE(findPreset(id, p)) << id.toStdString();
    return p;
}

} // namespace

TEST(MaterialPreviewPresets, BundledCatalogue)
{
    const QStringList want = {"default", "albedo_only", "clay", "lit_grey", "pbr_sans_normal",
                              "emissive_only", "roughness_preview", "normal_isolate", "metallic_isolate",
                              "ao_isolate", "toon_outline_off"};
    QStringList got;
    for (const Preset& p : bundledPresets()) {
        got << p.id;
        EXPECT_TRUE(p.bundled);
        EXPECT_TRUE(p.isValid());
    }
    EXPECT_EQ(got, want);
}

TEST(MaterialPreviewPresets, DefaultTurnsNothingOff)
{
    QVector<PassInfo> passes; QVector<UnitInfo> units; fixture(passes, units);
    EXPECT_TRUE(resolve(byId("default"), passes, units).isEmpty());
}

TEST(MaterialPreviewPresets, AlbedoOnlyKeepsOnlyBaseColour)
{
    QVector<PassInfo> passes; QVector<UnitInfo> units; fixture(passes, units);
    const Toggles t = resolve(byId("albedo_only"), passes, units);
    EXPECT_TRUE(t.tusEnabled(0, 0));
    for (int u = 1; u <= 5; ++u) EXPECT_FALSE(t.tusEnabled(0, u)) << u;
    EXPECT_TRUE(t.passesOff.isEmpty());
}

TEST(MaterialPreviewPresets, ClayAndLitGreyTurnEverythingOffAndAgree)
{
    QVector<PassInfo> passes; QVector<UnitInfo> units; fixture(passes, units);
    const Toggles clay = resolve(byId("clay"), passes, units);
    EXPECT_EQ(clay.tusOff.size(), units.size());
    const Toggles grey = resolve(byId("lit_grey"), passes, units);
    EXPECT_EQ(clay.tusOff, grey.tusOff);
}

TEST(MaterialPreviewPresets, PbrSansNormalTurnsOnlyNormalOff)
{
    QVector<PassInfo> passes; QVector<UnitInfo> units; fixture(passes, units);
    const Toggles t = resolve(byId("pbr_sans_normal"), passes, units);
    ASSERT_EQ(t.tusOff.size(), 1);
    EXPECT_FALSE(t.tusEnabled(0, 1));
}

TEST(MaterialPreviewPresets, EmissiveOnlyKeepsOnlyEmissive)
{
    QVector<PassInfo> passes; QVector<UnitInfo> units; fixture(passes, units);
    const Toggles t = resolve(byId("emissive_only"), passes, units);
    EXPECT_TRUE(t.tusEnabled(0, 5));
    EXPECT_EQ(t.tusOff.size(), 5);
}

TEST(MaterialPreviewPresets, RoughnessPreviewTurnsBaseColourOff)
{
    QVector<PassInfo> passes; QVector<UnitInfo> units; fixture(passes, units);
    const Toggles t = resolve(byId("roughness_preview"), passes, units);
    ASSERT_EQ(t.tusOff.size(), 1);
    EXPECT_FALSE(t.tusEnabled(0, 0));
}

TEST(MaterialPreviewPresets, ToonOutlineOffTurnsOnlyOutlinePassesOff)
{
    QVector<PassInfo> passes; QVector<UnitInfo> units; fixture(passes, units);
    const Toggles t = resolve(byId("toon_outline_off"), passes, units);
    EXPECT_FALSE(t.passEnabled(1));
    EXPECT_TRUE(t.passEnabled(0));
    EXPECT_TRUE(t.tusOff.isEmpty());
}

TEST(MaterialPreviewPresets, OutlineHeuristic)
{
    EXPECT_TRUE(isOutlinePass("toon_outline", 1, false));
    EXPECT_TRUE(isOutlinePass("Silhouette", 0, false));
    EXPECT_TRUE(isOutlinePass("", 2, true));         // inverted hull, not the first pass
    EXPECT_FALSE(isOutlinePass("", 0, true));        // a first pass culling front faces is just a mesh
    EXPECT_FALSE(isOutlinePass("base", 1, false));
}

TEST(MaterialPreviewPresets, PatternRoundTripThroughJson)
{
    QVector<PassInfo> passes; QVector<UnitInfo> units; fixture(passes, units);
    Toggles t;
    t.tusOff.insert({0, 1});
    t.tusOff.insert({0, 4});
    t.passesOff.insert(1);
    const Preset p = presetFromPattern("My Pattern!", t, units);
    EXPECT_EQ(p.id, "my_pattern");
    Preset back;
    ASSERT_TRUE(fromJson(toJson(p), back));
    // Replaying the saved preset on the same material gives the same toggles.
    EXPECT_EQ(resolve(back, passes, units).tusOff, t.tusOff);
    EXPECT_EQ(resolve(back, passes, units).passesOff, t.passesOff);
}

TEST(MaterialPreviewPresets, FromJsonRejectsUnknownModeRoleAndSchema)
{
    Preset ok = byId("clay"), out;
    QJsonObject o = toJson(ok);
    EXPECT_TRUE(fromJson(o, out));
    QJsonObject badMode = o; badMode["tusMode"] = "explode";
    EXPECT_FALSE(fromJson(badMode, out));
    QJsonObject badRole = o; badRole["roles"] = QJsonArray{"sparkle"};
    EXPECT_FALSE(fromJson(badRole, out));
    QJsonObject badSchema = o; badSchema["schema"] = "other";
    EXPECT_FALSE(fromJson(badSchema, out));
}

TEST(MaterialPreviewPresets, SlugNeverEmpty)
{
    EXPECT_EQ(slugFor("  Hello World "), "hello_world");
    EXPECT_EQ(slugFor("!!!"), "preset");
}

TEST(MaterialPreviewPresets, SaveListDeleteCustomAndRefuseBundledId)
{
    QStandardPaths::setTestModeEnabled(true);
    ASSERT_NE(QCoreApplication::instance(), nullptr);
    const QString dir = customPresetsDirectory();
    ASSERT_FALSE(dir.isEmpty());

    Preset p;
    p.label = "ZZ Unit Test Preset";
    p.tusMode = Preset::TusMode::OffRoles;
    p.roles.insert(static_cast<int>(Role::Normal));
    EXPECT_EQ(saveCustomPreset(p), QString());

    Preset found;
    ASSERT_TRUE(findPreset("zz_unit_test_preset", found));
    EXPECT_FALSE(found.bundled);
    EXPECT_TRUE(found.roles.contains(static_cast<int>(Role::Normal)));

    // A built-in name is refused and the built-in is untouched.
    Preset clash;
    clash.label = "Clay";
    EXPECT_FALSE(saveCustomPreset(clash).isEmpty());
    EXPECT_FALSE(deleteCustomPreset("clay"));
    EXPECT_TRUE(byId("clay").bundled);

    EXPECT_TRUE(deleteCustomPreset("zz_unit_test_preset"));
    EXPECT_FALSE(findPreset("zz_unit_test_preset", found));
    EXPECT_FALSE(saveCustomPreset(Preset{}).isEmpty());   // empty label
}

TEST(MaterialPreviewPresets, PaintChannelsMapToTheirIsolatePreset)
{
    EXPECT_EQ(presetIdForPaintChannel("basecolor"), "albedo_only");
    EXPECT_EQ(presetIdForPaintChannel("normal"), "normal_isolate");
    EXPECT_EQ(presetIdForPaintChannel("height"), "normal_isolate");
    EXPECT_EQ(presetIdForPaintChannel("roughness"), "roughness_preview");
    EXPECT_EQ(presetIdForPaintChannel("metallic"), "metallic_isolate");
    EXPECT_EQ(presetIdForPaintChannel("ao"), "ao_isolate");
    EXPECT_EQ(presetIdForPaintChannel("emissive"), "emissive_only");
    EXPECT_EQ(presetIdForPaintChannel("vertexcolor"), "clay");
    EXPECT_TRUE(presetIdForPaintChannel("smartselect").isEmpty());
    // Every mapped id must exist as a bundled preset.
    for (const char* c : {"basecolor", "normal", "roughness", "metallic", "ao", "emissive", "vertexcolor"}) {
        Preset p;
        EXPECT_TRUE(findPreset(presetIdForPaintChannel(c), p)) << c;
    }
}

TEST(MaterialPreviewPresets, NormalIsolateKeepsNormalAndAoOnly)
{
    QVector<PassInfo> passes; QVector<UnitInfo> units; fixture(passes, units);
    Preset p;
    ASSERT_TRUE(findPreset("normal_isolate", p));
    const Toggles t = resolve(p, passes, units);
    for (const UnitInfo& u : units) {
        const bool off = t.tusOff.contains({u.pass, u.unit});
        if (u.role == Role::Normal) EXPECT_FALSE(off);
        if (u.role == Role::BaseColor || u.role == Role::Roughness) EXPECT_TRUE(off);
    }
}

TEST(MaterialPreviewPresets, OnlyAlbedoOnlySwitchesIblOffAndItSurvivesAJsonRoundTrip)
{
    QVector<PassInfo> passes; QVector<UnitInfo> units; fixture(passes, units);
    for (const Preset& p : bundledPresets())
        EXPECT_EQ(resolve(p, passes, units).iblOff, p.id == "albedo_only") << p.id.toStdString();

    Preset custom;
    custom.id = "zz_ibl_roundtrip"; custom.label = "zz ibl roundtrip"; custom.iblOff = true;
    Preset back;
    ASSERT_TRUE(fromJson(toJson(custom), back));
    EXPECT_TRUE(back.iblOff);
    EXPECT_FALSE(Toggles{}.iblOff);
    Toggles a, b; b.iblOff = true;
    EXPECT_NE(a, b);
    EXPECT_FALSE(b.isEmpty());   // "IBL off" alone is a preview state
}

TEST(MaterialPreviewPresets, TwoNamesWithTheSameSlugNeverOverwriteEachOther)
{
    Preset a;
    a.label = "ZZ Slug Test!"; a.tusMode = Preset::TusMode::OffRoles; a.roles.insert(static_cast<int>(Role::Normal));
    ASSERT_TRUE(saveCustomPreset(a).isEmpty());
    Preset b = a;
    b.label = "zz slug test";                      // same slug, different label
    b.roles = {static_cast<int>(Role::Roughness)};
    EXPECT_FALSE(saveCustomPreset(b).isEmpty());   // refused, the first one survives
    Preset found;
    ASSERT_TRUE(findPreset(slugFor(a.label), found));
    EXPECT_EQ(found.label, a.label);
    EXPECT_TRUE(found.roles.contains(static_cast<int>(Role::Normal)));
    EXPECT_TRUE(saveCustomPreset(a).isEmpty());    // the same label may update itself
    EXPECT_TRUE(deleteCustomPreset(slugFor(a.label)));
}
