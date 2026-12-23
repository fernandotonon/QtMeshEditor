// VertexPaint (#631) — MCP tools: advertised, argument validation, live round trip through
// the real undo stack (needs a GL scene).

#include <gtest/gtest.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#define private public
#include "MCPServer.h"
#undef private

#include "EditableMesh.h"
#include "Manager.h"
#include "TestHelpers.h"
#include "UndoManager.h"
#include "VertexPaintController.h"
#include "VertexPaintTestFixtures.h"
#include "VertexShading.h"

#include <OgreEntity.h>
#include <OgreMeshManager.h>

namespace {
QString textOf(const QJsonObject& r)
{
    const QJsonArray c = r["content"].toArray();
    return c.isEmpty() ? QString() : c[0].toObject()["text"].toString();
}
QJsonObject jsonOf(const QJsonObject& r) { return QJsonDocument::fromJson(textOf(r).toUtf8()).object(); }
bool isError(const QJsonObject& r) { return r["isError"].toBool(); }
const std::string kNode = "mcp_vp_node";
const std::string kMesh = "mcp_vp_mesh";
}

class MCPServerVertexPaintTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        UndoManager::kill();
        Manager::kill();
        ASSERT_TRUE(tryInitOgre());
        createStandardOgreMaterials();
        UndoManager::getSingleton();
        server = std::make_unique<MCPServer>();
        EditableMesh em;
        em.subMeshes().push_back(VertexPaintFixtures::quadCube());
        auto* mgr = Manager::getSingletonPtr();
        auto* node = mgr->addSceneNode(QString::fromStdString(kNode));
        Ogre::MeshPtr mesh = em.createNewMesh(kMesh);
        writeNgonFacesToMesh(mesh.get(), em.subMeshes()); // the entity then reads back as 6 quads, not 12 triangles
        entity = mgr->createEntity(node, mesh);
        ASSERT_NE(entity, nullptr);
        name = QString::fromStdString(entity->getName());
    }
    void TearDown() override
    {
        server.reset();
        VertexPaintController::kill();
        UndoManager::kill();
        Manager::kill();
    }
    QJsonObject call(const char* tool, QJsonObject args) { return server->callTool(QString::fromLatin1(tool), args); }
    std::unique_ptr<MCPServer> server;
    Ogre::Entity* entity = nullptr;
    QString name;
};

TEST_F(MCPServerVertexPaintTest, ToolsAreAdvertised)
{
    QStringList names;
    for (const QJsonValue& t : server->buildToolsList()) names << t.toObject()["name"].toString();
    for (const char* n : {"set_face_shading_mode", "get_face_shading_summary", "fill_vertex_color", "extract_palette",
                          "quantize_to_palette", "bake_ao_to_vertex", "bake_dirt_to_vertex", "reset_vertex_alpha",
                          "eyedropper_sample", "set_vertex_paint_brush"})
        EXPECT_TRUE(names.contains(QLatin1String(n))) << n;
}

TEST_F(MCPServerVertexPaintTest, ValidationRejectsBadArguments)
{
    EXPECT_TRUE(isError(call("set_face_shading_mode", {})));
    EXPECT_TRUE(isError(call("set_face_shading_mode", {{"entity_name", "nope"}, {"faces", QJsonArray{0}}, {"mode", "flat"}})));
    EXPECT_TRUE(isError(call("set_face_shading_mode", {{"entity_name", name}, {"mode", "flat"}})));
    EXPECT_TRUE(isError(call("set_face_shading_mode", {{"entity_name", name}, {"faces", QJsonArray{0}}, {"mode", "shiny"}})));
    EXPECT_TRUE(isError(call("set_face_shading_mode", {{"entity_name", name}, {"faces", QJsonArray{-1}}, {"mode", "flat"}})));
    EXPECT_TRUE(isError(call("set_face_shading_mode", {{"entity_name", name}, {"faces", QJsonArray{99}}, {"mode", "flat"}})));
    EXPECT_TRUE(isError(call("set_face_shading_mode", {{"entity_name", name}, {"faces", QJsonArray{0}}, {"mode", "flat"}, {"keep_colours", "yes"}})));
    EXPECT_TRUE(isError(call("fill_vertex_color", {{"entity_name", name}, {"faces", QJsonArray{0}}})));
    EXPECT_TRUE(isError(call("fill_vertex_color", {{"entity_name", name}, {"faces", QJsonArray{0}}, {"colour", "notacolour"}})));
    EXPECT_TRUE(isError(call("fill_vertex_color", {{"entity_name", name}, {"faces", QJsonArray{0}}, {"colour", "#fff"}, {"mode", "weird"}})));
    EXPECT_TRUE(isError(call("fill_vertex_color", {{"entity_name", name}, {"mode", "random_palette"}})));
    EXPECT_TRUE(isError(call("extract_palette", {{"entity_name", name}, {"count", 0}})));
    EXPECT_TRUE(isError(call("extract_palette", {{"entity_name", name}, {"algorithm", "octree"}})));
    EXPECT_TRUE(isError(call("quantize_to_palette", {{"entity_name", name}})));
    EXPECT_TRUE(isError(call("quantize_to_palette", {{"entity_name", name}, {"palette", "No Such Palette"}})));
    EXPECT_TRUE(isError(call("quantize_to_palette", {{"entity_name", name}, {"palette", "Material Design"}, {"metric", "lab"}})));
    EXPECT_TRUE(isError(call("bake_ao_to_vertex", {{"entity_name", name}, {"target", "blue"}})));
    EXPECT_TRUE(isError(call("bake_ao_to_vertex", {{"entity_name", name}, {"samples", 100000}})));
    EXPECT_TRUE(isError(call("bake_ao_to_vertex", {{"entity_name", name}, {"mode", "add"}})));
    EXPECT_TRUE(isError(call("bake_dirt_to_vertex", {{"entity_name", name}, {"strength", 2}})));
    EXPECT_TRUE(isError(call("eyedropper_sample", {{"entity_name", name}})));
    EXPECT_TRUE(isError(call("eyedropper_sample", {{"entity_name", name}, {"face", 1.5}})));
    EXPECT_TRUE(isError(call("set_vertex_paint_brush", {{"stroke_shading", "diagonal"}})));
    EXPECT_TRUE(isError(call("set_vertex_paint_brush", {{"channel", "purple"}})));
    EXPECT_TRUE(isError(call("set_vertex_paint_brush", {{"pressure", 3}})));
}

TEST_F(MCPServerVertexPaintTest, ShadingRoundTripThroughTheUndoStack)
{
    auto r = call("set_face_shading_mode", {{"entity_name", name}, {"faces", QJsonArray{0, 1}}, {"mode", "flat"}});
    ASSERT_FALSE(isError(r)) << textOf(r).toStdString();
    EXPECT_TRUE(jsonOf(r)["topologyChanged"].toBool());
    auto sum = jsonOf(call("get_face_shading_summary", {{"entity_name", name}}));
    EXPECT_EQ(sum["flat"].toInt(), 2);
    EXPECT_EQ(sum["smooth"].toInt(), 4);

    r = call("fill_vertex_color", {{"entity_name", name}, {"faces", QJsonArray{0}}, {"colour", "#ff0000"}});
    ASSERT_FALSE(isError(r)) << textOf(r).toStdString();
    const auto e = call("eyedropper_sample", {{"entity_name", name}, {"face", 0}});
    ASSERT_FALSE(isError(e));
    EXPECT_EQ(jsonOf(e)["colour"].toString(), QStringLiteral("#ff0000"));
    EXPECT_EQ(jsonOf(e)["mode"].toString(), QStringLiteral("flat"));

    EXPECT_FALSE(isError(call("undo", {})));
    EXPECT_FALSE(isError(call("undo", {})));
    sum = jsonOf(call("get_face_shading_summary", {{"entity_name", name}}));
    EXPECT_EQ(sum["flat"].toInt(), 0);
}

TEST_F(MCPServerVertexPaintTest, PalettesBakesAndBrushSettings)
{
    auto r = call("extract_palette", {{"entity_name", name}, {"count", 4}});
    ASSERT_FALSE(isError(r));
    EXPECT_GE(jsonOf(r)["count"].toInt(), 1);
    r = call("quantize_to_palette", {{"entity_name", name}, {"swatches", QJsonArray{"#ff0000", "#0000ff"}}, {"metric", "ciede2000"}});
    EXPECT_FALSE(isError(r)) << textOf(r).toStdString();
    r = call("quantize_to_palette", {{"entity_name", name}, {"ps1", true}});
    EXPECT_FALSE(isError(r));
    EXPECT_FALSE(isError(call("bake_ao_to_vertex", {{"entity_name", name}, {"samples", 8}, {"distance", 50}})));
    EXPECT_FALSE(isError(call("bake_dirt_to_vertex", {{"entity_name", name}, {"colour", "#202020"}})));
    EXPECT_FALSE(isError(call("reset_vertex_alpha", {{"entity_name", name}})));

    r = call("set_vertex_paint_brush", {{"stroke_shading", "flat"}, {"channel", "alpha"}, {"pressure", 0.5}});
    ASSERT_FALSE(isError(r));
    EXPECT_EQ(jsonOf(r)["stroke_shading"].toString(), QStringLiteral("flat"));
    EXPECT_EQ(jsonOf(r)["channel"].toString(), QStringLiteral("alpha"));
    call("set_vertex_paint_brush", {{"stroke_shading", "inherit"}, {"channel", "all"}, {"pressure", 1}});
}
