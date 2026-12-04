// VertexPaint (#631): controller-level operations on a real entity — shading modes with
// vertex split + undo, fills, palette quantise, AO / dirt bakes, eyedropper, persistence,
// the live brush and the stroke undo. Needs a GL scene (Ogre buffers) like the other
// entity-level suites; the pure logic is covered in VertexShadingMode_test.cpp & friends.

#include <gtest/gtest.h>
#include <QJsonArray>
#include <QJsonObject>

#include "EditableMesh.h"
#include "Manager.h"
#include "SceneOps.h"
#include "TestHelpers.h"
#include "UndoManager.h"
#include "VertexPaintController.h"
#include "VertexPaintTestFixtures.h"
#include "VertexShading.h"
#include "commands/VertexPaintCommands.h"

#include <OgreEntity.h>
#include <OgreMesh.h>
#include <OgreMeshManager.h>

namespace {

const std::string kNode = "vp_ctrl_node";
const std::string kMesh = "vp_ctrl_mesh";

std::vector<EditableSubMesh> readSubs(Ogre::Entity* e) { return VertexPaintController::readSubMeshes(e); }

size_t vertexCount(Ogre::Entity* e)
{
    size_t n = 0;
    for (const auto& s : readSubs(e)) n += s.vertices.size();
    return n;
}

Ogre::ColourValue colourOfFace(Ogre::Entity* e, size_t face) { return VertexShading::faceColour(readSubs(e)[0], face); }

} // namespace

class VertexPaintControllerTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        UndoManager::kill();
        Manager::kill();
        ASSERT_TRUE(tryInitOgre());
        createStandardOgreMaterials();
        UndoManager::getSingleton();
        EditableMesh em;
        em.subMeshes().push_back(VertexPaintFixtures::quadCube());
        Ogre::MeshPtr mesh = em.createNewMesh(kMesh, /*recomputeNormals=*/true);
        ASSERT_TRUE(mesh);
        writeNgonFacesToMesh(mesh.get(), em.subMeshes()); // the entity then reads back as 6 quads, not 12 triangles
        auto* mgr = Manager::getSingletonPtr();
        auto* node = mgr->addSceneNode(QString::fromStdString(kNode));
        entity = mgr->createEntity(node, mesh);
        ASSERT_NE(entity, nullptr);
    }
    void TearDown() override
    {
        VertexPaintController::kill();
        UndoManager::kill();
        Manager::kill();
    }
    Ogre::Entity* entity = nullptr;
};

namespace {
QJsonObject baryOpts(std::initializer_list<double> v)
{
    QJsonArray a;
    for (double d : v) a.append(d);
    QJsonObject o;
    o.insert(QStringLiteral("barycentric"), a);
    return o;
}
} // namespace

TEST_F(VertexPaintControllerTest, FlatSplitsVerticesAndUndoRestoresThemExactly)
{
    const size_t before = vertexCount(entity);
    const std::string entityName = entity->getName();
    const auto r = VertexPaintController::setShadingMode(entity, {0}, FaceShadingMode::Flat, /*flatten=*/false);
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    EXPECT_TRUE(r.topologyChanged);
    EXPECT_EQ(vertexCount(entity), before + 4);
    EXPECT_EQ(VertexShading::summarize(readSubs(entity)).flat, 1);

    UndoManager::getSingleton()->undo();
    entity = SceneOps::findEntity(entityName); // undo may recreate the entity
    ASSERT_NE(entity, nullptr);
    EXPECT_EQ(vertexCount(entity), before);
    EXPECT_EQ(VertexShading::summarize(readSubs(entity)).flat, 0);

    UndoManager::getSingleton()->redo();
    EXPECT_EQ(vertexCount(entity), before + 4);
    EXPECT_EQ(VertexShading::summarize(readSubs(entity)).flat, 1);
}

TEST_F(VertexPaintControllerTest, ShadingModesPersistOnTheMeshAcrossReloads)
{
    ASSERT_TRUE(VertexPaintController::setShadingMode(entity, {1, 2}, FaceShadingMode::Flat, true).ok);
    ASSERT_TRUE(VertexPaintController::setShadingMode(entity, {3}, FaceShadingMode::Textured, true).ok);
    const auto subs = readSubs(entity); // a fresh EditableMesh built from the Ogre mesh
    EXPECT_EQ(VertexShading::modeOf(subs[0], 1), FaceShadingMode::Flat);
    EXPECT_EQ(VertexShading::modeOf(subs[0], 2), FaceShadingMode::Flat);
    EXPECT_EQ(VertexShading::modeOf(subs[0], 3), FaceShadingMode::Textured);
    EXPECT_EQ(VertexShading::modeOf(subs[0], 0), FaceShadingMode::Smooth);
    // The split bookkeeping travels too, so turning a face smooth again can merge it back.
    EXPECT_FALSE(subs[0].splitOrigin.empty());
    ASSERT_TRUE(VertexPaintController::setShadingMode(entity, {1, 2}, FaceShadingMode::Smooth, false).ok);
    ASSERT_TRUE(VertexPaintController::setShadingMode(entity, {3}, FaceShadingMode::Smooth, false).ok);
    EXPECT_EQ(vertexCount(entity), 8u);
}

TEST_F(VertexPaintControllerTest, FlatFaceColourDoesNotBleedOnTheEntity)
{
    ASSERT_TRUE(VertexPaintController::setShadingMode(entity, {0}, FaceShadingMode::Flat, true).ok);
    const auto r = VertexPaintController::fillFaces(entity, {0}, QColor(255, 0, 0));
    ASSERT_TRUE(r.ok);
    EXPECT_NEAR(colourOfFace(entity, 0).r, 1.0f, 1e-2f);
    EXPECT_NEAR(colourOfFace(entity, 0).g, 0.0f, 1e-2f);
    for (size_t f = 1; f < 6; ++f) EXPECT_NEAR(colourOfFace(entity, f).g, 1.0f, 1e-2f) << f;
}

TEST_F(VertexPaintControllerTest, SmoothFillSeparatesFromNeighboursAndIsOneUndoStep)
{
    const int steps = UndoManager::getSingleton()->stack()->count();
    ASSERT_TRUE(VertexPaintController::fillFaces(entity, {5}, QColor(0, 0, 255)).ok);
    EXPECT_EQ(UndoManager::getSingleton()->stack()->count(), steps + 1);
    EXPECT_NEAR(colourOfFace(entity, 5).b, 1.0f, 1e-2f);
    EXPECT_NEAR(colourOfFace(entity, 5).r, 0.0f, 1e-2f);
    // Face 2 shares an edge with face 5: it keeps its white corners (no bleed).
    EXPECT_NEAR(colourOfFace(entity, 2).r, 1.0f, 1e-2f);
    EXPECT_NEAR(colourOfFace(entity, 2).g, 1.0f, 1e-2f);
    EXPECT_NEAR(colourOfFace(entity, 2).b, 1.0f, 1e-2f);
}

TEST_F(VertexPaintControllerTest, InvalidFaceIndexFailsWithoutChangingAnything)
{
    const int steps = UndoManager::getSingleton()->stack()->count();
    const auto r = VertexPaintController::setShadingMode(entity, {0, 99}, FaceShadingMode::Flat, true);
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.error.isEmpty());
    EXPECT_EQ(UndoManager::getSingleton()->stack()->count(), steps);
    EXPECT_EQ(vertexCount(entity), 8u);
}

TEST_F(VertexPaintControllerTest, FillModesAndPalettes)
{
    VertexPaint::IslandOptions island;
    island.stopAtSharpEdge = true;
    island.sharpAngleDeg = 30.0f;
    auto r = VertexPaintController::fillByMode(entity, "island", {0}, QColor(255, 255, 0), island);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.details.value("facesFilled").toInt(), 1); // a cube's faces are 90 degrees apart
    r = VertexPaintController::fillByMode(entity, "material", {0}, QColor(0, 255, 255), island);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.details.value("facesFilled").toInt(), 6);
    EXPECT_FALSE(VertexPaintController::fillByMode(entity, "bogus", {0}, QColor(), island).ok);

    const std::vector<VertexPalette::Swatch> pal = VertexPaintController::paletteByName("Material Design");
    ASSERT_FALSE(pal.empty());
    r = VertexPaintController::fillRandomPalette(entity, {}, pal, 7);
    ASSERT_TRUE(r.ok);
    const auto first = readSubs(entity)[0].vertices;
    VertexPaintController::fillRandomPalette(entity, {}, pal, 7);
    const auto again = readSubs(entity)[0].vertices;
    ASSERT_EQ(first.size(), again.size());
    for (size_t i = 0; i < first.size(); ++i) EXPECT_EQ(first[i].color, again[i].color); // reproducible

    EXPECT_TRUE(VertexPaintController::fillGradient(entity, {}, QColor(255, 0, 0), QColor(0, 0, 255),
                                                    VertexPaint::GradientShape::Linear).ok);
}

TEST_F(VertexPaintControllerTest, QuantiseAndPs1)
{
    ASSERT_TRUE(VertexPaintController::fillFaces(entity, {0}, QColor(250, 10, 10)).ok);
    const std::vector<VertexPalette::Swatch> pal{{255, 0, 0}, {0, 0, 255}};
    const auto r = VertexPaintController::quantizeToPalette(entity, pal, VertexPalette::Metric::Ciede2000);
    ASSERT_TRUE(r.ok);
    EXPECT_NEAR(colourOfFace(entity, 0).b, 0.0f, 1e-2f);
    EXPECT_FALSE(VertexPaintController::quantizeToPalette(entity, {}, VertexPalette::Metric::Rgb).ok);

    ASSERT_TRUE(VertexPaintController::fillFaces(entity, {1}, QColor(129, 77, 201)).ok);
    ASSERT_TRUE(VertexPaintController::quantizeToPs1(entity).ok);
    const auto afterPs1 = readSubs(entity);
    for (const auto& v : afterPs1[0].vertices) {
        const int r8 = static_cast<int>(std::lround(v.color.r * 255.0f));
        EXPECT_EQ(VertexPalette::ps1Quantize8(static_cast<uint8_t>(r8)), r8); // already a PS1 value
    }
    const auto ex = VertexPaintController::extractPalette(entity, 4, VertexPalette::Algorithm::KMeans);
    ASSERT_TRUE(ex.ok);
    EXPECT_GE(ex.details.value("count").toInt(), 1);
}

TEST_F(VertexPaintControllerTest, BakesAreUndoableAndAlphaCanBePaintedAndReset)
{
    VertexBake::AoOptions ao;
    ao.target = VertexBake::AoTarget::Alpha;
    ao.samples = 8;
    ao.distanceFraction = 0.5f;
    int steps = UndoManager::getSingleton()->stack()->count();
    const auto r = VertexPaintController::bakeAo(entity, ao);
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    EXPECT_EQ(UndoManager::getSingleton()->stack()->count(), r.changed ? steps + 1 : steps);
    EXPECT_EQ(r.details.value("verticesBaked").toInt(), static_cast<int>(vertexCount(entity)));

    // Per-vertex alpha is a paintable channel; reset puts it back without touching RGB.
    steps = UndoManager::getSingleton()->stack()->count();
    ASSERT_TRUE(VertexPaintController::fillFaces(entity, {0}, QColor::fromRgbF(1, 0, 0, 0.5), VertexPaint::ChA).ok);
    EXPECT_EQ(UndoManager::getSingleton()->stack()->count(), steps + 1);
    EXPECT_TRUE(VertexBake::hasVertexAlpha(readSubs(entity)));
    ASSERT_TRUE(VertexPaintController::resetAlpha(entity).ok);
    EXPECT_FALSE(VertexBake::hasVertexAlpha(readSubs(entity)));
    EXPECT_TRUE(VertexPaintController::bakeDirt(entity, VertexBake::DirtOptions{}).ok);
}

TEST_F(VertexPaintControllerTest, EyedropperReadsFlatAndSmoothFaces)
{
    ASSERT_TRUE(VertexPaintController::setShadingMode(entity, {0}, FaceShadingMode::Flat, true).ok);
    ASSERT_TRUE(VertexPaintController::fillFaces(entity, {0}, QColor(10, 200, 30)).ok);
    auto r = VertexPaintController::eyedropper(entity, 0, {});
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.details.value("colour").toString(), QStringLiteral("#0ac81e"));
    EXPECT_EQ(r.details.value("mode").toString(), QStringLiteral("flat"));
    r = VertexPaintController::eyedropper(entity, 1, baryOpts({1.0, 1.0, 1.0}));
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.details.value("mode").toString(), QStringLiteral("smooth"));
    EXPECT_FALSE(VertexPaintController::eyedropper(entity, 99, {}).ok);
    EXPECT_FALSE(VertexPaintController::eyedropper(entity, 1, baryOpts({1.0, 2.0})).ok);
}

TEST_F(VertexPaintControllerTest, LiveBrushHonoursStrokeOverrideChannelAndPressure)
{
    auto* vp = VertexPaintController::instance();
    EditableMesh em;
    ASSERT_TRUE(em.loadFromEntity(entity));
    VertexPaint::BrushParams p;
    p.center = Ogre::Vector3(0, 0, -0.5f);
    p.radius = 0.3f;
    p.colour = Ogre::ColourValue(1, 0, 0, 1);
    p.strength = 1.0f;
    p.falloff = 0.0f;

    vp->setStrokeShading(static_cast<int>(VertexPaint::StrokeShading::Flat));
    vp->setChannelMode("colour");
    bool topology = false;
    EXPECT_TRUE(vp->paintDab(em, entity, p, 0, Ogre::Vector3::ZERO, &topology));
    EXPECT_TRUE(topology); // Paint-as-Flat split the touched faces
    EXPECT_GE(VertexShading::summarize(em.subMeshes()).flat, 1);
    for (const auto& v : em.subMeshes()[0].vertices) EXPECT_FLOAT_EQ(v.color.a, 1.0f); // alpha untouched

    vp->setPenPressure(0.0); // pen lifted: nothing happens
    EXPECT_FALSE(vp->paintDab(em, entity, p, 0, Ogre::Vector3::ZERO, &topology));
    vp->setPenPressure(1.0);
    vp->setStrokeShading(0);
    vp->setChannelMode("all");
}

TEST_F(VertexPaintControllerTest, StrokeUndoIsOneStepAndRestoresTheBeforeState)
{
    auto* vp = VertexPaintController::instance();
    EditableMesh em;
    ASSERT_TRUE(em.loadFromEntity(entity));
    const auto before = em.subMeshes();
    VertexPaint::BrushParams p;
    p.center = Ogre::Vector3(-0.5f, -0.5f, -0.5f);
    p.radius = 0.4f;
    p.colour = Ogre::ColourValue(0, 1, 0, 1);
    p.strength = 1.0f;
    ASSERT_TRUE(vp->paintDab(em, entity, p, 0, Ogre::Vector3::ZERO, nullptr));
    const int steps = UndoManager::getSingleton()->stack()->count();
    vp->finishStroke(entity, before, em.subMeshes());
    EXPECT_EQ(UndoManager::getSingleton()->stack()->count(), steps + 1);
    UndoManager::getSingleton()->undo();
    const auto restored = readSubs(entity);
    for (const auto& v : restored[0].vertices) {
        EXPECT_NEAR(v.color.g, 1.0f, 1e-2f);
        EXPECT_NEAR(v.color.r, 1.0f, 1e-2f);
    }
}

TEST_F(VertexPaintControllerTest, LiveBrushSettingsClampAndValidate)
{
    auto* vp = VertexPaintController::instance();
    vp->setPenPressure(5.0);
    EXPECT_DOUBLE_EQ(vp->penPressure(), 1.0);
    vp->setChannelMode("bogus");
    EXPECT_NE(vp->channelMode(), QStringLiteral("bogus"));
    vp->setStrokeShading(9);
    EXPECT_EQ(vp->strokeShading(), 2);
    vp->setStrokeShading(0);
}

TEST(VertexPaintControllerPure, ResolveFacesValidatesTheGlobalSpace)
{
    std::vector<EditableSubMesh> subs{VertexPaintFixtures::plane(1), VertexPaintFixtures::plane(2)}; // 2 + 8 faces
    std::vector<VertexPaint::FaceRef> out;
    QString err;
    EXPECT_TRUE(VertexPaintController::resolveFaces(subs, {0, 2, 9}, false, &out, &err));
    ASSERT_EQ(out.size(), 3u);
    EXPECT_EQ(out[1].sub, 1u);
    EXPECT_FALSE(VertexPaintController::resolveFaces(subs, {10}, false, &out, &err));
    EXPECT_FALSE(err.isEmpty());
    EXPECT_FALSE(VertexPaintController::resolveFaces(subs, {-1}, false, &out, &err));
    EXPECT_FALSE(VertexPaintController::resolveFaces(subs, {}, false, &out, &err));
    EXPECT_TRUE(VertexPaintController::resolveFaces(subs, {}, true, &out, &err));
    EXPECT_EQ(out.size(), 10u);
}
