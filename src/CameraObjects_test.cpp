/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "CameraObjects.h"
#include "SequenceCLI.h"

#include <Ogre.h>
#include <OgreEntity.h>
#include <OgreMeshManager.h>
#include "CLIPipeline.h"
#include "Manager.h"
#include "NodeAnimationManager.h"
#include "TestHelpers.h"
#include <cmath>

using namespace CameraObjects;
using Ogre::Vector3;

TEST(CameraObjects, LensValidation)
{
    QString e;
    EXPECT_TRUE(validateLens(Lens{}, &e));
    EXPECT_FALSE(validateLens(Lens{0.5f, 0.05f, 100.f}, &e));
    EXPECT_FALSE(validateLens(Lens{45.f, 0.0f, 100.f}, &e));
    EXPECT_FALSE(validateLens(Lens{45.f, 1.0f, 0.5f}, &e));
    EXPECT_FALSE(validateLens(Lens{NAN, 1.0f, 5.f}, &e));
}

TEST(CameraObjects, LookAtPointsTheCameraDownItsMinusZAtTheTarget)
{
    const Vector3 pos(3, 2, -5), target(0, 1, 1);
    const Ogre::Quaternion q = lookAt(pos, target);
    const Vector3 forward = q * Vector3::NEGATIVE_UNIT_Z;
    const Vector3 want = (target - pos).normalisedCopy();
    EXPECT_NEAR(forward.dotProduct(want), 1.0f, 1e-5f);
    // no roll: the camera's right axis stays horizontal
    EXPECT_NEAR((q * Vector3::UNIT_X).y, 0.0f, 1e-5f);
}

TEST(CameraObjects, LookAtStraightDownDoesNotProduceNaNs)
{
    const Ogre::Quaternion q = lookAt(Vector3(0, 5, 0), Vector3(0, 0, 0));
    const Vector3 f = q * Vector3::NEGATIVE_UNIT_Z;
    EXPECT_NEAR(f.y, -1.0f, 1e-5f);
    EXPECT_FALSE(std::isnan(q.w));
    EXPECT_EQ(lookAt(Vector3(1, 1, 1), Vector3(1, 1, 1)), Ogre::Quaternion::IDENTITY); // degenerate: keep orientation
}

TEST(CameraObjects, ParsePathAndEvaluate)
{
    Path p;
    QString e;
    ASSERT_TRUE(parsePath("0:0,2,6>0,1,0; 2:6,2,0>0,1,0", &p, &e)) << e.toStdString();
    ASSERT_EQ(p.keys.size(), 2u);
    Vector3 pos, tg;
    p.interp = Interp::Linear;
    evaluate(p, 1.0f, &pos, &tg);
    EXPECT_NEAR(pos.x, 3.0f, 1e-5f);
    EXPECT_NEAR(pos.z, 3.0f, 1e-5f);
    evaluate(p, -5.0f, &pos, &tg); // clamps before the first key
    EXPECT_NEAR(pos.z, 6.0f, 1e-5f);
    evaluate(p, 99.0f, &pos, &tg); // and after the last
    EXPECT_NEAR(pos.x, 6.0f, 1e-5f);
    p.interp = Interp::Smooth;
    evaluate(p, 0.5f, &pos, &tg); // ease in: a quarter of the way in time is < a quarter of the way in space
    EXPECT_LT(pos.x, 1.5f);
    evaluate(p, 1.0f, &pos, &tg);
    EXPECT_NEAR(pos.x, 3.0f, 1e-5f); // symmetric midpoint
}

TEST(CameraObjects, ParsePathRejectsBadInput)
{
    Path p;
    QString e;
    EXPECT_FALSE(parsePath("", &p, &e));
    EXPECT_FALSE(parsePath("0:1,2>0,0,0", &p, &e));          // 2 components
    EXPECT_FALSE(parsePath("x:1,2,3>0,0,0", &p, &e));        // bad time
    EXPECT_FALSE(parsePath("0:1,2,3", &p, &e));              // no target
    EXPECT_FALSE(parsePath("1:0,0,1>0,0,0;1:0,0,2>0,0,0", &p, &e)); // equal times
    EXPECT_FALSE(parsePath("-1:0,0,1>0,0,0", &p, &e));       // negative time
    EXPECT_TRUE(parsePath("0:0,0,1>0,0,0", &p, &e));         // a single key is a still camera
    Vector3 pos, tg;
    evaluate(p, 3.0f, &pos, &tg);
    EXPECT_NEAR(pos.z, 1.0f, 1e-6f);
}

TEST(CameraObjects, FrameTimes)
{
    auto t = frameTimes(0.0f, 1.0f, 24.0f);
    ASSERT_EQ(t.size(), 25u); // both ends included
    EXPECT_NEAR(t.back(), 1.0f, 1e-5f);
    EXPECT_EQ(frameTimes(2.0f, 2.0f, 24.0f).size(), 1u);   // a still
    EXPECT_EQ(frameTimes(3.0f, 1.0f, 24.0f).size(), 1u);   // reversed range does not go negative
    EXPECT_EQ(frameTimes(0.0f, 1000.0f, 24.0f, 50).size(), 50u); // capped
    { auto t2 = frameTimes(0.0f, 1.1f, 24.0f); EXPECT_NEAR(t2.back(), 1.1f, 1e-5f); }   // the requested end is sampled
    EXPECT_EQ(frameTimes(0.0f, 1.0e9f, 24.0f, 5).size(), 5u);                          // no int overflow on huge spans
    EXPECT_EQ(frameTimes(0.0f, 1.0f, 0.0f).size(), 25u);   // bad fps falls back to 24
}

TEST(SequenceCLI, ArgumentGates)
{
    auto run = [](std::vector<const char*> a) { return SequenceCLI::run(int(a.size()), const_cast<char**>(a.data())); };
    EXPECT_EQ(run({"qtmesh", "sequence"}), 2);
    EXPECT_EQ(run({"qtmesh", "sequence", "m.glb", "-o", "/tmp/x"}), 2);                              // no camera
    EXPECT_EQ(run({"qtmesh", "sequence", "m.glb", "--camera", "bogus", "-o", "/tmp/x"}), 2);          // bad spec
    EXPECT_EQ(run({"qtmesh", "sequence", "m.glb", "--camera", "0:0,0,5>0,0,0", "--fov", "0", "-o", "/tmp/x"}), 2);
    EXPECT_EQ(run({"qtmesh", "sequence", "m.glb", "--camera", "0:0,0,5>0,0,0", "--width", "4", "-o", "/tmp/x"}), 2);
}

// ---------------------------------------------------------------------------
// Scene cases (need a GL context; CI runs them under Xvfb)
// ---------------------------------------------------------------------------

class CameraObjectsSceneTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_TRUE(tryInitOgre()) << "Ogre init failed (Xvfb/GL required in CI)";
        createStandardOgreMaterials();
        ASSERT_TRUE(CLIPipeline::initOgreHeadless());
        mgr = Manager::getSingletonPtr();
        ASSERT_NE(mgr, nullptr);
        prop = mgr->addSceneNode(QStringLiteral("camtest_prop"));
        entity = mgr->createEntity(prop, createInMemoryMeshSharedVertsPlusLocalSubmesh("camtest_mesh"));
        ASSERT_NE(entity, nullptr);
    }
    void TearDown() override
    {
        if (!mgr) return;
        for (const QString& n : {QStringLiteral("camtest_prop"), QStringLiteral("camtest_cam"), QStringLiteral("camtest_cam2")})
            if (mgr->hasSceneNode(n))
                if (auto* node = mgr->getSceneNode(n)) {
                    mgr->destroyAllAttachedMovableObjects(node);
                    mgr->destroySceneNode(node);
                }
        if (auto p = Ogre::MeshManager::getSingleton().getByName("camtest_mesh")) Ogre::MeshManager::getSingleton().remove(p);
    }
    Manager* mgr = nullptr;
    Ogre::SceneNode* prop = nullptr;
    Ogre::Entity* entity = nullptr;
};

TEST_F(CameraObjectsSceneTest, CreateTagsTheNodeAndStoresTheLens)
{
    QString err;
    Lens lens;
    lens.fovYDeg = 30.0f;
    Ogre::SceneNode* cam = createCamera("camtest_cam", Vector3(0, 1, 8), Vector3(0, 1, 0), lens, &err);
    ASSERT_NE(cam, nullptr) << err.toStdString();
    EXPECT_TRUE(isCamera(cam));
    EXPECT_FALSE(isCamera(prop));
    Lens back;
    ASSERT_TRUE(lensOf(cam, &back));
    EXPECT_FLOAT_EQ(back.fovYDeg, 30.0f);
    EXPECT_TRUE(cameraNames().contains("camtest_cam"));
    // forward axis points at the target
    const Shot shot = shotOf(cam);
    EXPECT_NEAR((shot.orientation * Vector3::NEGATIVE_UNIT_Z).z, -1.0f, 1e-4f);
    // a duplicate name and a bad lens are refused
    EXPECT_EQ(createCamera("camtest_cam", Vector3(1, 1, 1), Vector3::ZERO, Lens{}, &err), nullptr);
    EXPECT_EQ(createCamera("camtest_cam2", Vector3(1, 1, 1), Vector3::ZERO, Lens{500.f, 0.1f, 10.f}, &err), nullptr);
    EXPECT_TRUE(setLens(cam, Lens{60.f, 0.1f, 50.f}, &err));
    EXPECT_FALSE(setLens(cam, Lens{60.f, 0.1f, 0.01f}, &err));
}

TEST_F(CameraObjectsSceneTest, RenderSequenceReturnsOneImagePerFrameAndRestoresClipState)
{
    auto* nam = NodeAnimationManager::instance();
    ASSERT_TRUE(nam->createClip("camtest_clip", 1.0));
    SequenceOptions so;
    so.width = 64;
    so.height = 48;
    so.fps = 4.0f;
    so.end = 1.0f;
    QList<QImage> frames;
    QString err;
    std::vector<float> seen;
    const bool ok = renderSequence({entity}, [&](float t, Shot* s) {
        seen.push_back(t);
        s->position = Vector3(0, 0, 10);
        s->orientation = lookAt(s->position, Vector3::ZERO);
        return true;
    }, so, &frames, &err);
    ASSERT_TRUE(ok) << err.toStdString();
    ASSERT_EQ(frames.size(), 5);
    EXPECT_EQ(frames[0].width(), 64);
    EXPECT_EQ(frames[0].height(), 48);
    ASSERT_EQ(seen.size(), 5u);
    EXPECT_NEAR(seen.back(), 1.0f, 1e-5f);
    // the clip the sequence drove is back to how it was
    EXPECT_FALSE(nam->isClipEnabled("camtest_clip"));
    nam->deleteClip("camtest_clip");
}

TEST_F(CameraObjectsSceneTest, AnimatedCameraMovesDuringTheSequenceAndIsPutBackAfterwards)
{
    QString err;
    Ogre::SceneNode* cam = createCamera("camtest_cam", Vector3(0, 1, 9), Vector3::ZERO, Lens{}, &err);
    ASSERT_NE(cam, nullptr) << err.toStdString();
    auto* nam = NodeAnimationManager::instance();
    ASSERT_TRUE(nam->createClip("camtest_move", 1.0));
    ASSERT_TRUE(nam->addKeyframe("camtest_move", "camtest_cam", 0.0, Vector3(0, 1, 9), Ogre::Quaternion::IDENTITY, Vector3::UNIT_SCALE));
    ASSERT_TRUE(nam->addKeyframe("camtest_move", "camtest_cam", 1.0, Vector3(6, 1, 9), Ogre::Quaternion::IDENTITY, Vector3::UNIT_SCALE));
    SequenceOptions so;
    so.width = 32; so.height = 32; so.fps = 2.0f;
    QList<QImage> frames;
    std::vector<float> xs;
    ASSERT_TRUE(renderSequence({entity}, [&](float, Shot* s) { *s = shotOf(cam); xs.push_back(s->position.x); return true; }, so, &frames, &err))
        << err.toStdString();
    ASSERT_EQ(xs.size(), 3u);
    EXPECT_NEAR(xs[0], 0.0f, 1e-4f);
    EXPECT_NEAR(xs[1], 3.0f, 1e-3f); // halfway through the clip
    EXPECT_NEAR(xs[2], 6.0f, 1e-4f);
    EXPECT_NEAR(cam->getPosition().x, 0.0f, 1e-4f); // restored: the node is where it was before the render
    EXPECT_NEAR(cam->getPosition().z, 9.0f, 1e-4f);
    nam->deleteClip("camtest_move");
}

TEST_F(CameraObjectsSceneTest, RenderSequenceRefusesBadRequests)
{
    QList<QImage> frames;
    QString err;
    auto still = [](float, Shot* s) { s->position = Vector3(0, 0, 5); return true; };
    SequenceOptions so;
    so.nodeClip = "no_such_clip";
    EXPECT_FALSE(renderSequence({entity}, still, so, &frames, &err));
    EXPECT_TRUE(err.contains("no_such_clip"));
    so = SequenceOptions{};
    so.animation = "no_such_anim";
    EXPECT_FALSE(renderSequence({entity}, still, so, &frames, &err));
    so = SequenceOptions{};
    so.fps = 0.0f;
    EXPECT_FALSE(renderSequence({entity}, still, so, &frames, &err));
    EXPECT_FALSE(renderSequence({}, still, SequenceOptions{}, &frames, &err));
    so = SequenceOptions{};
    so.width = 64; so.height = 48;
    EXPECT_FALSE(renderSequence({entity}, [](float, Shot*) { return false; }, so, &frames, &err)); // the camera callback can abort
}
