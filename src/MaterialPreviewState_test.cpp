#include <gtest/gtest.h>

#include "MaterialPreviewState.h"
#include "MaterialPreviewPaintLink.h"
#include "HDR/HdrIblRtss.h"
#include "MaterialPreviewPresets.h"
#include "TestHelpers.h"

#include <OgreMaterial.h>
#include <OgreMaterialManager.h>
#include <OgreMaterialSerializer.h>
#include <OgrePass.h>
#include <OgreRoot.h>
#include <OgreTechnique.h>
#include <OgreTextureUnitState.h>

#include <QApplication>
#include <QStandardPaths>
#include <QSignalSpy>
#include <QSettings>

using namespace MaterialPreview;

// ---- pure data -------------------------------------------------------------

TEST(MaterialPreviewRole, CanonicalSlotNamesMapToTheirRole)
{
    EXPECT_EQ(roleFromName("albedo", "x.png", 3), Role::BaseColor);
    EXPECT_EQ(roleFromName("diffuse_map", "", 3), Role::BaseColor);
    EXPECT_EQ(roleFromName("normal_map", "", 0), Role::Normal);
    EXPECT_EQ(roleFromName("roughness", "", 0), Role::Roughness);
    EXPECT_EQ(roleFromName("metallic", "", 0), Role::Metallic);
    EXPECT_EQ(roleFromName("ao", "", 0), Role::AO);
    EXPECT_EQ(roleFromName("emissive", "", 0), Role::Emissive);
}

TEST(MaterialPreviewRole, UnnamedUnitFallsBackOnTextureNameThenPosition)
{
    EXPECT_EQ(roleFromName("", "hero_Normal.png", 2), Role::Normal);
    EXPECT_EQ(roleFromName("", "mystery.png", 0), Role::BaseColor);   // first unit = diffuse
    EXPECT_EQ(roleFromName("", "mystery.png", 1), Role::Unknown);
}

TEST(MaterialPreviewRole, NeutralsAreTheDocumentedValues)
{
    auto eq = [](Rgba c, int r, int g, int b) { return c.r == r && c.g == g && c.b == b && c.a == 255; };
    EXPECT_TRUE(eq(neutralRgba(Role::BaseColor), 255, 255, 255));
    EXPECT_TRUE(eq(neutralRgba(Role::Normal), 128, 128, 255));      // flat tangent-space normal
    EXPECT_TRUE(eq(neutralRgba(Role::Roughness), 128, 128, 128));
    EXPECT_TRUE(eq(neutralRgba(Role::AO), 255, 255, 255));
    EXPECT_TRUE(eq(neutralRgba(Role::Emissive), 0, 0, 0));
    EXPECT_TRUE(eq(neutralRgba(Role::Unknown), 255, 255, 255));
}

TEST(MaterialPreviewToggles, DefaultEnabledAndIndependent)
{
    Toggles t;
    EXPECT_TRUE(t.isEmpty());
    EXPECT_TRUE(t.passEnabled(0));
    t.passesOff.insert(1);
    t.tusOff.insert({0, 2});
    EXPECT_FALSE(t.isEmpty());
    EXPECT_TRUE(t.passEnabled(0));
    EXPECT_FALSE(t.passEnabled(1));
    EXPECT_TRUE(t.tusEnabled(0, 1));
    EXPECT_FALSE(t.tusEnabled(0, 2));
    EXPECT_TRUE(t.tusEnabled(1, 2));   // same unit index, other pass
}

TEST(MaterialPreviewSpec, ParsesPassAndUnitItems)
{
    QVector<SpecOp> ops;
    QString err;
    ASSERT_TRUE(parseSpec(" pass:0=off , TUS:1.2=ON,pass:3=false ", ops, &err)) << err.toStdString();
    ASSERT_EQ(ops.size(), 3);
    EXPECT_TRUE(ops[0].isPass);  EXPECT_EQ(ops[0].pass, 0);  EXPECT_FALSE(ops[0].enabled);
    EXPECT_FALSE(ops[1].isPass); EXPECT_EQ(ops[1].pass, 1);  EXPECT_EQ(ops[1].unit, 2); EXPECT_TRUE(ops[1].enabled);
    EXPECT_EQ(ops[2].pass, 3);   EXPECT_FALSE(ops[2].enabled);
}

TEST(MaterialPreviewSpec, EmptySpecIsValidAndHasNoOps)
{
    QVector<SpecOp> ops;
    EXPECT_TRUE(parseSpec("", ops));
    EXPECT_TRUE(ops.isEmpty());
}

TEST(MaterialPreviewSpec, MalformedItemRejectsTheWholeSpec)
{
    for (const char* bad : {"pass:0", "pass0=off", "pass:x=off", "pass:-1=off", "tus:1=off",
                            "tus:1.x=off", "tus:1.-2=off", "mat:0=off", "pass:0=maybe", "=off"}) {
        QVector<SpecOp> ops;
        QString err;
        EXPECT_FALSE(parseSpec(bad, ops, &err)) << bad;
        EXPECT_FALSE(err.isEmpty()) << bad;
        EXPECT_TRUE(ops.isEmpty()) << bad;
    }
    QVector<SpecOp> ops;     // a good item before a bad one must not survive
    EXPECT_FALSE(parseSpec("pass:0=off,pass:oops=off", ops));
    EXPECT_TRUE(ops.isEmpty());
}

// ---- Ogre-backed -----------------------------------------------------------

class MaterialPreviewStateTests : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_NE(qobject_cast<QApplication*>(QCoreApplication::instance()), nullptr);
        ASSERT_TRUE(tryInitOgre()) << "Ogre init failed (Xvfb/GL required in CI)";   // each suite runs in its own process
        auto& mm = Ogre::MaterialManager::getSingleton();
        m_name = "MPS_Test_Material";
        if (mm.resourceExists(m_name)) mm.remove(m_name);
        m_mat = mm.create(m_name, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
        auto* tech = m_mat->getTechnique(0);
        auto* p0 = tech->getPass(0);
        p0->createTextureUnitState("hero_albedo.png")->setName("albedo");
        p0->createTextureUnitState("hero_n.png")->setName("normal_map");
        p0->createTextureUnitState("hero_r.png")->setName("roughness");
        tech->createPass();   // pass 1
    }
    void TearDown() override {
        MaterialPreviewState::instance()->setEditViewport(nullptr);
        MaterialPreviewState::instance()->forgetViewport(&vpA);
        MaterialPreviewState::instance()->forgetViewport(&vpB);
        MaterialPreviewState::instance()->clearAll();
        // Fatal setup failure (no Ogre) still runs TearDown: never touch a missing manager.
        if (auto* mm = Ogre::MaterialManager::getSingletonPtr())
            if (mm->resourceExists(m_name)) mm->remove(m_name);   // a test may have removed it already
    }

    Ogre::Pass* pass(int i) { return m_mat->getTechnique(0)->getPass(i); }
    std::string tex(int p, int u) { return pass(p)->getTextureUnitState(u)->getTextureName(); }
    QString q() const { return QString::fromStdString(m_name); }

    std::string m_name;
    Ogre::MaterialPtr m_mat;
    int vpA = 0, vpB = 0;   // opaque viewport keys (the real ones are OgreWidgets)
};

TEST_F(MaterialPreviewStateTests, PassOffDisablesWritesAndOnRestoresThem)
{
    auto* s = MaterialPreviewState::instance();
    pass(1)->setDepthWriteEnabled(true);
    ASSERT_TRUE(s->setPassEnabled(q(), 1, false));
    EXPECT_FALSE(pass(1)->getColourWriteEnabled());
    EXPECT_FALSE(pass(1)->getDepthWriteEnabled());
    EXPECT_TRUE(pass(0)->getColourWriteEnabled());          // other pass untouched
    EXPECT_FALSE(s->isPassEnabled(q(), 1));
    EXPECT_TRUE(s->hasPreview(q()));

    ASSERT_TRUE(s->setPassEnabled(q(), 1, true));
    EXPECT_TRUE(pass(1)->getColourWriteEnabled());
    EXPECT_TRUE(pass(1)->getDepthWriteEnabled());
    EXPECT_FALSE(s->hasPreview(q()));                        // nothing left to track
}

TEST_F(MaterialPreviewStateTests, PassOffKeepsAPreexistingDisabledDepthWrite)
{
    auto* s = MaterialPreviewState::instance();
    pass(0)->setDepthWriteEnabled(false);                    // authored that way
    s->setPassEnabled(q(), 0, false);
    s->setPassEnabled(q(), 0, true);
    EXPECT_FALSE(pass(0)->getDepthWriteEnabled());           // not forced on
}

TEST_F(MaterialPreviewStateTests, TextureUnitOffBindsNeutralAndOnRebindsTheOriginal)
{
    auto* s = MaterialPreviewState::instance();
    ASSERT_TRUE(s->setTextureUnitEnabled(q(), 0, 1, false));
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
    EXPECT_EQ(tex(0, 0), "hero_albedo.png");                  // neighbours untouched
    EXPECT_EQ(tex(0, 2), "hero_r.png");
    EXPECT_EQ(s->unitRole(q(), 0, 1), "normal");              // role of the ORIGINAL

    ASSERT_TRUE(s->setTextureUnitEnabled(q(), 0, 1, true));
    EXPECT_EQ(tex(0, 1), "hero_n.png");
}

TEST_F(MaterialPreviewStateTests, EachRoleGetsItsOwnNeutral)
{
    auto* s = MaterialPreviewState::instance();
    s->setTextureUnitEnabled(q(), 0, 0, false);
    s->setTextureUnitEnabled(q(), 0, 2, false);
    EXPECT_EQ(tex(0, 0), neutralTextureName(Role::BaseColor).toStdString());
    EXPECT_EQ(tex(0, 2), neutralTextureName(Role::Roughness).toStdString());
    EXPECT_TRUE(Ogre::TextureManager::getSingleton().resourceExists(
        neutralTextureName(Role::Roughness).toStdString()));
}

TEST_F(MaterialPreviewStateTests, ClearRestoresEverythingAtOnce)
{
    auto* s = MaterialPreviewState::instance();
    s->setPassEnabled(q(), 1, false);
    s->setTextureUnitEnabled(q(), 0, 0, false);
    s->setTextureUnitEnabled(q(), 0, 1, false);
    s->clear(q());
    EXPECT_TRUE(pass(1)->getColourWriteEnabled());
    EXPECT_EQ(tex(0, 0), "hero_albedo.png");
    EXPECT_EQ(tex(0, 1), "hero_n.png");
    EXPECT_FALSE(s->hasPreview(q()));
}

TEST_F(MaterialPreviewStateTests, InvalidTargetsAreRefusedAndLeaveNoState)
{
    auto* s = MaterialPreviewState::instance();
    EXPECT_FALSE(s->setPassEnabled("NoSuchMaterial_xyz", 0, false));
    EXPECT_FALSE(s->setPassEnabled(q(), 7, false));
    EXPECT_FALSE(s->setPassEnabled(q(), -1, false));
    EXPECT_FALSE(s->setTextureUnitEnabled(q(), 0, 9, false));
    EXPECT_FALSE(s->setTextureUnitEnabled(q(), 5, 0, false));
    EXPECT_FALSE(s->hasPreview(q()));
}

TEST_F(MaterialPreviewStateTests, UnitThatCannotBeSwappedIsRefused)
{
    auto* s = MaterialPreviewState::instance();
    auto* cube = pass(1)->createTextureUnitState();
    cube->setCubicTextureName("sky.png", true);
    EXPECT_FALSE(s->setTextureUnitEnabled(q(), 1, 0, false));
    auto* empty = pass(1)->createTextureUnitState();          // no texture bound
    EXPECT_FALSE(s->setTextureUnitEnabled(q(), 1, 1, false));
    EXPECT_FALSE(s->hasPreview(q()));
}

TEST_F(MaterialPreviewStateTests, TogglingIsIdempotent)
{
    auto* s = MaterialPreviewState::instance();
    s->setTextureUnitEnabled(q(), 0, 1, false);
    s->setTextureUnitEnabled(q(), 0, 1, false);               // second "off" must not capture the neutral as the original
    s->setTextureUnitEnabled(q(), 0, 1, true);
    EXPECT_EQ(tex(0, 1), "hero_n.png");
}

TEST_F(MaterialPreviewStateTests, TextureReboundWhileOffBecomesTheNewOriginal)
{
    auto* s = MaterialPreviewState::instance();
    s->setTextureUnitEnabled(q(), 0, 0, false);
    pass(0)->getTextureUnitState(0)->setTextureName("repainted.png");   // editor re-binds
    s->setTextureUnitEnabled(q(), 0, 1, false);                         // any later apply
    EXPECT_EQ(tex(0, 0), neutralTextureName(Role::BaseColor).toStdString());   // still previewed off...
    s->setTextureUnitEnabled(q(), 0, 0, true);                          // ...and turning it on restores the NEW original
    EXPECT_EQ(tex(0, 0), "repainted.png");
}

TEST_F(MaterialPreviewStateTests, SerializedMaterialNeverContainsThePreview)
{
    auto* s = MaterialPreviewState::instance();
    s->setTextureUnitEnabled(q(), 0, 1, false);
    s->setPassEnabled(q(), 1, false);

    {
        MaterialPreviewState::ExportScope scope;
        Ogre::MaterialSerializer ms;
        ms.queueForExport(m_mat);
        const std::string text = ms.getQueuedAsString();
        EXPECT_NE(text.find("hero_n.png"), std::string::npos);
        EXPECT_EQ(text.find("__QME_PreviewNeutral"), std::string::npos);
        EXPECT_TRUE(pass(1)->getColourWriteEnabled());
    }
    // ...and the preview is back afterwards.
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
    EXPECT_FALSE(pass(1)->getColourWriteEnabled());
    EXPECT_FALSE(s->isTextureUnitEnabled(q(), 0, 1));
}

TEST_F(MaterialPreviewStateTests, ExportScopesNest)
{
    auto* s = MaterialPreviewState::instance();
    s->setTextureUnitEnabled(q(), 0, 1, false);
    {
        MaterialPreviewState::ExportScope outer;
        {
            MaterialPreviewState::ExportScope inner;
            EXPECT_EQ(tex(0, 1), "hero_n.png");
        }
        EXPECT_EQ(tex(0, 1), "hero_n.png");        // still suspended
    }
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
}

TEST_F(MaterialPreviewStateTests, ToggleDuringExportScopeTakesEffectAfterIt)
{
    auto* s = MaterialPreviewState::instance();
    {
        MaterialPreviewState::ExportScope scope;     // nothing active: a no-op scope
        s->setTextureUnitEnabled(q(), 0, 1, false);
    }
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
}

TEST_F(MaterialPreviewStateTests, DescribeListsToggles)
{
    auto* s = MaterialPreviewState::instance();
    s->setPassEnabled(q(), 1, false);
    s->setTextureUnitEnabled(q(), 0, 2, false);
    s->setTextureUnitEnabled(q(), 0, 0, false);
    EXPECT_EQ(s->describe(q()),
              (QStringList{"pass:1=off", "tus:0.0=off", "tus:0.2=off"}));
}

TEST_F(MaterialPreviewStateTests, SignalFiresPerChange)
{
    auto* s = MaterialPreviewState::instance();
    QSignalSpy spy(s, &MaterialPreviewState::previewStateChanged);
    s->setPassEnabled(q(), 0, false);
    s->clear(q());
    ASSERT_EQ(spy.count(), 2);
    EXPECT_EQ(spy.at(0).at(0).toString(), q());
}

TEST_F(MaterialPreviewStateTests, ForgetMissingMaterialsDropsDestroyedOnes)
{
    auto* s = MaterialPreviewState::instance();
    s->setPassEnabled(q(), 0, false);
    Ogre::MaterialManager::getSingleton().remove(m_name);
    s->forgetMissingMaterials();
    EXPECT_FALSE(s->hasPreview(q()));
}

// The exporters (forEachNamedTexture) walk EVERY technique, including the
// RTSS-generated copy; a preview left in it leaked __QME_PreviewNeutral_* files
// next to a real export.
TEST_F(MaterialPreviewStateTests, NoTechniqueHoldsANeutralDuringAnExportScope)
{
    auto* gen = m_mat->createTechnique();
    gen->setSchemeName(Ogre::MSN_SHADERGEN);
    auto* gp = gen->createPass();
    gp->createTextureUnitState("hero_albedo.png")->setName("albedo");
    gp->createTextureUnitState("hero_n.png")->setName("normal_map");

    auto* s = MaterialPreviewState::instance();
    s->setTextureUnitEnabled(q(), 0, 1, false);

    auto anyNeutral = [&]() {
        for (const auto& t : m_mat->getTechniques())
            for (const auto& p : t->getPasses())
                for (const auto& u : p->getTextureUnitStates())
                    if (u->getTextureName().rfind("__QME_PreviewNeutral_", 0) == 0) return true;
        return false;
    };
    EXPECT_TRUE(anyNeutral());       // the preview is live somewhere
    {
        MaterialPreviewState::ExportScope scope;
        EXPECT_FALSE(anyNeutral());  // ...but nowhere an exporter can see it
    }
    EXPECT_TRUE(anyNeutral());       // and comes back afterwards
    s->clear(q());
    EXPECT_FALSE(anyNeutral());
}

// ---- Slice C (#613): presets on the live material ---------------------------

TEST_F(MaterialPreviewStateTests, PresetAppliesItsRuleToTheLiveMaterial)
{
    auto* s = MaterialPreviewState::instance();
    ASSERT_TRUE(s->applyPreset(q(), "albedo_only"));
    EXPECT_EQ(tex(0, 0), "hero_albedo.png");
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
    EXPECT_EQ(tex(0, 2), neutralTextureName(Role::Roughness).toStdString());
    EXPECT_EQ(s->currentPreset(q()), "albedo_only");
}

TEST_F(MaterialPreviewStateTests, SwitchingPresetsReplacesTheWholeToggleSet)
{
    auto* s = MaterialPreviewState::instance();
    ASSERT_TRUE(s->applyPreset(q(), "clay"));
    EXPECT_EQ(tex(0, 0), neutralTextureName(Role::BaseColor).toStdString());
    ASSERT_TRUE(s->applyPreset(q(), "pbr_sans_normal"));
    EXPECT_EQ(tex(0, 0), "hero_albedo.png");                    // restored, not left from clay
    EXPECT_EQ(tex(0, 2), "hero_r.png");
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
}

TEST_F(MaterialPreviewStateTests, DefaultPresetClearsAndReportsDefault)
{
    auto* s = MaterialPreviewState::instance();
    s->applyPreset(q(), "clay");
    ASSERT_TRUE(s->applyPreset(q(), "default"));
    EXPECT_FALSE(s->hasPreview(q()));
    EXPECT_EQ(tex(0, 1), "hero_n.png");
    EXPECT_EQ(s->currentPreset(q()), "default");
}

TEST_F(MaterialPreviewStateTests, HandEditAfterAPresetBecomesCustom)
{
    auto* s = MaterialPreviewState::instance();
    s->applyPreset(q(), "albedo_only");
    s->setTextureUnitEnabled(q(), 0, 2, true);
    EXPECT_EQ(s->currentPreset(q()), "");
    EXPECT_EQ(tex(0, 2), "hero_r.png");
}

TEST_F(MaterialPreviewStateTests, ToonOutlineOffDisablesTheOutlinePassOnly)
{
    pass(1)->setName("toon_outline");
    auto* s = MaterialPreviewState::instance();
    ASSERT_TRUE(s->applyPreset(q(), "toon_outline_off"));
    EXPECT_FALSE(s->isPassEnabled(q(), 1));
    EXPECT_TRUE(s->isPassEnabled(q(), 0));
    EXPECT_FALSE(pass(1)->getColourWriteEnabled());
}

TEST_F(MaterialPreviewStateTests, UnknownPresetOrMaterialIsRefusedAndChangesNothing)
{
    auto* s = MaterialPreviewState::instance();
    EXPECT_FALSE(s->applyPreset(q(), "no_such_preset"));
    EXPECT_FALSE(s->applyPreset("NoSuchMaterial_xyz", "clay"));
    EXPECT_FALSE(s->hasPreview(q()));
}

TEST_F(MaterialPreviewStateTests, ReapplyingAPresetOverOffUnitsKeepsTheOriginals)
{
    auto* s = MaterialPreviewState::instance();
    s->applyPreset(q(), "albedo_only");
    s->applyPreset(q(), "albedo_only");       // units hold neutrals now; roles must still resolve
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
    s->applyPreset(q(), "default");
    EXPECT_EQ(tex(0, 1), "hero_n.png");
    EXPECT_EQ(tex(0, 2), "hero_r.png");
}

TEST_F(MaterialPreviewStateTests, PresetIsNeverSerialized)
{
    auto* s = MaterialPreviewState::instance();
    s->applyPreset(q(), "clay");
    Ogre::MaterialSerializer ser;
    {
        MaterialPreviewState::ExportScope scope;
        ser.queueForExport(m_mat);
        EXPECT_EQ(ser.getQueuedAsString().find("__QME_PreviewNeutral"), std::string::npos);
    }
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());   // re-applied after
}

TEST_F(MaterialPreviewStateTests, SaveCurrentPatternAsPresetAndReapplyOnAnotherMaterial)
{
    QStandardPaths::setTestModeEnabled(true);
    auto* s = MaterialPreviewState::instance();
    EXPECT_FALSE(s->saveCurrentAsPreset(q(), "Mine").isEmpty());      // nothing toggled yet
    s->setTextureUnitEnabled(q(), 0, 1, false);                       // normal off
    ASSERT_EQ(s->saveCurrentAsPreset(q(), "ZZ State Test Pattern"), QString());
    s->clear(q());

    ASSERT_TRUE(s->applyPreset(q(), "zz_state_test_pattern"));
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
    EXPECT_EQ(tex(0, 0), "hero_albedo.png");
    EXPECT_TRUE(s->deleteCustomPreset("zz_state_test_pattern"));
    EXPECT_FALSE(s->applyPreset(q(), "zz_state_test_pattern"));
}

// ---- Slice E (#615): per-viewport overrides --------------------------------

TEST_F(MaterialPreviewStateTests, TwoViewportsShowDifferentStatesOfTheSameMaterial)
{
    auto* s = MaterialPreviewState::instance();
    s->setViewportManual(&vpA, "Viewport A");
    s->setViewportManual(&vpB, "Viewport B");
    s->setEditViewport(&vpB);
    ASSERT_TRUE(s->applyPreset(q(), "clay"));          // B shows clay, A and the global state stay lit
    s->setEditViewport(nullptr);
    EXPECT_FALSE(s->hasPreview(q()));                  // nothing global

    {   MaterialPreviewState::ViewportPass passB(&vpB);
        EXPECT_EQ(tex(0, 0), neutralTextureName(Role::BaseColor).toStdString());
        EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
    }
    EXPECT_EQ(tex(0, 0), "hero_albedo.png");           // put back after B rendered
    {   MaterialPreviewState::ViewportPass passA(&vpA);
        EXPECT_EQ(tex(0, 0), "hero_albedo.png");        // A's own state: fully lit
        EXPECT_EQ(tex(0, 1), "hero_n.png");
    }
}

TEST_F(MaterialPreviewStateTests, OverrideWinsOverGlobalAndGlobalIsRestoredAfterThePass)
{
    auto* s = MaterialPreviewState::instance();
    ASSERT_TRUE(s->setTextureUnitEnabled(q(), 0, 1, false));   // global: normal off
    s->setViewportManual(&vpA, "Viewport A");                  // seeded from global
    s->setEditViewport(&vpA);
    ASSERT_TRUE(s->applyPreset(q(), "default"));               // A: explicitly fully lit
    s->setEditViewport(nullptr);

    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());   // global applied
    {   MaterialPreviewState::ViewportPass pass(&vpA);
        EXPECT_EQ(tex(0, 1), "hero_n.png");                    // A overrides the global "off"
    }
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());   // global back for the others
    EXPECT_TRUE(s->hasPreview(q()));
}

TEST_F(MaterialPreviewStateTests, MaterialsTheOverrideDoesNotMentionFollowTheGlobalState)
{
    auto* s = MaterialPreviewState::instance();
    s->setViewportManual(&vpA, "Viewport A");                  // empty: mentions nothing
    ASSERT_TRUE(s->setPassEnabled(q(), 1, false));             // a LATER global change
    MaterialPreviewState::ViewportPass vpass(&vpA);
    EXPECT_FALSE(pass(1)->getColourWriteEnabled());            // still follows global
}

TEST_F(MaterialPreviewStateTests, InheritSnapshotsOnceAndIsNotLive)
{
    auto* s = MaterialPreviewState::instance();
    s->setViewportManual(&vpA, "Viewport A");
    s->setEditViewport(&vpA);
    ASSERT_TRUE(s->applyPreset(q(), "albedo_only"));
    s->setEditViewport(nullptr);
    ASSERT_TRUE(s->inheritViewport(&vpB, "Viewport B", &vpA));
    EXPECT_FALSE(s->inheritViewport(&vpB, "Viewport B", &vpB));   // itself: refused

    s->setEditViewport(&vpA);
    ASSERT_TRUE(s->applyPreset(q(), "default"));               // A changes afterwards...
    s->setEditViewport(nullptr);
    {   MaterialPreviewState::ViewportPass pass(&vpB);          // ...B keeps the snapshot
        EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
    }
    EXPECT_FALSE(s->describeViewport(&vpB, q()).isEmpty());
    EXPECT_TRUE(s->viewportIsManual(&vpB));
}

TEST_F(MaterialPreviewStateTests, ClosingAViewportDropsItsOverrideOnly)
{
    auto* s = MaterialPreviewState::instance();
    s->setViewportManual(&vpA, "Viewport A");
    s->setViewportManual(&vpB, "Viewport B");
    s->setEditViewport(&vpA);
    s->applyPreset(q(), "clay");
    s->setEditViewport(&vpB);
    s->applyPreset(q(), "clay");
    MaterialPreviewState::notifyViewportClosed(&vpA);
    EXPECT_FALSE(s->viewportIsManual(&vpA));
    EXPECT_TRUE(s->viewportIsManual(&vpB));
    EXPECT_FALSE(s->describeViewport(&vpB, q()).isEmpty());
    {   MaterialPreviewState::ViewportPass pass(&vpA);          // gone: renders the real material
        EXPECT_EQ(tex(0, 0), "hero_albedo.png");
    }
}

TEST_F(MaterialPreviewStateTests, ViewportOverrideIsNeverSerializedAndNeverLeaksOutsideThePass)
{
    auto* s = MaterialPreviewState::instance();
    s->setViewportManual(&vpA, "Viewport A");
    s->setEditViewport(&vpA);
    s->applyPreset(q(), "clay");
    s->setEditViewport(nullptr);
    Ogre::MaterialSerializer ser;
    MaterialPreviewState::ExportScope scope;
    ser.queueForExport(m_mat);
    EXPECT_EQ(ser.getQueuedAsString().find("__QME_PreviewNeutral"), std::string::npos);
    EXPECT_EQ(tex(0, 0), "hero_albedo.png");
}

TEST_F(MaterialPreviewStateTests, WhileEditingAManualViewportTheToggleAPIsTargetItNotTheGlobalState)
{
    auto* s = MaterialPreviewState::instance();
    s->setViewportManual(&vpA, "Viewport A");
    s->setEditViewport(&vpA);
    EXPECT_TRUE(s->editingViewport());
    ASSERT_TRUE(s->setPassEnabled(q(), 1, false));
    EXPECT_FALSE(s->isPassEnabled(q(), 1));                    // reads the override
    s->setEditViewport(nullptr);
    EXPECT_TRUE(s->isPassEnabled(q(), 1));                     // global untouched
    EXPECT_FALSE(s->hasPreview(q()));
    s->setEditViewport(&vpA);
    s->clear(q());                                             // reset = back to following global
    EXPECT_TRUE(s->isPassEnabled(q(), 1));
}

// ---- Slice F (#616): Paint v2 auto-isolate ----------------------------------

class PaintLinkTests : public MaterialPreviewStateTests {
protected:
    void SetUp() override {
        MaterialPreviewStateTests::SetUp();
        QSettings st;   // the preference lives in the user's settings: restore it exactly (absent stays absent)
        m_hadKey = st.contains(kKey);
        m_oldValue = st.value(kKey);
        MaterialPreviewPaintLink::instance()->setEnabled(true);
    }
    void TearDown() override {
        MaterialPreviewPaintLink::instance()->sync("texture", false, "", {});
        QSettings st;
        if (m_hadKey) st.setValue(kKey, m_oldValue); else st.remove(kKey);
        MaterialPreviewStateTests::TearDown();
    }
    static constexpr const char* kKey = "Paint/autoIsolateChannel";
    bool m_hadKey = false;
    QVariant m_oldValue;
    void paint(const char* channel) {
        MaterialPreviewPaintLink::instance()->sync("texture", true, channel, {q()});
    }
    void stop() { MaterialPreviewPaintLink::instance()->sync("texture", false, "", {}); }
};

TEST_F(PaintLinkTests, EnteringBaseColorPaintAppliesAlbedoOnlyAndExitRestoresExactly)
{
    auto* s = MaterialPreviewState::instance();
    ASSERT_TRUE(s->setPassEnabled(q(), 1, false));              // the user's pre-paint state
    const auto before = s->describe(q());
    paint("basecolor");
    EXPECT_EQ(s->currentPreset(q()), "albedo_only");
    EXPECT_EQ(tex(0, 1), neutralTextureName(Role::Normal).toStdString());
    EXPECT_EQ(tex(0, 0), "hero_albedo.png");
    stop();
    EXPECT_EQ(s->describe(q()), before);
    EXPECT_EQ(tex(0, 1), "hero_n.png");
}

TEST_F(PaintLinkTests, SwitchingChannelReappliesWithoutLosingTheOriginalSnapshot)
{
    auto* s = MaterialPreviewState::instance();
    paint("basecolor");
    paint("roughness");
    EXPECT_EQ(s->currentPreset(q()), "roughness_preview");
    EXPECT_EQ(tex(0, 0), neutralTextureName(Role::BaseColor).toStdString());
    paint("normal");
    EXPECT_EQ(s->currentPreset(q()), "normal_isolate");
    stop();
    EXPECT_FALSE(s->hasPreview(q()));                           // back to nothing, not to "albedo_only"
    EXPECT_EQ(tex(0, 0), "hero_albedo.png");
}

TEST_F(PaintLinkTests, PreferenceOffMeansTheHookDoesNothing)
{
    MaterialPreviewPaintLink::instance()->setEnabled(false);
    paint("basecolor");
    EXPECT_FALSE(MaterialPreviewState::instance()->hasPreview(q()));
    EXPECT_FALSE(MaterialPreviewPaintLink::instance()->sessionActive());
}

TEST_F(PaintLinkTests, TurningThePreferenceOffMidPaintRestoresTheState)
{
    auto* s = MaterialPreviewState::instance();
    paint("basecolor");
    ASSERT_TRUE(s->hasPreview(q()));
    MaterialPreviewPaintLink::instance()->setEnabled(false);
    EXPECT_FALSE(s->hasPreview(q()));
}

TEST_F(PaintLinkTests, ManualChangeMidPaintStopsTheHookAndIsKeptOnExit)
{
    auto* s = MaterialPreviewState::instance();
    paint("basecolor");
    ASSERT_TRUE(s->setTextureUnitEnabled(q(), 0, 0, false));    // the user flips a checkbox
    EXPECT_TRUE(MaterialPreviewPaintLink::instance()->manualOverride());
    paint("roughness");                                         // would re-isolate: must not
    EXPECT_NE(s->currentPreset(q()), "roughness_preview");
    stop();
    EXPECT_FALSE(s->isTextureUnitEnabled(q(), 0, 0));           // the user's choice survives
    paint("basecolor");                                         // next session: the hook is back
    EXPECT_FALSE(MaterialPreviewPaintLink::instance()->manualOverride());
}

TEST_F(PaintLinkTests, VertexPaintShowsClayAndNonChannelToolsRestore)
{
    auto* s = MaterialPreviewState::instance();
    paint("vertexcolor");
    EXPECT_EQ(s->currentPreset(q()), "clay");
    paint("smartselect");                                       // not channel-routed
    EXPECT_FALSE(s->hasPreview(q()));
}

TEST_F(PaintLinkTests, AutoIsolateTargetsTheGlobalStateEvenWhenAViewportIsBeingEdited)
{
    auto* s = MaterialPreviewState::instance();
    s->setViewportManual(&vpA, "Viewport A");
    s->setEditViewport(&vpA);
    paint("basecolor");
    s->setEditViewport(nullptr);
    EXPECT_EQ(s->currentPreset(q()), "albedo_only");            // global, not the viewport
    stop();
    EXPECT_FALSE(s->hasPreview(q()));
}

// ---- Slice G (#617): IBL off ------------------------------------------------

static float envOf(Ogre::Pass* p) { return HdrIblRtss::readEnvIntensity(p); }

TEST_F(MaterialPreviewStateTests, AlbedoOnlySwitchesTheEnvironmentIntensityOffAndRestoresIt)
{
    auto* s = MaterialPreviewState::instance();
    pass(0)->getUserObjectBindings().setUserAny(HdrIblRtss::kPbrEnvIntensityKey, Ogre::Any(1.75f));
    ASSERT_TRUE(s->applyPreset(q(), "albedo_only"));
    EXPECT_FLOAT_EQ(envOf(pass(0)), 0.0f);
    EXPECT_TRUE(s->describe(q()).contains("ibl=off"));
    {   MaterialPreviewState::ExportScope scope;                 // serializers must see the real value
        EXPECT_FLOAT_EQ(envOf(pass(0)), 1.75f);
    }
    EXPECT_FLOAT_EQ(envOf(pass(0)), 0.0f);                        // and the preview is back afterwards
    s->clear(q());
    EXPECT_FLOAT_EQ(envOf(pass(0)), 1.75f);
}

TEST_F(MaterialPreviewStateTests, ARestoredMaterialThatNeverHadAnEnvBindingHasNoneAgain)
{
    auto* s = MaterialPreviewState::instance();
    ASSERT_FALSE(pass(0)->getUserObjectBindings().getUserAny(HdrIblRtss::kPbrEnvIntensityKey).has_value());
    ASSERT_TRUE(s->applyPreset(q(), "albedo_only"));
    s->clear(q());
    EXPECT_FALSE(pass(0)->getUserObjectBindings().getUserAny(HdrIblRtss::kPbrEnvIntensityKey).has_value());
}

// ---- Review fixes (#1189) ---------------------------------------------------

TEST_F(MaterialPreviewStateTests, PassOffRestoresAPartialColourWriteMask)
{
    auto* s = MaterialPreviewState::instance();
    pass(1)->setColourWriteEnabled(true, false, true, false);
    ASSERT_TRUE(s->setPassEnabled(q(), 1, false));
    ASSERT_TRUE(s->setPassEnabled(q(), 1, true));
    bool r, g, b, a;
    pass(1)->getColourWriteEnabled(r, g, b, a);
    EXPECT_TRUE(r); EXPECT_FALSE(g); EXPECT_TRUE(b); EXPECT_FALSE(a);
}

TEST_F(MaterialPreviewStateTests, ATextureBoundWhileTheUnitIsOffSurvivesAnExportScope)
{
    auto* s = MaterialPreviewState::instance();
    ASSERT_TRUE(s->setTextureUnitEnabled(q(), 0, 0, false));
    pass(0)->getTextureUnitState(0)->setTextureName("user_new.png");   // the user re-binds it meanwhile
    {   MaterialPreviewState::ExportScope scope;
        EXPECT_EQ(tex(0, 0), "user_new.png");                          // serialized with the new texture
    }
    EXPECT_EQ(tex(0, 0), neutralTextureName(Role::BaseColor).toStdString());   // still previewed off
    s->clear(q());
    EXPECT_EQ(tex(0, 0), "user_new.png");
}

TEST_F(MaterialPreviewStateTests, ClearAllWhileEditingAViewportClearsThatViewportsOverrides)
{
    auto* s = MaterialPreviewState::instance();
    s->setViewportManual(&vpA, "Viewport A");
    s->setEditViewport(&vpA);
    ASSERT_TRUE(s->setPassEnabled(q(), 1, false));                 // override only, no global entry
    ASSERT_FALSE(s->describeViewport(&vpA, q()).isEmpty());
    s->clearAll();
    EXPECT_TRUE(s->describeViewport(&vpA, q()).isEmpty());
}


TEST_F(MaterialPreviewStateTests, ClearingAViewportOverrideGoesBackToFollowingTheGlobalState)
{
    auto* s = MaterialPreviewState::instance();
    s->setViewportManual(&vpA, "Viewport A");
    s->setEditViewport(&vpA);
    ASSERT_TRUE(s->setPassEnabled(q(), 1, true));     // explicit all-on override
    s->clear(q());                                    // removed: follows global again
    s->setEditViewport(nullptr);
    ASSERT_TRUE(s->setPassEnabled(q(), 1, false));    // a LATER global change
    MaterialPreviewState::ViewportPass vpass(&vpA);
    EXPECT_FALSE(pass(1)->getColourWriteEnabled());
}

TEST_F(MaterialPreviewStateTests, ATogglePressedWhileASaveStartedWithNoPreviewIsAppliedAfterIt)
{
    auto* s = MaterialPreviewState::instance();
    ASSERT_FALSE(s->hasPreview(q()));
    {   MaterialPreviewState::ExportScope scope;      // nothing previewed when the save starts
        ASSERT_TRUE(s->setTextureUnitEnabled(q(), 0, 0, false));   // arrives while the save pumps events
        EXPECT_EQ(tex(0, 0), "hero_albedo.png");      // the live material is untouched mid-save
    }
    EXPECT_EQ(tex(0, 0), neutralTextureName(Role::BaseColor).toStdString());
}

TEST_F(MaterialPreviewStateTests, EditorAuthoredPassFlagsSurviveAnExportScopeWhileThePassIsOff)
{
    auto* s = MaterialPreviewState::instance();
    pass(1)->setDepthWriteEnabled(true);
    ASSERT_TRUE(s->setPassEnabled(q(), 1, false));
    pass(1)->setDepthWriteEnabled(false);              // the user unticks "depth write" in the editor...
    MaterialPreviewState::noteAuthoredPassFlags(q(), 1, true, true, true, true, false);   // ...which reports it
    {   MaterialPreviewState::ExportScope scope;
        EXPECT_FALSE(pass(1)->getDepthWriteEnabled());   // serialized with the edit, not the stale true
    }
    s->clear(q());
    EXPECT_FALSE(pass(1)->getDepthWriteEnabled());
}

TEST_F(MaterialPreviewStateTests, AReplacedMaterialDropsItsGlobalEntryAndViewportOverrides)
{
    auto* s = MaterialPreviewState::instance();
    s->setViewportManual(&vpA, "Viewport A");
    s->setEditViewport(&vpA);
    s->setPassEnabled(q(), 1, false);
    s->setEditViewport(nullptr);
    s->setPassEnabled(q(), 0, false);
    MaterialPreviewState::notifyMaterialReplaced(q());
    EXPECT_FALSE(s->hasPreview(q()));
    EXPECT_TRUE(s->describeViewport(&vpA, q()).isEmpty());
    EXPECT_TRUE(s->viewportMaterials(&vpA).isEmpty());
}

TEST_F(MaterialPreviewStateTests, TheGeneratedTechniqueRestoresItsOwnOriginals)
{
    auto* s = MaterialPreviewState::instance();
    // A generated-style technique whose unit layout differs from the source's.
    auto* gen = m_mat->createTechnique();
    gen->setSchemeName(Ogre::MSN_SHADERGEN);
    auto* gp = gen->createPass();
    gp->createTextureUnitState("gen_only.png")->setName("albedo");
    ASSERT_TRUE(s->setTextureUnitEnabled(q(), 0, 0, false));
    EXPECT_EQ(gp->getTextureUnitState(0)->getTextureName(), neutralTextureName(Role::BaseColor).toStdString());
    s->clear(q());
    EXPECT_EQ(gp->getTextureUnitState(0)->getTextureName(), "gen_only.png");   // not the source's hero_albedo.png
}
