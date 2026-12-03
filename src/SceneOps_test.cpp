// SceneOps (epic #623): pure-data submesh join / split / remove rules, plus
// GL-gated scene cases for the plan adapter, the undo commands and the tree model.

#include <gtest/gtest.h>

#include <Ogre.h>
#include <OgreEntity.h>
#include <OgreSubEntity.h>
#include <OgreMeshManager.h>

#include "SceneOps.h"
#include "SceneTreeModel.h"
#include "Manager.h"
#include "UndoManager.h"
#include "CLIPipeline.h"
#include "TestHelpers.h"
#include "commands/SubMeshCommands.h"

using namespace SceneOps;

namespace {

// A single triangle at x offset `x0`.
EditableSubMesh makeTri(float x0, const std::string& mat)
{
    EditableSubMesh s;
    s.materialName = mat;
    for (int i = 0; i < 3; ++i) {
        EditableVertex v;
        v.position = Ogre::Vector3(x0 + (i == 1 ? 1.f : 0.f), i == 2 ? 1.f : 0.f, 0.f);
        v.normal = Ogre::Vector3::UNIT_Z;
        v.hasNormal = true;
        s.vertices.push_back(v);
        s.originalPositions.push_back(v.position);
    }
    EditableTriangle t; t.indices[0] = 0; t.indices[1] = 1; t.indices[2] = 2;
    s.triangles.push_back(t);
    return s;
}

// Two disjoint triangles in ONE submesh (two islands).
EditableSubMesh makeTwoIslands()
{
    EditableSubMesh a = makeTri(0.f, "matA");
    EditableSubMesh b = makeTri(10.f, "matA");
    a.vertices.insert(a.vertices.end(), b.vertices.begin(), b.vertices.end());
    a.originalPositions.insert(a.originalPositions.end(), b.originalPositions.begin(),
                               b.originalPositions.end());
    EditableTriangle t; t.indices[0] = 3; t.indices[1] = 4; t.indices[2] = 5;
    a.triangles.push_back(t);
    return a;
}

SubMeshSet setOf(std::vector<EditableSubMesh> subs)
{
    SubMeshSet s;
    s.subs = std::move(subs);
    for (size_t i = 0; i < s.subs.size(); ++i) s.names.push_back(QStringLiteral("s%1").arg(i));
    return s;
}

} // namespace

TEST(SceneOpsPure, JoinConcatenatesAndKeepsFirstMaterial)
{
    auto in = setOf({makeTri(0, "matA"), makeTri(5, "matB"), makeTri(9, "matC")});
    SetResult r = joinSubMeshes(in, {0, 2});
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    ASSERT_EQ(r.set.subs.size(), 2u);
    EXPECT_EQ(r.set.subs[0].vertices.size(), 6u);
    EXPECT_EQ(r.set.subs[0].triangles.size(), 2u);
    EXPECT_EQ(r.set.subs[0].materialName, "matA");
    EXPECT_EQ(r.set.subs[0].triangles[1].indices[0], 3u); // re-based
    EXPECT_EQ(r.set.subs[1].materialName, "matB");
    EXPECT_EQ(r.set.names[1], "s1");
}

TEST(SceneOpsPure, SeamsAndPinsSurviveJoinAndSplit)
{
    auto a = makeTri(0, "m");
    auto b = makeTri(5, "m");
    a.seamEdges.insert((uint64_t(0) << 32) | 1u);
    b.seamEdges.insert((uint64_t(1) << 32) | 2u);
    b.pinnedVertices.insert(2u);
    SetResult j = joinSubMeshes(setOf({a, b}), {0, 1});
    ASSERT_TRUE(j.ok);
    EXPECT_EQ(j.set.subs[0].seamEdges.size(), 2u);
    EXPECT_TRUE(j.set.subs[0].seamEdges.count((uint64_t(4) << 32) | 5u));
    EXPECT_TRUE(j.set.subs[0].pinnedVertices.count(5u));
    SetResult s = splitSubMeshByConnectedComponent(j.set, 0);
    ASSERT_TRUE(s.ok);
    ASSERT_EQ(s.set.subs.size(), 2u);
    EXPECT_TRUE(s.set.subs[1].seamEdges.count((uint64_t(1) << 32) | 2u));
    EXPECT_TRUE(s.set.subs[1].pinnedVertices.count(2u));
}

TEST(SceneOpsPure, JoinMaterialOverrideAndErrors)
{
    auto in = setOf({makeTri(0, "matA"), makeTri(5, "matB")});
    SetResult r = joinSubMeshes(in, {1, 0}, "winner");
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.set.subs.size(), 1u);
    EXPECT_EQ(r.set.subs[0].materialName, "winner");
    EXPECT_FALSE(joinSubMeshes(in, {0}).ok);
    EXPECT_FALSE(joinSubMeshes(in, {0, 0}).ok);
    EXPECT_FALSE(joinSubMeshes(in, {0, 7}).ok);
}

TEST(SceneOpsPure, JoinThenSplitByComponentRoundTrips)
{
    auto in = setOf({makeTri(0, "m"), makeTri(5, "m")});
    SetResult j = joinSubMeshes(in, {0, 1});
    ASSERT_TRUE(j.ok);
    SetResult s = splitSubMeshByConnectedComponent(j.set, 0);
    ASSERT_TRUE(s.ok) << s.error.toStdString();
    ASSERT_EQ(s.set.subs.size(), 2u);
    EXPECT_EQ(s.set.subs[0].triangles.size(), 1u);
    EXPECT_EQ(s.set.subs[1].triangles.size(), 1u);
    EXPECT_EQ(s.set.subs[0].vertices.size(), 3u);
}

TEST(SceneOpsPure, ComponentSplitOfSingleIslandIsRefused)
{
    auto in = setOf({makeTri(0, "m")});
    EXPECT_FALSE(splitSubMeshByConnectedComponent(in, 0).ok);
}

TEST(SceneOpsPure, ComponentSplitWeldsSeamDuplicates)
{
    // Two triangles sharing an edge by POSITION but not by index (a UV seam).
    EditableSubMesh s = makeTri(0, "m");
    EditableSubMesh t = makeTri(0, "m"); // identical positions
    s.vertices.insert(s.vertices.end(), t.vertices.begin(), t.vertices.end());
    s.originalPositions.insert(s.originalPositions.end(), t.originalPositions.begin(),
                               t.originalPositions.end());
    EditableTriangle tr; tr.indices[0] = 3; tr.indices[1] = 4; tr.indices[2] = 5;
    s.triangles.push_back(tr);
    EXPECT_FALSE(splitSubMeshByConnectedComponent(setOf({s}), 0).ok);
}

TEST(SceneOpsPure, SplitBySelectionExtractsFaces)
{
    auto in = setOf({makeTwoIslands()});
    SetResult r = splitSubMeshBySelection(in, 0, {1});
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    ASSERT_EQ(r.set.subs.size(), 2u);
    EXPECT_EQ(r.set.subs[0].triangles.size(), 1u);
    EXPECT_EQ(r.set.subs[1].triangles.size(), 1u);
    EXPECT_NEAR(r.set.subs[1].vertices[0].position.x, 10.f, 1e-5f);
    EXPECT_EQ(r.changedIndex, 1);
    EXPECT_EQ(r.set.names[1], "s0.selection");
}

TEST(SceneOpsPure, SplitBySelectionValidation)
{
    auto in = setOf({makeTwoIslands()});
    EXPECT_FALSE(splitSubMeshBySelection(in, 0, {}).ok);
    EXPECT_FALSE(splitSubMeshBySelection(in, 0, {0, 1}).ok); // would leave nothing
    EXPECT_FALSE(splitSubMeshBySelection(in, 0, {5}).ok);
    EXPECT_FALSE(splitSubMeshBySelection(in, 3, {0}).ok);
}

TEST(SceneOpsPure, SplitBySelectionKeepsNgonFaces)
{
    EditableSubMesh quad;
    quad.materialName = "m";
    for (int i = 0; i < 8; ++i) {
        EditableVertex v;
        v.position = Ogre::Vector3(static_cast<float>(i % 4), static_cast<float>(i / 4), 0);
        quad.vertices.push_back(v);
    }
    EditableFace f0; f0.indices = {0, 1, 5, 4};
    EditableFace f1; f1.indices = {1, 2, 6, 5};
    quad.faces = {f0, f1};
    triangulateFaces(quad);
    ASSERT_EQ(quad.triangles.size(), 4u);
    // Triangle 2 belongs to face 1.
    EXPECT_EQ(polygonsForTriangles(quad, {2}), (std::vector<uint32_t>{1}));
    SetResult r = splitSubMeshBySelection(setOf({quad}), 0, {1});
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.set.subs[0].faces.size(), 1u);
    EXPECT_EQ(r.set.subs[1].faces.size(), 1u);
    EXPECT_EQ(r.set.subs[1].triangles.size(), 2u);
}

TEST(SceneOpsPure, SplitByMaterialIsAlwaysRefusedWithAReason)
{
    SetResult r = splitSubMeshByMaterial(setOf({makeTri(0, "m")}), 0);
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.error.isEmpty());
}

TEST(SceneOpsPure, RemoveDropsOneAndRefusesTheLast)
{
    auto in = setOf({makeTri(0, "a"), makeTri(5, "b")});
    SetResult r = removeSubMesh(in, 0);
    ASSERT_TRUE(r.ok);
    ASSERT_EQ(r.set.subs.size(), 1u);
    EXPECT_EQ(r.set.subs[0].materialName, "b");
    EXPECT_EQ(r.set.names[0], "s1");
    EXPECT_FALSE(removeSubMesh(r.set, 0).ok);
    EXPECT_FALSE(removeSubMesh(in, 9).ok);
}

// ---------------------------------------------------------------------------
// Scene cases
// ---------------------------------------------------------------------------

namespace {
const std::string kNodeA = "sceneops_node_a";
const std::string kNodeB = "sceneops_node_b";
const std::string kMeshA = "sceneops_mesh_a";
const std::string kMeshB = "sceneops_mesh_b";
}

class SceneOpsSceneTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_TRUE(tryInitOgre()) << "Ogre init failed (Xvfb/GL required in CI)";
        createStandardOgreMaterials();
        ASSERT_TRUE(CLIPipeline::initOgreHeadless());
        mgr = Manager::getSingletonPtr();
        ASSERT_NE(mgr, nullptr);
        nodeA = mgr->addSceneNode(QString::fromStdString(kNodeA));
        nodeB = mgr->addSceneNode(QString::fromStdString(kNodeB));
        entA = mgr->createEntity(nodeA, createInMemoryMeshSharedVertsPlusLocalSubmesh(kMeshA));
        entB = mgr->createEntity(nodeB, createInMemoryMeshSharedVertsPlusLocalSubmesh(kMeshB));
        ASSERT_NE(entA, nullptr);
        ASSERT_NE(entB, nullptr);
        UndoManager::getSingleton()->stack()->clear();
    }
    void TearDown() override
    {
        if (!mgr) return; // SetUp failed before the scene existed (no GL).
        UndoManager::getSingleton()->stack()->clear();
        for (const auto& n : {kNodeA, kNodeB}) {
            if (mgr && mgr->hasSceneNode(QString::fromStdString(n)))
                if (auto* node = mgr->getSceneNode(QString::fromStdString(n))) {
                    mgr->destroyAllAttachedMovableObjects(node);
                    mgr->destroySceneNode(node);
                }
        }
        for (const auto& m : {kMeshA, kMeshB})
            if (auto p = Ogre::MeshManager::getSingleton().getByName(m))
                Ogre::MeshManager::getSingleton().remove(p);
    }
    Ogre::Entity* now(const std::string& name) { return findEntity(name); }

    Manager* mgr = nullptr;
    Ogre::SceneNode *nodeA = nullptr, *nodeB = nullptr;
    Ogre::Entity *entA = nullptr, *entB = nullptr;
};

TEST_F(SceneOpsSceneTest, VisibilityToggleIsUndoable)
{
    auto* undo = UndoManager::getSingleton();
    undo->push(new SetSubMeshVisibleCommand(kNodeA, 1, false));
    EXPECT_FALSE(isSubEntityVisible(kNodeA, 1));
    EXPECT_TRUE(isSubEntityVisible(kNodeA, 0));
    undo->undo();
    EXPECT_TRUE(isSubEntityVisible(kNodeA, 1));
    undo->redo();
    EXPECT_FALSE(isSubEntityVisible(kNodeA, 1));
    EXPECT_FALSE(setSubEntityVisible(kNodeA, 9, true));
}

TEST_F(SceneOpsSceneTest, JoinThenUndo)
{
    Plan p = planJoin(entA, {0, 1});
    ASSERT_TRUE(p.ok) << p.error.toStdString();
    UndoManager::getSingleton()->push(new JoinSubMeshesCommand(std::move(p)));
    ASSERT_NE(now(kNodeA), nullptr);
    EXPECT_EQ(now(kNodeA)->getNumSubEntities(), 1u);
    EXPECT_EQ(now(kNodeA)->getMesh()->getSubMesh(0)->indexData->indexCount, 6u);
    UndoManager::getSingleton()->undo();
    EXPECT_EQ(now(kNodeA)->getNumSubEntities(), 2u);
    UndoManager::getSingleton()->redo();
    EXPECT_EQ(now(kNodeA)->getNumSubEntities(), 1u);
}

TEST_F(SceneOpsSceneTest, RemoveRefusesLastSubmeshAndUndoRestores)
{
    Plan p = planRemove(entA, 0);
    ASSERT_TRUE(p.ok) << p.error.toStdString();
    UndoManager::getSingleton()->push(new RemoveSubMeshCommand(std::move(p)));
    EXPECT_EQ(now(kNodeA)->getNumSubEntities(), 1u);
    EXPECT_FALSE(planRemove(now(kNodeA), 0).ok);
    UndoManager::getSingleton()->undo();
    EXPECT_EQ(now(kNodeA)->getNumSubEntities(), 2u);
}

TEST_F(SceneOpsSceneTest, MoveSubMeshBetweenMeshes)
{
    Plan p = planMove(entA, 1, entB);
    ASSERT_TRUE(p.ok) << p.error.toStdString();
    EXPECT_EQ(p.swaps.size(), 2u);
    UndoManager::getSingleton()->push(new MoveSubMeshCommand(std::move(p)));
    EXPECT_EQ(now(kNodeA)->getNumSubEntities(), 1u);
    EXPECT_EQ(now(kNodeB)->getNumSubEntities(), 3u);
    UndoManager::getSingleton()->undo();
    EXPECT_EQ(now(kNodeA)->getNumSubEntities(), 2u);
    EXPECT_EQ(now(kNodeB)->getNumSubEntities(), 2u);
}

TEST_F(SceneOpsSceneTest, MoveRejectsSameMeshAndOnlySubmesh)
{
    EXPECT_FALSE(planMove(entA, 0, entA).ok);
    Plan p = planRemove(entA, 0);
    ASSERT_TRUE(p.ok);
    ASSERT_TRUE(applyPlan(p));
    EXPECT_FALSE(planMove(now(kNodeA), 0, now(kNodeB)).ok); // would empty the source
}

TEST_F(SceneOpsSceneTest, SplitByGlobalTrianglesAcrossSubmeshesIsRefused)
{
    EXPECT_FALSE(planSplitByGlobalTriangles(entA, {0, 1}).ok);
    EXPECT_FALSE(planSplitByGlobalTriangles(entA, {}).ok);
    EXPECT_FALSE(planSplitByGlobalTriangles(entA, {99}).ok);
}

TEST_F(SceneOpsSceneTest, MoveEntityKeepLocalAndKeepWorld)
{
    nodeB->setPosition(100, 0, 0);
    Ogre::SceneNode* target = nodeB;
    Plan keepLocal = planMoveEntity(entA, target, false);
    ASSERT_TRUE(keepLocal.ok);
    EXPECT_TRUE(keepLocal.swaps.empty());

    Plan keepWorld = planMoveEntity(entA, target, true);
    ASSERT_TRUE(keepWorld.ok) << keepWorld.error.toStdString();
    EXPECT_EQ(keepWorld.swaps.size(), 1u); // relative transform baked into the mesh
    UndoManager::getSingleton()->push(
        new MoveEntityCommand(kNodeA, kNodeA, kNodeB, std::move(keepWorld)));
    EXPECT_EQ(now(kNodeA)->getParentSceneNode(), nodeB);
    // The baked mesh moved by -100 on x so the world position is unchanged.
    EXPECT_NEAR(now(kNodeA)->getMesh()->getBounds().getMinimum().x, -100.f, 2.f);
    UndoManager::getSingleton()->undo();
    EXPECT_EQ(now(kNodeA)->getParentSceneNode(), nodeA);
    EXPECT_FALSE(planMoveEntity(now(kNodeA), nodeA, true).ok); // already there
}

TEST_F(SceneOpsSceneTest, TreeModelWrappersReportErrors)
{
    SceneTreeModel model;
    QString failure;
    QObject::connect(&model, &SceneTreeModel::operationFailed,
                     [&](const QString& m) { failure = m; });
    EXPECT_FALSE(model.moveEntity(QStringLiteral("nope"), QStringLiteral("nope"), true));
    EXPECT_FALSE(failure.isEmpty());
    EXPECT_EQ(model.joinableSelectedSubMeshCount(), 0);
    EXPECT_FALSE(model.joinSelectedSubMeshes());
    EXPECT_TRUE(model.moveSubMeshByEntity(QString::fromStdString(kNodeA), 1,
                                          QString::fromStdString(kNodeB)));
    EXPECT_EQ(now(kNodeB)->getNumSubEntities(), 3u);
    EXPECT_TRUE(model.moveEntity(QString::fromStdString(kNodeA), QString::fromStdString(kNodeB), false));
    EXPECT_EQ(now(kNodeA)->getParentSceneNode(), nodeB);
}

// Review follow-ups: visibility must survive structural edits and undo, and an
// idempotent visibility request must not flip anything on undo.
TEST_F(SceneOpsSceneTest, HiddenSubmeshStaysHiddenAcrossRemoveAndUndo)
{
    ASSERT_TRUE(setSubEntityVisible(kNodeA, 1, false));
    Plan p = planRemove(now(kNodeA), 0);
    ASSERT_TRUE(p.ok) << p.error.toStdString();
    UndoManager::getSingleton()->push(new RemoveSubMeshCommand(std::move(p)));
    ASSERT_EQ(now(kNodeA)->getNumSubEntities(), 1u);
    EXPECT_FALSE(isSubEntityVisible(kNodeA, 0)); // old submesh 1 is still hidden
    UndoManager::getSingleton()->undo();
    ASSERT_EQ(now(kNodeA)->getNumSubEntities(), 2u);
    EXPECT_TRUE(isSubEntityVisible(kNodeA, 0));
    EXPECT_FALSE(isSubEntityVisible(kNodeA, 1));
}

TEST_F(SceneOpsSceneTest, MovedSubmeshKeepsItsVisibility)
{
    ASSERT_TRUE(setSubEntityVisible(kNodeA, 1, false));
    Plan p = planMove(now(kNodeA), 1, now(kNodeB));
    ASSERT_TRUE(p.ok) << p.error.toStdString();
    UndoManager::getSingleton()->push(new MoveSubMeshCommand(std::move(p)));
    ASSERT_EQ(now(kNodeB)->getNumSubEntities(), 3u);
    EXPECT_FALSE(isSubEntityVisible(kNodeB, 2)); // appended, still hidden
    EXPECT_TRUE(isSubEntityVisible(kNodeB, 0));
    UndoManager::getSingleton()->undo();
    EXPECT_FALSE(isSubEntityVisible(kNodeA, 1));
}

TEST_F(SceneOpsSceneTest, IdempotentVisibilityUndoRestoresPreviousState)
{
    auto* undo = UndoManager::getSingleton();
    undo->push(new SetSubMeshVisibleCommand(kNodeA, 0, true)); // already visible
    undo->undo();
    EXPECT_TRUE(isSubEntityVisible(kNodeA, 0));
}
