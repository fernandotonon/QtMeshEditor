// SceneOps (#623) — MCP tools: advertised, argument validation, live round trip
// through the real undo stack (needs a GL scene; skipped by CI's headless lane
// only if Ogre cannot start).

#include <gtest/gtest.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#define private public
#include "MCPServer.h"
#undef private

#include "UndoManager.h"
#include "Manager.h"
#include "SceneOps.h"
#include "TestHelpers.h"

#include <OgreEntity.h>
#include <OgreMeshManager.h>

namespace {
QString textOf(const QJsonObject& r)
{
    const QJsonArray c = r["content"].toArray();
    return c.isEmpty() ? QString() : c[0].toObject()["text"].toString();
}
bool isError(const QJsonObject& r) { return r["isError"].toBool(); }
const std::string kNode = "mcp_sceneops_node";
const std::string kMesh = "mcp_sceneops_mesh";
}

class MCPServerSceneOpsTest : public ::testing::Test {
protected:
    void SetUp() override {
        UndoManager::kill();
        Manager::kill();
        ASSERT_TRUE(tryInitOgre());
        createStandardOgreMaterials();
        UndoManager::getSingleton();
        server = std::make_unique<MCPServer>();
        auto* mgr = Manager::getSingletonPtr();
        auto* node = mgr->addSceneNode(QString::fromStdString(kNode));
        entity = mgr->createEntity(node, createInMemoryMeshSharedVertsPlusLocalSubmesh(kMesh));
        ASSERT_NE(entity, nullptr);
    }
    void TearDown() override {
        server.reset();
        UndoManager::kill();
        Manager::kill();
    }
    QJsonObject call(const char* tool, QJsonObject args) {
        return server->callTool(QString::fromLatin1(tool), args);
    }
    std::unique_ptr<MCPServer> server;
    Ogre::Entity* entity = nullptr;
};

TEST_F(MCPServerSceneOpsTest, ToolsAreAdvertised) {
    QStringList names;
    for (const QJsonValue& t : server->buildToolsList()) names << t.toObject()["name"].toString();
    for (const char* n : {"list_submeshes", "set_submesh_visible", "move_submesh", "join_submeshes",
                          "split_submesh", "remove_submesh", "move_entity", "undo", "redo"})
        EXPECT_TRUE(names.contains(QLatin1String(n))) << n;
}

TEST_F(MCPServerSceneOpsTest, ValidationRejectsBadArguments) {
    const QString e = QString::fromStdString(kNode);
    EXPECT_TRUE(isError(call("join_submeshes", {{"entity_name", e}})));
    EXPECT_TRUE(isError(call("join_submeshes", {{"entity_name", e}, {"submesh_indices", "0,1"}})));
    EXPECT_TRUE(isError(call("remove_submesh", {{"entity_name", "nope"}, {"submesh_index", 0}})));
    EXPECT_TRUE(isError(call("remove_submesh", {{"entity_name", e}, {"submesh_index", 1.5}})));
    EXPECT_TRUE(isError(call("set_submesh_visible", {{"entity_name", e}, {"submesh_index", 0}, {"visible", "no"}})));
    EXPECT_TRUE(isError(call("set_submesh_visible", {{"entity_name", e}, {"submesh_index", 9}, {"visible", true}})));
    EXPECT_TRUE(isError(call("split_submesh", {{"entity_name", e}, {"submesh_index", 0}, {"mode", "bogus"}})));
    EXPECT_TRUE(isError(call("split_submesh", {{"entity_name", e}, {"submesh_index", 0}, {"mode", "selection"}})));
    EXPECT_TRUE(isError(call("split_submesh", {{"entity_name", e}, {"submesh_index", 0}, {"mode", "material"}})));
    EXPECT_TRUE(isError(call("move_entity", {{"entity_name", e}, {"target_node", "nope"}})));
    EXPECT_TRUE(isError(call("undo", {})));
}

TEST_F(MCPServerSceneOpsTest, JoinRemoveRoundTripThroughUndo) {
    const QString e = QString::fromStdString(kNode);
    auto count = [&]() { return SceneOps::findEntity(kNode)->getNumSubEntities(); };
    ASSERT_EQ(count(), 2u);
    ASSERT_FALSE(isError(call("join_submeshes", {{"entity_name", e}, {"submesh_indices", QJsonArray{0, 1}}})));
    EXPECT_EQ(count(), 1u);
    EXPECT_TRUE(isError(call("remove_submesh", {{"entity_name", e}, {"submesh_index", 0}}))); // only one left
    ASSERT_FALSE(isError(call("undo", {})));
    EXPECT_EQ(count(), 2u);
    ASSERT_FALSE(isError(call("remove_submesh", {{"entity_name", e}, {"submesh_index", 1}})));
    EXPECT_EQ(count(), 1u);
    ASSERT_FALSE(isError(call("undo", {})));
    ASSERT_FALSE(isError(call("set_submesh_visible", {{"entity_name", e}, {"submesh_index", 1}, {"visible", false}})));
    EXPECT_FALSE(SceneOps::isSubEntityVisible(kNode, 1));
    ASSERT_FALSE(isError(call("undo", {})));
    EXPECT_TRUE(SceneOps::isSubEntityVisible(kNode, 1));
    EXPECT_FALSE(isError(call("list_submeshes", {})));
}
