// #564 — RigOps: the shared core behind `qtmesh rig` and the MCP rig tools.

#include <gtest/gtest.h>

#include <QApplication>
#include <QCoreApplication>
#include <QThread>

#include "RigOps.h"
#include "SkeletonEditor.h"
#include "UndoManager.h"
#include "AnimationControlController.h"
#include "Manager.h"
#include "TestHelpers.h"

#include <OgreBone.h>
#include <OgreEntity.h>
#include <OgreSkeleton.h>

class RigOpsTest : public ::testing::Test {
protected:
    void SetUp() override {
        SkeletonEditor::kill();
        UndoManager::kill();
        AnimationControlController::kill();
        Manager::kill();
        QThread::msleep(20);
        ASSERT_TRUE(tryInitOgre()) << "Ogre init failed (Xvfb/GL required in CI)";
        createStandardOgreMaterials();
        ASSERT_TRUE(canLoadMeshFiles());
        UndoManager::getSingleton();
    }
    void TearDown() override {
        SkeletonEditor::kill();
        UndoManager::kill();
        AnimationControlController::kill();
        Manager::kill();
        if (auto* a = QCoreApplication::instance()) a->processEvents();
        QThread::msleep(20);
    }
};

TEST_F(RigOpsTest, ListBonesReportsHierarchyAndWeights) {
    Ogre::Entity* e = createAnimatedTestEntity("RigOps_List");
    ASSERT_NE(e, nullptr);
    const auto r = RigOps::listBones(e);
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    EXPECT_EQ(r.data["boneCount"].toInt(), 2);
    const auto bones = r.data["bones"].toArray();
    EXPECT_EQ(bones[1].toObject()["parent"].toString(), "Root");
}

TEST_F(RigOpsTest, AddBoneWithPositionAndRejectsDuplicatesAndBadParent) {
    Ogre::Entity* e = createAnimatedTestEntity("RigOps_Add");
    ASSERT_NE(e, nullptr);
    const auto r = RigOps::addBone(e, "Tail", "Root", Ogre::Vector3(0, 1, 2), false);
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    Ogre::Bone* b = e->getMesh()->getSkeleton()->getBone("Tail");
    EXPECT_FLOAT_EQ(b->getPosition().y, 1.f);
    EXPECT_FLOAT_EQ(b->getPosition().z, 2.f);

    EXPECT_FALSE(RigOps::addBone(e, "Tail", "Root", std::nullopt, false).ok);   // exists
    EXPECT_FALSE(RigOps::addBone(e, "X", "NoSuchParent", std::nullopt, false).ok);
    EXPECT_FALSE(RigOps::addBone(e, "", "Root", std::nullopt, false).ok);
}

TEST_F(RigOpsTest, RenameReparentDuplicateRemove) {
    Ogre::Entity* e = createAnimatedTestEntity("RigOps_Edit");
    ASSERT_NE(e, nullptr);
    ASSERT_TRUE(RigOps::renameBone(e, "Child", "Arm", false).ok);
    EXPECT_TRUE(e->getMesh()->getSkeleton()->hasBone("Arm"));
    EXPECT_FALSE(RigOps::renameBone(e, "Arm", "Root", false).ok);          // name taken
    EXPECT_FALSE(RigOps::renameBone(e, "Ghost", "Z", false).ok);

    const auto dup = RigOps::duplicateBone(e, "Arm", false);
    ASSERT_TRUE(dup.ok) << dup.error.toStdString();
    EXPECT_NE(dup.data["bone"].toString(), "Arm");

    // reparent under its own descendant → rejected (no cycle)
    EXPECT_FALSE(RigOps::reparentBone(e, "Root", "Arm", true, false).ok);
    ASSERT_TRUE(RigOps::reparentBone(e, dup.data["bone"].toString(), "Root", true, false).ok);

    ASSERT_TRUE(RigOps::removeBone(e, dup.data["bone"].toString(), false, true, false).ok);
    EXPECT_FALSE(RigOps::removeBone(e, "Ghost", false, true, false).ok);
}

TEST_F(RigOpsTest, UndoablePathPushesOneCommandThatUndoes) {
    Ogre::Entity* e = createAnimatedTestEntity("RigOps_Undo");
    ASSERT_NE(e, nullptr);
    ASSERT_TRUE(RigOps::addBone(e, "Tail", "Root", std::nullopt, true).ok);
    EXPECT_EQ(UndoManager::getSingleton()->stack()->count(), 1);
    EXPECT_TRUE(e->getMesh()->getSkeleton()->hasBone("Tail"));
    UndoManager::getSingleton()->undo();
    EXPECT_FALSE(e->getMesh()->getSkeleton()->hasBone("Tail"));
}

TEST_F(RigOpsTest, RestPoseCaptureAndWeightOps) {
    Ogre::Entity* e = createAnimatedTestEntity("RigOps_Rest");
    ASSERT_NE(e, nullptr);
    EXPECT_TRUE(RigOps::captureRestPose(e, {}, false).ok);
    EXPECT_FALSE(RigOps::captureRestPose(e, {"Ghost"}, false).ok);

    QString err;
    EXPECT_FALSE(RigOps::poseAt(e, "NoAnim", 0.f, &err));
    EXPECT_FALSE(err.isEmpty());
    EXPECT_TRUE(RigOps::poseAt(e, "TestAnim", 0.5f, &err));

    EXPECT_TRUE(RigOps::weightOp(e, RigOps::WeightOp::Normalize, 0).ok);
    EXPECT_TRUE(RigOps::weightOp(e, RigOps::WeightOp::Limit, 1).ok);
    EXPECT_FALSE(RigOps::weightOp(e, RigOps::WeightOp::Limit, 0).ok);
}

TEST_F(RigOpsTest, PaintStrokesValidatesAndApplies) {
    Ogre::Entity* e = createAnimatedTestEntity("RigOps_Paint");
    ASSERT_NE(e, nullptr);
    EXPECT_FALSE(RigOps::paintStrokes(e, {}).ok);
    QJsonArray bad{QJsonObject{{"bone", "Nope"}, {"center", QJsonArray{0, 0, 0}}, {"radius", 1.0}}};
    EXPECT_FALSE(RigOps::paintStrokes(e, bad).ok);
    QJsonArray noCenter{QJsonObject{{"bone", "Root"}, {"radius", 1.0}}};
    EXPECT_FALSE(RigOps::paintStrokes(e, noCenter).ok);
    QJsonArray badMode{QJsonObject{{"bone", "Root"}, {"center", QJsonArray{0, 0, 0}}, {"radius", 1.0}, {"mode", "smear"}}};
    EXPECT_FALSE(RigOps::paintStrokes(e, badMode).ok);
    QJsonArray ok{QJsonObject{{"bone", "Child"}, {"center", QJsonArray{0, 0, 0}}, {"radius", 100.0}, {"strength", 1.0}}};
    EXPECT_TRUE(RigOps::paintStrokes(e, ok).ok);
}

TEST_F(RigOpsTest, NullAndSkeletonlessEntitiesAreRejected) {
    EXPECT_FALSE(RigOps::listBones(nullptr).ok);
    EXPECT_FALSE(RigOps::addBone(nullptr, "A", "", std::nullopt, false).ok);
}
