// #564 — MCP rig tools: schema advertised, argument validation, live round trip.

#include <gtest/gtest.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#define private public
#include "MCPServer.h"
#undef private

#include "SkeletonEditor.h"
#include "UndoManager.h"
#include "AnimationControlController.h"
#include "SelectionSet.h"
#include "Manager.h"
#include "TestHelpers.h"

#include <OgreEntity.h>
#include <OgreSkeleton.h>

namespace {
QString textOf(const QJsonObject& r)
{
    const QJsonArray c = r["content"].toArray();
    return c.isEmpty() ? QString() : c[0].toObject()["text"].toString();
}
QJsonObject payload(const QJsonObject& r) { return QJsonDocument::fromJson(textOf(r).toUtf8()).object(); }
}

class MCPServerRigTest : public ::testing::Test {
protected:
    void SetUp() override {
        SkeletonEditor::kill();
        UndoManager::kill();
        AnimationControlController::kill();
        Manager::kill();
        ASSERT_TRUE(tryInitOgre());
        createStandardOgreMaterials();
        ASSERT_TRUE(canLoadMeshFiles());
        UndoManager::getSingleton();
        server = std::make_unique<MCPServer>();
    }
    void TearDown() override {
        server.reset();
        SkeletonEditor::kill();
        UndoManager::kill();
        AnimationControlController::kill();
        Manager::kill();
    }
    std::unique_ptr<MCPServer> server;
};

TEST_F(MCPServerRigTest, ToolsAreAdvertisedAndDispatched) {
    const QJsonArray tools = server->buildToolsList();
    QStringList names;
    for (const QJsonValue& t : tools) names << t.toObject()["name"].toString();
    for (const char* n : {"list_bones", "add_bone", "remove_bone", "rename_bone", "duplicate_bone",
                          "reparent_bone", "attach_bone_to_entity", "capture_rest_pose",
                          "reset_rest_pose", "snap_bones_to_pose", "normalize_weights",
                          "smooth_weights", "limit_weights", "paint_skin_weight",
                          "set_bone_display", "add_bone_group", "set_bone_layer"})
        EXPECT_TRUE(names.contains(QLatin1String(n))) << n;
}

TEST_F(MCPServerRigTest, RejectsBadArgumentsAndMissingEntity) {
    EXPECT_TRUE(server->toolAddBone({{"name", "T"}, {"entity_name", "Nope"}})["isError"].toBool());
    EXPECT_TRUE(server->toolListBones({})["isError"].toBool()) << "nothing selected";

    Ogre::Entity* e = createAnimatedTestEntity("MCPRig_Args");
    ASSERT_NE(e, nullptr);
    const QString en = QString::fromStdString(e->getName());
    EXPECT_TRUE(server->toolAddBone({{"entity_name", en}})["isError"].toBool());                         // no name
    EXPECT_TRUE(server->toolAddBone({{"entity_name", en}, {"name", 5}})["isError"].toBool());            // not a string
    EXPECT_TRUE(server->toolAddBone({{"entity_name", en}, {"name", "A"},
                                     {"position", QJsonArray{1, 2}}})["isError"].toBool());              // bad vec
    EXPECT_TRUE(server->toolRemoveBone({{"entity_name", en}, {"bone", "Child"},
                                        {"transfer_weights", "false"}})["isError"].toBool());            // string bool
    EXPECT_TRUE(server->toolSmoothWeights({{"entity_name", en}, {"iterations", 0}})["isError"].toBool());
    EXPECT_TRUE(server->toolLimitWeights({{"entity_name", en}, {"max_influences", 9}})["isError"].toBool());
    EXPECT_TRUE(server->toolSetBoneLayer({{"entity_name", en}, {"bone", "Root"}, {"layer", 99}})["isError"].toBool());
    EXPECT_TRUE(server->toolSetBoneDisplay({{"entity_name", en}, {"bone", "Root"},
                                            {"shape", "teapot"}})["isError"].toBool());
    EXPECT_TRUE(server->toolPaintSkinWeight({{"entity_name", en}, {"bone", "Root"}})["isError"].toBool());
    EXPECT_TRUE(server->toolSnapBonesToPose({{"entity_name", en}})["isError"].toBool());
}

TEST_F(MCPServerRigTest, AddRenameRemoveAreUndoable) {
    Ogre::Entity* e = createAnimatedTestEntity("MCPRig_Round");
    ASSERT_NE(e, nullptr);
    const QString en = QString::fromStdString(e->getName());

    auto r = server->toolAddBone({{"entity_name", en}, {"name", "Tail"}, {"parent", "Root"},
                                  {"position", QJsonArray{0, 1, 0}}});
    ASSERT_FALSE(r["isError"].toBool()) << textOf(r).toStdString();
    EXPECT_EQ(payload(r)["bone"].toString(), "Tail");
    ASSERT_FALSE(server->toolRenameBone({{"entity_name", en}, {"bone", "Tail"}, {"new_name", "TailA"}})["isError"].toBool());
    EXPECT_TRUE(e->getMesh()->getSkeleton()->hasBone("TailA"));

    UndoManager::getSingleton()->undo();   // rename
    EXPECT_TRUE(e->getMesh()->getSkeleton()->hasBone("Tail"));
    UndoManager::getSingleton()->undo();   // add
    EXPECT_FALSE(e->getMesh()->getSkeleton()->hasBone("Tail"));

    const auto list = payload(server->toolListBones({{"entity_name", en}}));
    EXPECT_EQ(list["boneCount"].toInt(), 2);
}

TEST_F(MCPServerRigTest, DisplayGroupAndLayerTools) {
    Ogre::Entity* e = createAnimatedTestEntity("MCPRig_Disp");
    ASSERT_NE(e, nullptr);
    const QString en = QString::fromStdString(e->getName());
    auto r = server->toolSetBoneDisplay({{"entity_name", en}, {"bone", "Root"}, {"shape", "sphere"},
                                         {"color", "#ff8800"}});
    ASSERT_FALSE(r["isError"].toBool()) << textOf(r).toStdString();
    EXPECT_EQ(payload(r)["shape"].toString(), "sphere");
    r = server->toolAddBoneGroup({{"entity_name", en}, {"name", "Core"}, {"bone", "Root"}});
    ASSERT_FALSE(r["isError"].toBool()) << textOf(r).toStdString();
    EXPECT_TRUE(server->toolAddBoneGroup({{"entity_name", en}, {"name", "Core"}})["isError"].toBool()) << "duplicate";
    r = server->toolSetBoneLayer({{"entity_name", en}, {"bone", "Root"}, {"layer", 2}});
    ASSERT_FALSE(r["isError"].toBool()) << textOf(r).toStdString();
    EXPECT_EQ(payload(r)["boneLayers"].toString().at(2), QChar('1'));
}
