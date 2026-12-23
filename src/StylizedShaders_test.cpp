#include <gtest/gtest.h>

#include "StylizedShaders.h"
#include "MaterialPresetLibrary.h"
#include "MeshImporterExporter.h"
#include "ModelTurntableRenderer.h"
#include "Manager.h"
#include "PrimitiveObject.h"
#include "SelectionSet.h"
#include "UndoManager.h"
#include "TestHelpers.h"

#include <OgreHighLevelGpuProgramManager.h>
#include <OgreMaterial.h>
#include <OgreMaterialManager.h>
#include <OgrePass.h>
#include <OgreRTShaderSystem.h>
#include <OgreTechnique.h>

#include <QApplication>
#include <QColor>
#include <QSet>

using namespace StylizedShaders;

namespace {
const QStringList kIssueNames = {"Toon", "Toon + Outline", "Outline", "Rim Light", "Matcap",
                                 "Hologram", "X-Ray", "Gooch", "Flat Shaded", "Vertex Color"};

QList<Ogre::Entity*> sceneEntities()
{
    QList<Ogre::Entity*> out;
    for (auto* obj : Manager::getSingleton()->getEntities())
        if (obj && obj->getMovableType() == "Entity")
            out.append(static_cast<Ogre::Entity*>(obj));
    return out;
}

Ogre::Entity* entityOnNode(const QString& nodeName)
{
    for (auto* e : sceneEntities())
        if (e->getParentSceneNode() && e->getParentSceneNode()->getName() == nodeName.toStdString())
            return e;
    return nullptr;
}

// Number of distinct colours in a frame — a render that linked and ran has
// more than the flat background.
int distinctColours(const QImage& img)
{
    QSet<QRgb> seen;
    for (int y = 0; y < img.height(); y += 2)
        for (int x = 0; x < img.width(); x += 2)
            seen.insert(img.pixel(x, y));
    return seen.size();
}
} // namespace

// ---- pure data -------------------------------------------------------------

TEST(StylizedCatalogue, ContainsTheTenEpicPresetsInOrder)
{
    EXPECT_EQ(presetNames(), kIssueNames);
}

TEST(StylizedCatalogue, EveryNameIsInTheMaterialPresetLibrary)
{
    const QStringList all = MaterialPresetLibrary::instance()->presetNames();
    for (const QString& n : kIssueNames) {
        EXPECT_TRUE(all.contains(n)) << n.toStdString();
        EXPECT_TRUE(MaterialPresetLibrary::instance()->isStylized(n)) << n.toStdString();
        EXPECT_FALSE(MaterialPresetLibrary::instance()->presetDescription(n).isEmpty());
    }
    EXPECT_FALSE(MaterialPresetLibrary::instance()->isStylized("Plastic (Red)"));
    // the library has no duplicates (a duplicate would show twice in the grid)
    EXPECT_EQ(QSet<QString>(all.begin(), all.end()).size(), all.size());
}

TEST(StylizedCatalogue, LookNameRoundTrip)
{
    for (const QString& n : kIssueNames) {
        Look look;
        ASSERT_TRUE(lookForName(n, &look)) << n.toStdString();
        EXPECT_EQ(nameForLook(look), n);
        EXPECT_FALSE(descriptionForLook(look).isEmpty());
    }
    Look l;
    EXPECT_FALSE(lookForName("Metal (Gold)", &l));
    EXPECT_FALSE(lookForName("", &l));
    EXPECT_FALSE(isStylizedPreset("toon"));   // names are exact
}

TEST(StylizedCatalogue, TunablesAreWellFormed)
{
    for (const QString& n : kIssueNames) {
        Look look;
        ASSERT_TRUE(lookForName(n, &look));
        const auto tunables = tunablesFor(look);
        EXPECT_FALSE(tunables.isEmpty()) << n.toStdString();
        QSet<QString> keys;
        for (const Tunable& t : tunables) {
            EXPECT_FALSE(keys.contains(t.key)) << "duplicate key " << t.key.toStdString();
            keys.insert(t.key);
            EXPECT_FALSE(t.label.isEmpty());
            EXPECT_LT(t.minValue, t.maxValue) << t.key.toStdString();
            for (int i = 0; i < (t.isColour ? 3 : 1); ++i) {
                EXPECT_GE(t.def[i], t.minValue) << n.toStdString() << "." << t.key.toStdString();
                EXPECT_LE(t.def[i], t.maxValue) << n.toStdString() << "." << t.key.toStdString();
            }
        }
    }
}

TEST(StylizedCatalogue, OutlineLooksExposeOutlineTunables)
{
    for (Look look : {Look::ToonOutline, Look::Outline}) {
        QStringList keys;
        for (const auto& t : tunablesFor(look)) keys << t.key;
        EXPECT_TRUE(keys.contains("outlineWidth"));
        EXPECT_TRUE(keys.contains("outlineColour"));
    }
    QStringList toon;
    for (const auto& t : tunablesFor(Look::Toon)) toon << t.key;
    EXPECT_FALSE(toon.contains("outlineWidth"));
}

TEST(StylizedCatalogue, ClampTunableStaysInRangeAndRejectsNonFinite)
{
    Tunable t;
    t.isColour = false;
    t.def = {{2.f, 0.f, 0.f}};
    t.minValue = 1.f;
    t.maxValue = 8.f;
    EXPECT_FLOAT_EQ(clampTunable(t, 100.f), 8.f);
    EXPECT_FLOAT_EQ(clampTunable(t, -5.f), 1.f);
    EXPECT_FLOAT_EQ(clampTunable(t, 4.f), 4.f);
    EXPECT_FLOAT_EQ(clampTunable(t, std::nanf("")), 2.f);   // falls back to the default
}

TEST(StylizedCatalogue, SwatchColoursAreValid)
{
    for (const QString& n : kIssueNames) {
        Look look;
        ASSERT_TRUE(lookForName(n, &look));
        const Swatch s = swatchFor(look);
        for (const auto& c : {s.base, s.shade, s.accent})
            for (float v : c) {
                EXPECT_GE(v, 0.f);
                EXPECT_LE(v, 1.f);
            }
    }
}

// ---- Ogre-backed -----------------------------------------------------------

class StylizedShadersGl : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_NE(qobject_cast<QApplication*>(QCoreApplication::instance()), nullptr);
        ASSERT_TRUE(tryInitOgre()) << "Ogre init failed (Xvfb/GL required in CI)";
    }
    Ogre::MaterialPtr freshMaterial(const char* name) {
        auto& mm = Ogre::MaterialManager::getSingleton();
        if (mm.resourceExists(name)) mm.remove(name);
        return mm.create(name, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
    }
};

// Acceptance: a headless compile test proves every stylized GLSL program compiles.
TEST_F(StylizedShadersGl, EveryGlslProgramCompiles)
{
    QString err;
    EXPECT_TRUE(ensurePrograms(&err)) << err.toStdString();
    auto& mgr = Ogre::HighLevelGpuProgramManager::getSingleton();
    EXPECT_GE(programNames().size(), 10);
    for (const QString& name : programNames()) {
        auto prog = mgr.getByName(name.toStdString());
        ASSERT_TRUE(prog) << name.toStdString();
        EXPECT_FALSE(prog->hasCompileError()) << name.toStdString();
        EXPECT_TRUE(prog->isSupported()) << name.toStdString();
    }
    EXPECT_TRUE(ensurePrograms(&err));   // idempotent
}

TEST_F(StylizedShadersGl, BuildMaterialCreatesProgramPassesForEveryLook)
{
    for (const QString& n : kIssueNames) {
        Look look;
        ASSERT_TRUE(lookForName(n, &look));
        auto mat = freshMaterial("SS_Test");
        QString err;
        ASSERT_TRUE(buildMaterial(mat, look, &err)) << n.toStdString() << ": " << err.toStdString();

        // default-scheme technique + the RTSS-scheme copy
        ASSERT_EQ(mat->getNumTechniques(), 2) << n.toStdString();
        EXPECT_EQ(mat->getTechnique(1)->getSchemeName(), Ogre::MSN_SHADERGEN);
        for (unsigned t = 0; t < 2; ++t) {
            auto* tech = mat->getTechnique(static_cast<unsigned short>(t));
            const bool outline = look == Look::ToonOutline || look == Look::Outline;
            ASSERT_EQ(tech->getNumPasses(), outline ? 2u : 1u) << n.toStdString();
            for (unsigned p = 0; p < tech->getNumPasses(); ++p) {
                auto* pass = tech->getPass(static_cast<unsigned short>(p));
                EXPECT_TRUE(pass->hasVertexProgram()) << n.toStdString();
                EXPECT_TRUE(pass->hasFragmentProgram()) << n.toStdString();
            }
            if (outline)   // back faces only: the inverted hull
                EXPECT_EQ(tech->getPass(1)->getCullingMode(), Ogre::CULL_ANTICLOCKWISE);
            if (look == Look::Hologram || look == Look::XRay) {
                EXPECT_FALSE(tech->getPass(0)->getDepthWriteEnabled());
                EXPECT_EQ(tech->getPass(0)->getCullingMode(), Ogre::CULL_NONE);
            }
        }
        Look back;
        ASSERT_TRUE(lookOfMaterial(mat.get(), &back));
        EXPECT_EQ(back, look);
    }
}

TEST_F(StylizedShadersGl, RebuildingIsIdempotent)
{
    auto mat = freshMaterial("SS_Test2");
    ASSERT_TRUE(buildMaterial(mat, Look::ToonOutline));
    ASSERT_TRUE(buildMaterial(mat, Look::ToonOutline));
    EXPECT_EQ(mat->getNumTechniques(), 2);
    EXPECT_EQ(mat->getTechnique(0)->getNumPasses(), 2);
    // switching to a single-pass look must drop the outline pass
    ASSERT_TRUE(buildMaterial(mat, Look::Gooch));
    EXPECT_EQ(mat->getTechnique(0)->getNumPasses(), 1);
}

TEST_F(StylizedShadersGl, TunablesRoundTripAndClamp)
{
    auto mat = freshMaterial("SS_Test3");
    ASSERT_TRUE(buildMaterial(mat, Look::ToonOutline));

    std::array<float, 3> v{};
    ASSERT_TRUE(getTunable(mat.get(), Look::ToonOutline, "bands", &v));
    EXPECT_FLOAT_EQ(v[0], 3.f);   // default

    EXPECT_TRUE(setTunable(mat.get(), Look::ToonOutline, "bands", {{5.f, 0.f, 0.f}}));
    ASSERT_TRUE(getTunable(mat.get(), Look::ToonOutline, "bands", &v));
    EXPECT_FLOAT_EQ(v[0], 5.f);

    EXPECT_TRUE(setTunable(mat.get(), Look::ToonOutline, "outlineWidth", {{99.f, 0.f, 0.f}}));
    ASSERT_TRUE(getTunable(mat.get(), Look::ToonOutline, "outlineWidth", &v));
    EXPECT_FLOAT_EQ(v[0], 16.f);   // clamped to the declared max

    EXPECT_TRUE(setTunable(mat.get(), Look::ToonOutline, "baseColour", {{0.1f, 0.2f, 0.3f}}));
    ASSERT_TRUE(getTunable(mat.get(), Look::ToonOutline, "baseColour", &v));
    EXPECT_FLOAT_EQ(v[1], 0.2f);

    // the main colour also drives the export-friendly pass diffuse
    EXPECT_FLOAT_EQ(mat->getTechnique(0)->getPass(0)->getDiffuse().g, 0.2f);

    EXPECT_FALSE(setTunable(mat.get(), Look::ToonOutline, "noSuchKey", {{1.f, 0.f, 0.f}}));
    EXPECT_FALSE(setTunable(nullptr, Look::ToonOutline, "bands", {{1.f, 0.f, 0.f}}));
    EXPECT_FALSE(getTunable(mat.get(), Look::ToonOutline, "noSuchKey", &v));
}

TEST_F(StylizedShadersGl, EveryLookRendersSomethingOnASphere)
{
    PrimitiveObject::createSphere(QStringLiteral("StylizedSphere"));
    const auto entities = sceneEntities();
    ASSERT_FALSE(entities.isEmpty());

    TurntableOptions options;
    options.width = 96;
    options.height = 96;
    options.frameCount = 1;
    options.studio = true;

    for (const QString& n : kIssueNames) {
        auto* lib = MaterialPresetLibrary::instance();
        auto* sel = SelectionSet::getSingleton();
        sel->clear();
        for (auto* e : entities) sel->append(e->getParentSceneNode());
        lib->applyPreset(n);
        for (auto* e : entities)
            for (unsigned i = 0; i < e->getNumSubEntities(); ++i)
                EXPECT_EQ(e->getSubEntity(i)->getMaterialName(), ("Preset/" + n).toStdString());
        {   // a fixed-function FALLBACK keeps the material name, so require the shader build
            auto built = Ogre::MaterialManager::getSingleton().getByName(("Preset/" + n).toStdString());
            Look tagged;
            ASSERT_TRUE(lookOfMaterial(built.get(), &tagged)) << n.toStdString() << " fell back to fixed-function";
            EXPECT_TRUE(built->getBestTechnique()->getPass(0)->hasFragmentProgram()) << n.toStdString();
        }

        QList<QImage> frames;
        QString err;
        ASSERT_TRUE(ModelTurntableRenderer::renderToImages(entities, options, &frames, &err))
            << n.toStdString() << ": " << err.toStdString();
        ASSERT_EQ(frames.size(), 1);
        // A stylized look is legitimately sparse (Outline = fill + outline + background = 3 colours);
        // a render that failed is ONE flat colour, so more than two is the bar.
        EXPECT_GT(distinctColours(frames.first()), 2) << n.toStdString() << " rendered a flat image";
    }
    ModelTurntableRenderer::shutdown();
}

TEST_F(StylizedShadersGl, ApplyIsUndoableAndReapplyIsIdempotent)
{
    PrimitiveObject::createCube(QStringLiteral("StylizedCube"));
    Ogre::Entity* e = entityOnNode("StylizedCube");
    ASSERT_NE(e, nullptr);
    const std::string before = e->getSubEntity(0)->getMaterialName();

    auto* sel = SelectionSet::getSingleton();
    sel->clear();
    sel->append(e->getParentSceneNode());
    auto* lib = MaterialPresetLibrary::instance();
    lib->applyPreset("Toon");
    ASSERT_EQ(e->getSubEntity(0)->getMaterialName(), "Preset/Toon");
    auto& mm = Ogre::MaterialManager::getSingleton();
    Ogre::MaterialPtr mat = mm.getByName("Preset/Toon");
    const auto techniques = mat->getNumTechniques();

    lib->applyPreset("Toon");   // idempotent: same material, no extra techniques
    EXPECT_EQ(mm.getByName("Preset/Toon")->getNumTechniques(), techniques);
    EXPECT_EQ(e->getSubEntity(0)->getMaterialName(), "Preset/Toon");

    UndoManager::getSingleton()->undo();   // reapply
    UndoManager::getSingleton()->undo();   // first apply
    e = entityOnNode("StylizedCube");
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->getSubEntity(0)->getMaterialName(), before);
}

TEST_F(StylizedShadersGl, LibraryTunableApiEditsThePresetMaterial)
{
    auto* lib = MaterialPresetLibrary::instance();
    const QVariantList list = lib->presetTunables("Rim Light");
    ASSERT_FALSE(list.isEmpty());
    EXPECT_TRUE(lib->presetTunables("Plastic (Red)").isEmpty());

    EXPECT_TRUE(lib->setPresetTunable("Rim Light", "rimPower", 5.5));
    EXPECT_TRUE(lib->setPresetTunable("Rim Light", "rimColour", "#ff8000"));
    EXPECT_TRUE(lib->setPresetTunable("Rim Light", "rimColour", QColor(10, 20, 30)));
    EXPECT_FALSE(lib->setPresetTunable("Rim Light", "rimColour", "not a colour"));
    EXPECT_FALSE(lib->setPresetTunable("Rim Light", "rimPower", "abc"));
    EXPECT_FALSE(lib->setPresetTunable("Rim Light", "nope", 1.0));
    // huge finite numbers clamp to the declared bound (not the default)
    EXPECT_TRUE(lib->setPresetTunable("Rim Light", "rimPower", 1e100));
    for (const QVariant& v : lib->presetTunables("Rim Light"))
        if (v.toMap()["key"].toString() == "rimPower") EXPECT_DOUBLE_EQ(v.toMap()["value"].toDouble(), 8.0);
    EXPECT_TRUE(lib->setPresetTunable("Rim Light", "rimPower", 5.5));
    EXPECT_FALSE(lib->setPresetTunable("Plastic (Red)", "rimPower", 1.0));

    double power = -1;
    for (const QVariant& v : lib->presetTunables("Rim Light"))
        if (v.toMap()["key"].toString() == "rimPower") power = v.toMap()["value"].toDouble();
    EXPECT_DOUBLE_EQ(power, 5.5);
    const QVariantMap sw = lib->presetSwatch("Rim Light");
    EXPECT_TRUE(QColor(sw["base"].toString()).isValid());
}

// Acceptance: a skinned mesh under a stylized preset still renders (Ogre skins it on the CPU).
TEST_F(StylizedShadersGl, SkinnedMeshRendersUnderAStylizedPreset)
{
    const QString rumba = testAssetPath(QStringLiteral("media/models/Rumba Dancing.fbx"));
    if (rumba.isEmpty()) {
        SUCCEED() << "Rumba Dancing.fbx not available; skinned check not applicable";
        return;
    }
    MeshImporterExporter::importer({rumba});
    const auto entities = sceneEntities();
    ASSERT_FALSE(entities.isEmpty());
    Ogre::Entity* skinned = nullptr;
    for (auto* e : entities)
        if (e->hasSkeleton()) skinned = e;
    ASSERT_NE(skinned, nullptr);

    auto* sel = SelectionSet::getSingleton();
    sel->clear();
    sel->append(skinned->getParentSceneNode());
    MaterialPresetLibrary::instance()->applyPreset("Toon + Outline");
    // A preset applied to a textured material is a per-source-material variant
    // ("Preset/Toon + Outline/<source>") so the original diffuse survives.
    EXPECT_EQ(skinned->getSubEntity(0)->getMaterialName().rfind("Preset/Toon + Outline", 0), 0u);
    EXPECT_FALSE(skinned->isHardwareAnimationEnabled());   // CPU skinning feeds the shader

    TurntableOptions options;
    options.width = 128;
    options.height = 128;
    options.frameCount = 1;
    QList<QImage> frames;
    QString err;
    ASSERT_TRUE(ModelTurntableRenderer::renderToImages({skinned}, options, &frames, &err)) << err.toStdString();
    ModelTurntableRenderer::shutdown();
    ASSERT_EQ(frames.size(), 1);
    EXPECT_GT(distinctColours(frames.first()), 3);
}

// A stylized preset keeps each submesh's own diffuse texture via a variant.
TEST_F(StylizedShadersGl, PresetKeepsTheOriginalDiffuseTextureThroughAVariant)
{
    auto tex = Ogre::TextureManager::getSingleton().createManual(
        "SS_Test_Diffuse", Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME,
        Ogre::TEX_TYPE_2D, 4, 4, 0, Ogre::PF_BYTE_RGBA);
    auto& mm = Ogre::MaterialManager::getSingleton();
    if (mm.resourceExists("SS_Orig")) mm.remove("SS_Orig");
    auto orig = mm.create("SS_Orig", Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
    auto* tus = orig->getTechnique(0)->getPass(0)->createTextureUnitState();
    tus->setName("diffuse_map");
    tus->_setTexturePtr(tex);

    PrimitiveObject::createCube(QStringLiteral("StylizedTexCube"));
    Ogre::Entity* e = entityOnNode("StylizedTexCube");
    ASSERT_NE(e, nullptr);
    e->getSubEntity(0)->setMaterialName("SS_Orig");
    auto* sel = SelectionSet::getSingleton();
    sel->clear();
    sel->append(e->getParentSceneNode());

    MaterialPresetLibrary::instance()->applyPreset("Toon");
    const std::string applied = e->getSubEntity(0)->getMaterialName();
    EXPECT_EQ(applied, "Preset/Toon/SS_Orig");
    auto variant = mm.getByName(applied);
    ASSERT_TRUE(variant);
    EXPECT_EQ(variant->getTechnique(0)->getPass(0)->getNumTextureUnitStates(), 1);
    EXPECT_EQ(StylizedShaders::sourceMaterialOf(variant.get()), "SS_Orig");

    // re-applying (or switching preset) never chains variants of variants
    MaterialPresetLibrary::instance()->applyPreset("Gooch");
    EXPECT_EQ(e->getSubEntity(0)->getMaterialName(), "Preset/Gooch/SS_Orig");

    // tunables reach the variants
    EXPECT_TRUE(MaterialPresetLibrary::instance()->setPresetTunable("Toon", "textureAmount", 0.25));
    std::array<float, 3> v{};
    ASSERT_TRUE(getTunable(variant.get(), Look::Toon, "textureAmount", &v));
    EXPECT_FLOAT_EQ(v[0], 0.25f);

    UndoManager::getSingleton()->undo();
    UndoManager::getSingleton()->undo();
    ASSERT_NE(entityOnNode("StylizedTexCube"), nullptr);
    EXPECT_EQ(entityOnNode("StylizedTexCube")->getSubEntity(0)->getMaterialName(), "SS_Orig");
}
