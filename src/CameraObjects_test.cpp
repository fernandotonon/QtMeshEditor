/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <QSet>
#include <gtest/gtest.h>
#include "RenderCore/TraceBackend.h"
#include "RenderCore/DepthCapture.h"
#include "CameraObjects.h"
#include "Cinematic.h"
#include "CinematicLattice.h"
#include "CinematicLook.h"
#include "BannerWind.h"
#include "Core/SceneEvents.h"
#include <QTemporaryDir>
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


TEST(CinematicScene, RoundTripAndRelinkWithoutOverwritingOnFailure)
{
    QTemporaryDir tmp;
    const auto path = tmp.filePath("shot.qmscene");
    QFile asset(tmp.filePath("stage.obj"));
    ASSERT_TRUE(asset.open(QIODevice::WriteOnly));
    asset.close();
    QJsonObject scene{{"version",1}, {"camera","Wide"},
        {"cameras", QJsonArray{QJsonObject{{"id","Wide"},{"path","0:0,2,4>0,0,0"}}}},
        {"objects",QJsonArray{QJsonObject{{"id","hero"},{"asset","stage.obj"}},
                             QJsonObject{{"id","prop"},{"asset","stage.obj"},{"parent","hero"},{"bone","Hand"}}}}};
    scene["look"] = QJsonObject{{"curve","ACES"},{"environment","sunset_outdoor.hdr"},
                                {"shadows",0.45},{"shutter",0.5},{"fog",0.015}};
    ASSERT_TRUE(Cinematic::save(path,scene).isEmpty());
    auto invalid = scene;
    invalid["version"] = 2;
    EXPECT_FALSE(Cinematic::save(path,invalid).isEmpty());
    QJsonObject loaded;
    EXPECT_TRUE(Cinematic::read(path,loaded).isEmpty());
    EXPECT_EQ(scene,loaded);
    ASSERT_TRUE(asset.remove());
    EXPECT_TRUE(Cinematic::read(path,loaded).contains("stage.obj"));
    EXPECT_EQ(scene,loaded);
}

TEST(CinematicScene, ClockAndImpactOrder)
{
    EXPECT_DOUBLE_EQ(Cinematic::clipTime(3,.5,2,true),1.5);
    EXPECT_DOUBLE_EQ(Cinematic::clipTime(3,.5,2,false),2);
    EXPECT_DOUBLE_EQ(Cinematic::clipTime(.25,-1,2,true),0);
    QJsonObject scene{{"fps",24},{"events",QJsonArray{
        QJsonObject{{"frame",96},{"type","impact"}},QJsonObject{{"frame",72},{"type","impact"}}}}};
    EXPECT_EQ(QtMesh::orderedEvents(scene).first().toObject()["frame"].toInt(),72);
    EXPECT_EQ(QtMesh::eventFrame(72,24,30),90);
    auto audio = QtMesh::impactAudio(scene,0,120,24);
    EXPECT_EQ(audio.size(),480000);
    EXPECT_EQ(audio.left(288000),QByteArray(288000,0));
    EXPECT_NE(qFromLittleEndian<qint16>(audio.constData()+288000),0);
    EXPECT_EQ(QtMesh::impactAudio(scene,72,24,24),audio.mid(288000,96000));
}

TEST(CinematicScene, ImpactMaterialsSoundDifferentAndCutCleanly)
{
    auto hit = [](const QString &material) {
        QJsonObject e{{"frame",24},{"type","impact"}};
        if (!material.isEmpty()) e["material"] = material;
        return QJsonObject{{"fps",24},{"events",QJsonArray{e}}};
    };
    const auto metal = QtMesh::impactAudio(hit(""),0,72,24);
    EXPECT_EQ(QtMesh::impactAudio(hit("metal"),0,72,24), metal);
    QSet<QByteArray> seen{metal};
    for (const auto &m : {"flesh","wood","stone","earth"}) {
        const auto audio = QtMesh::impactAudio(hit(m),0,72,24);
        ASSERT_EQ(audio.size(), metal.size()) << m;
        EXPECT_EQ(audio.left(96000), QByteArray(96000,0)) << m;   // silent before the hit
        EXPECT_FALSE(seen.contains(audio)) << m;
        seen.insert(audio);
        // A range that starts inside the tail gets the same noise as the full hit.
        EXPECT_EQ(QtMesh::impactAudio(hit(m),30,24,24), audio.mid(30*4000,96000)) << m;
        int peak = 0;
        for (int i = 0; i < audio.size(); i += 2)
            peak = std::max(peak, std::abs(int(qFromLittleEndian<qint16>(audio.constData()+i))));
        EXPECT_GT(peak, 3000) << m;
        EXPECT_LT(peak, 32767) << m;                                // no clipping on a single hit
    }
    auto quiet = hit("wood");
    auto events = quiet["events"].toArray();
    auto e = events[0].toObject(); e["volume"] = 0.0; events[0] = e; quiet["events"] = events;
    EXPECT_EQ(QtMesh::impactAudio(quiet,0,72,24), QByteArray(72*4000,0));
}

TEST(CinematicScene, ImpactMaterialIsValidated)
{
    auto scene = [](const QJsonObject &extra) {
        QJsonObject e{{"frame",1},{"type","impact"},{"position",QJsonArray{0,0,0}}};
        for (auto it = extra.begin(); it != extra.end(); ++it) e[it.key()] = it.value();
        return QJsonObject{{"version",1},{"events",QJsonArray{e}}};
    };
    // The minimal scene still fails a later check (no objects); events are checked first.
    const auto ok = Cinematic::validate(scene({{"material","wood"},{"volume",0.5}}),{},false);
    EXPECT_FALSE(ok.contains("material") || ok.contains("volume") || ok.contains("effect")) << ok.toStdString();
    EXPECT_TRUE(Cinematic::validate(scene({{"material","glass"}}),{},false).contains("material"));
    EXPECT_TRUE(Cinematic::validate(scene({{"volume",3.0}}),{},false).contains("volume"));
    QJsonObject fire{{"frame",1},{"type","fire"},{"position",QJsonArray{0,0,0}},{"material","wood"}};
    EXPECT_TRUE(Cinematic::validate({{"version",1},{"events",QJsonArray{fire}}},{},false).contains("material"));
}

TEST(CinematicScene, CameraSplineHitsKeysWithContinuousVelocity)
{
    CameraObjects::Path path;
    QString error;
    ASSERT_TRUE(CameraObjects::parsePath("0:0,0,3>0,0,0;1:1,2,3>1,0,0;3:3,0,3>3,0,0", &path, &error));
    path.interp = CameraObjects::Interp::Spline;
    Ogre::Vector3 a,b,c,target;
    CameraObjects::evaluate(path, .999f, &a, &target);
    CameraObjects::evaluate(path, 1.f, &b, &target);
    EXPECT_NEAR(b.y,2,.00001);
    EXPECT_NEAR(target.x,1,.00001);
    CameraObjects::evaluate(path, 1.001f, &c, &target);
    EXPECT_LT(((c-b)-(b-a)).length(),.00002f);
}

TEST(CinematicScene, DepthAdapters)
{
    using RenderCore::captureDepth;
    EXPECT_TRUE(captureDepth(nullptr,2,1,1,1,4).empty());
    auto depth=captureDepth([](int w,int h,float *p){
        p[0]=0; p[2]=.5f; p[4]=1;
        return w==6 && h==2;
    },3,1,2,1,4);
    ASSERT_EQ(depth.size(),3u);
    EXPECT_FLOAT_EQ(depth[0],1);
    EXPECT_FLOAT_EQ(depth[1],1.6f);
    EXPECT_FLOAT_EQ(depth[2],4);
}

TEST(CinematicScene, TraceBackendSelection)
{
    std::string reason;
    EXPECT_FALSE(RenderCore::openBackend("invalid",reason));
    EXPECT_FALSE(reason.empty());
    EXPECT_FALSE(RenderCore::openBackend("cpu",reason));
    EXPECT_TRUE(reason.empty());
#ifndef QTMESH_METAL_TRACE
    EXPECT_FALSE(RenderCore::openBackend("metal",reason));
    EXPECT_FALSE(reason.empty());
#endif
#ifndef QTMESH_VULKAN_TRACE
    EXPECT_FALSE(RenderCore::openBackend("vulkan",reason));
    EXPECT_FALSE(reason.empty());
#endif
}

TEST(CinematicScene, LookRejectsUnsupportedOrUnboundedControls)
{
    for (const auto &bad : {QJsonObject{{"curve","unknown"}}, QJsonObject{{"traceBackend","invalid"}}, QJsonObject{{"traceDenoise","svgf"}}, QJsonObject{{"fog",-1}},
                            QJsonObject{{"contrast",1.51}}, QJsonObject{{"bounce",3.1}}, QJsonObject{{"reflections",-1}},
                            QJsonObject{{"shutter",1.01}}, QJsonObject{{"environment","not-local.hdr"}},
                            QJsonObject{{"keyDirection",QJsonArray{0,0,0}}}}) {
        const auto error = Cinematic::validate({{"version",1},{"look",bad}}, {}, false);
        EXPECT_TRUE(error.contains("Invalid") || error.contains("Unknown")) << error.toStdString();
    }
}

TEST(CinematicScene, NeutralLookIsExactAndFogRespectsEyeDistance)
{
    QImage frame(32,16,QImage::Format_RGBA8888);
    frame.fill(QColor(12,12,12));
    auto original=frame;
    std::vector<float> depth(32*16, .2f);
    depth.back()=32;
    Cinematic::Look(QJsonObject{}).apply(frame,depth,1);
    EXPECT_TRUE(frame==original);
    Cinematic::Look(QJsonObject{{"fog",.1}}).apply(frame,depth,1);
    EXPECT_GT(frame.pixelColor(31,15).blue(),frame.pixelColor(0,0).blue()+100);
    auto untouched=original;
    Cinematic::Look(QJsonObject{{"fog",.1}}).apply(untouched,{},1);
    EXPECT_TRUE(untouched==original);
}

TEST(CinematicScene, BloomSpreadsHighlightsAndPreservesAlpha)
{
    QImage image(96,96,QImage::Format_RGBA8888);
    image.fill(Qt::black);
    for (int y=40;y<56;++y)
        for (int x=40;x<56;++x) image.setPixelColor(x,y,Qt::white);
    Cinematic::Look(QJsonObject{{"bloom",1.0}}).apply(image,{},1);
    EXPECT_GT(image.pixelColor(56,48).red(),0);
    EXPECT_EQ(image.pixelColor(0,0).red(),0);
    EXPECT_EQ(image.pixelColor(56,48).alpha(),255);
}

TEST(CinematicScene, SpriteLayerSurvivesAPathTracedFrame)
{
    // Ogre frames with and without an additive spark and an alpha smoke puff.
    QImage without(8,4,QImage::Format_RGBA32FPx4);
    without.fill(QColor::fromRgbF(.2f,.2f,.2f,1));
    QImage with=without;
    with.setPixelColor(1,1,QColor::fromRgbF(.9f,.5f,.2f,1));
    with.setPixelColor(5,2,QColor::fromRgbF(.15f,.15f,.15f,1));
    const auto layer=Cinematic::Look::spriteLayer(with,without);
    ASSERT_FALSE(layer.isNull());
    // The tracer replaced every pixel with its own shading.
    QImage traced(8,4,QImage::Format_RGBA32FPx4);
    traced.fill(QColor::fromRgbF(.05f,.1f,.3f,1));
    Cinematic::Look::addSprites(traced,layer);
    const auto spark=traced.pixelColor(1,1), smoke=traced.pixelColor(5,2), plain=traced.pixelColor(3,3);
    EXPECT_NEAR(spark.redF(),.75f,1e-3);
    EXPECT_NEAR(spark.greenF(),.4f,1e-3);
    EXPECT_NEAR(smoke.blueF(),.25f,1e-3);
    EXPECT_NEAR(plain.blueF(),.3f,1e-4);
    EXPECT_FLOAT_EQ(plain.alphaF(),1.f);
    // Darkening never goes below zero.
    QImage black(8,4,QImage::Format_RGBA32FPx4);
    black.fill(Qt::black);
    Cinematic::Look::addSprites(black,layer);
    EXPECT_FLOAT_EQ(black.pixelColor(5,2).redF(),0.f);
    // Mismatched frames give no layer and change nothing.
    EXPECT_TRUE(Cinematic::Look::spriteLayer(with,without.copy(0,0,4,4)).isNull());
    EXPECT_TRUE(Cinematic::Look::spriteLayer(with.convertToFormat(QImage::Format_RGBA8888),without).isNull());
}

TEST(CinematicScene, FloatingPointHighlightsSurviveNegativeExposure)
{
    QImage hdr(2,1,QImage::Format_RGBA32FPx4);
    auto *pixels=reinterpret_cast<float *>(hdr.bits());
    std::fill_n(pixels,4,1.f);
    std::fill_n(pixels+4,4,1.6f);
    const auto mapped=Cinematic::Look(QJsonObject{{"curve","Reinhard"},{"exposure",-2}}).resolve(hdr);
    EXPECT_GT(mapped.pixelColor(1,0).red(),mapped.pixelColor(0,0).red()+30);
    EXPECT_LT(mapped.pixelColor(1,0).red(),255);
}

TEST(CinematicScene, FocusBlurRejectsDistantPixels)
{
    QImage frame(96,192,QImage::Format_RGBA8888);
    frame.fill(Qt::red);
    std::vector<float> depth(96*192,1);
    for (int y=0;y<192;++y)
        for (int x=48;x<96;++x) {
            frame.setPixelColor(x,y,Qt::blue);
            depth[y*96+x]=30;
        }
    Cinematic::Look(QJsonObject{{"aperture",3}}).apply(frame,depth,5);
    EXPECT_EQ(frame.pixelColor(47,50),QColor(Qt::red));
    EXPECT_EQ(frame.pixelColor(48,50),QColor(Qt::blue));
}

TEST(CinematicScene, RejectsUnorderedOrInvalidLightingKeys)
{
    auto key=QJsonObject{{"frame",2},{"direction",QJsonArray{1,1,0}},{"color",QJsonArray{2,1,.5}}};
    auto check=[](const QJsonArray &keys) {
        return Cinematic::validate({{"version",1},{"lightTracks",QJsonArray{QJsonObject{{"keys",keys}}}}},{},false);
    };
    EXPECT_TRUE(check({key,key}).contains("ordered"));
    key["direction"]=QJsonArray{0,0,0};
    EXPECT_TRUE(check({key}).contains("above"));
}


TEST(CinematicScene, BannerPinsAndRepeatableSeek)
{
    using Cinematic::bannerOffset;
    EXPECT_EQ(bannerOffset(0,.5f,1,1),0);
    EXPECT_EQ(bannerOffset(.2f,.95f,1,1),0);
    EXPECT_EQ(bannerOffset(.23f,.78f,1,1),0);
    EXPECT_EQ(bannerOffset(.2f,.5f,1,0),0);
    const float start=bannerOffset(.2f,.5f,0,1);
    EXPECT_NE(start,bannerOffset(.2f,.5f,.3f,1));
    EXPECT_EQ(start,bannerOffset(.2f,.5f,0,1));
}

TEST(CinematicScene, LinearBloomBeforeToneMapping)
{
    Cinematic::Look look(QJsonObject{{"curve","Reinhard"},{"bloom",1.0}});
    auto sample=[&](float peak) {
        QImage image(96,96,QImage::Format_RGBA32FPx4);
        image.fill(Qt::black);
        for (int y=36;y<60;++y)
            for (int x=36;x<60;++x)
                reinterpret_cast<float *>(image.scanLine(y))[4*x]=peak;
        Cinematic::Look::decode(image);
        return look.finishLinear(image,{},1);
    };
    auto low=sample(1), high=sample(2);
    EXPECT_GT(high.pixelColor(60,48).red(),low.pixelColor(60,48).red());
    EXPECT_EQ(high.pixelColor(60,48).blue(),0);
    EXPECT_EQ(high.pixelColor(0,0).red(),0);
}

TEST(CinematicScene, ContrastPivotsAtMiddleGrey)
{
    QImage frame(3,1,QImage::Format_RGBA32FPx4);
    auto *data=reinterpret_cast<float *>(frame.bits());
    for (int x=0;x<3;++x) {
        std::fill_n(data+4*x,3,x==0 ? .04f : x==1 ? .18f : .48f);
        data[4*x+3]=1;
    }
    const auto neutral=Cinematic::Look(QJsonObject{}).finishLinear(frame,{},1);
    const auto graded=Cinematic::Look(QJsonObject{{"contrast",1.3}}).finishLinear(frame,{},1);
    EXPECT_LT(graded.pixelColor(0,0).red(),neutral.pixelColor(0,0).red());
    EXPECT_EQ(graded.pixelColor(1,0),neutral.pixelColor(1,0));
    EXPECT_GT(graded.pixelColor(2,0).red(),neutral.pixelColor(2,0).red());
}

TEST(CinematicScene, ActorSurfaceModeIsOptionalAndValidated)
{
    QJsonObject actor{{"id","actor"},{"asset","actor.glb"}};
    auto check=[&]() {
        return Cinematic::validate({{"version",1},{"objects",QJsonArray{actor}},
            {"camera","Wide"},{"cameras",QJsonArray{QJsonObject{{"id","Wide"},{"path","0:0,2,5>0,1,0"}}}}}, {}, false);
    };
    EXPECT_TRUE(check().isEmpty());
    const QJsonObject turn{{"frame",0},{"yaw",15},{"pitch",-12},{"twist",7}};
    actor["headTurns"]=QJsonArray{turn};
    actor["breathing"]=1.5;
    EXPECT_TRUE(check().isEmpty());
    actor["headTurns"]=QJsonArray{turn,turn};
    EXPECT_TRUE(check().contains("ordered"));
    actor["headTurns"]=QJsonArray{QJsonObject{{"frame",1},{"roll",181}}};
    EXPECT_TRUE(check().contains("angle"));
    actor.remove("headTurns");
    actor["surfaceMode"]="albedo";
    EXPECT_TRUE(check().isEmpty());
    actor["surfaceMode"]="original";
    EXPECT_TRUE(check().isEmpty());
    actor["surfaceMode"]="packedPbr";
    EXPECT_TRUE(check().isEmpty());
    actor["surfaceMode"]="packedPbrNormal";
    actor["reflections"]=2;
    EXPECT_TRUE(check().isEmpty());
    actor["reflections"]=2.1;
    EXPECT_TRUE(check().contains("reflections"));
    actor.remove("reflections");
    actor["displacement"]=.02;
    EXPECT_TRUE(check().contains("height map"));
    actor["heightMap"]="armor.png";
    EXPECT_TRUE(check().isEmpty());
    actor["displacement"]=-.1;
    EXPECT_TRUE(check().isEmpty());
    actor["displacement"]=.11;
    EXPECT_TRUE(check().contains("displacement"));
    actor["displacement"]=0;
    actor["surfaceMode"]="unknown";
    EXPECT_TRUE(check().contains("surface mode"));
}

TEST(CinematicScene, LatticeEnvelopeIsSeekableAndValidated)
{
    QJsonObject cycle{{"frequency",.5},{"strength",.8}};
    EXPECT_NEAR(Cinematic::latticeWeight(cycle,0,24),0,1e-5);
    EXPECT_NEAR(Cinematic::latticeWeight(cycle,1,24),.8,1e-5);
    EXPECT_NEAR(Cinematic::latticeWeight(cycle,2,24),0,1e-5);
    const QJsonObject a{{"frame",12},{"strength",0}}, b{{"frame",36},{"strength",1}};
    cycle["keys"]=QJsonArray{a,b};
    EXPECT_TRUE(Cinematic::validateLattice({{"lattice",cycle}}).isEmpty());
    EXPECT_NEAR(Cinematic::latticeWeight(cycle,1,24),.5,1e-5);
    EXPECT_EQ(Cinematic::latticeWeight(cycle,2,24),1);
    EXPECT_EQ(Cinematic::latticeWeight(cycle,0,24),0);
    cycle["keys"]=QJsonArray{b,a};
    EXPECT_FALSE(Cinematic::validateLattice({{"lattice",cycle}}).isEmpty());
    EXPECT_FALSE(Cinematic::validateLattice({{"lattice",QJsonObject{{"strength",2}}}}).isEmpty());
}

TEST(CinematicScene, RebaseAssetsKeepsEveryObjectFilePointingAtTheSameFile)
{
    // Canvas moves scenes between directories: the mesh, height map and lattice
    // mask must all keep naming the same files, and absent fields stay absent.
    QJsonObject masked{{"id","a"},{"asset","models/hero.glb"},{"heightMap","maps/h.png"},
                       {"latticeMask","maps/mask.png"}};
    QJsonObject plain{{"id","b"},{"asset","models/prop.glb"}};
    QJsonObject scene{{"objects",QJsonArray{masked,plain}}};
    const QDir from("/projects/shot/scenes"), to("/projects/shot/export/v1");
    Cinematic::rebaseAssets(scene,from,to);
    const auto objects=scene["objects"].toArray();
    const auto a=objects[0].toObject(), b=objects[1].toObject();
    for (auto key : Cinematic::assetKeys())
        EXPECT_EQ(QDir::cleanPath(to.absoluteFilePath(a.value(key).toString())),
                  QDir::cleanPath(from.absoluteFilePath(masked.value(key).toString()))) << key.toStdString();
    EXPECT_EQ(a.value("latticeMask").toString(),"../../scenes/maps/mask.png");
    EXPECT_FALSE(b.contains("latticeMask"));
    EXPECT_FALSE(b.contains("heightMap"));
    EXPECT_EQ(b.value("id").toString(),"b");
}

TEST(CinematicScene, AcceptsAnimatedMaterialsLightsSoundsAndPresets)
{
    const QJsonObject actor{{"id","robot"},{"asset","robot.glb"},
        {"materialKeys",QJsonArray{QJsonObject{{"frame",0},{"emission",QJsonArray{0,0.4,1}}},
                                   QJsonObject{{"frame",24},{"emission",QJsonArray{1,0,0}},{"step",true}}}},
        {"visibility",QJsonArray{QJsonObject{{"frame",10},{"visible",false}}}},
        {"speedKeys",QJsonArray{QJsonObject{{"frame",12},{"speed",0}},QJsonObject{{"frame",36},{"speed",1}}}},
        {"clips",QJsonArray{QJsonObject{{"frame",0},{"clip","Walk"}},QJsonObject{{"frame",48},{"clip","Idle"},{"blend",0.4}}}},
        {"lookAt",QJsonArray{QJsonObject{{"frame",0},{"position",QJsonArray{0,1.6,4}},{"weight",0.8}}}},
        {"footsteps",QJsonObject{{"files",QJsonArray{"step1.wav","step2.wav"}},{"volumeJitter",2},{"pitchJitter",1}}}};
    const QJsonObject scene{{"version",1},{"objects",QJsonArray{actor}},{"camera","Wide"},
        {"cameras",QJsonArray{QJsonObject{{"id","Wide"},{"path","0:0,2,5>0,1,0"},
            {"shake",QJsonObject{{"amplitude",0.4},{"frequency",3}}},
            {"fovKeys",QJsonArray{QJsonObject{{"time",0},{"fov",45}},QJsonObject{{"time",2},{"fov",35}}}},
            {"focusKeys",QJsonArray{QJsonObject{{"time",0},{"distance",4}}}}}}},
        {"groups",QJsonObject{{"robots",QJsonArray{"robot"}}}},
        {"presets",QJsonArray{QJsonObject{{"type","flicker"},{"targets","@robots"},{"frame",30},{"duration",0.5}}}},
        {"lightTracks",QJsonArray{QJsonObject{{"id","alarm"},{"type","point"},{"flicker",QJsonObject{{"amount",0.3},{"rate",6}}},
            {"keys",QJsonArray{QJsonObject{{"frame",0},{"position",QJsonArray{0,3,0}},{"color",QJsonArray{2,0,0}},{"range",10}}}}}}},
        {"sounds",QJsonArray{QJsonObject{{"frame",24},{"files",QJsonArray{"hum.wav"}},{"emitter","robot"},{"loop",true},{"duration",3}}}},
        {"events",QJsonArray{QJsonObject{{"type","steam"},{"frame",5},{"position",QJsonArray{0,0,0}}},
                             QJsonObject{{"type","shake"},{"frame",6},{"strength",0.5},{"duration",0.4}}}},
        {"look",QJsonObject{{"fogColor",QJsonArray{0.5,0.4,0.3}},{"fogStart",8}}}};
    const auto error = Cinematic::validate(scene, {}, false);
    EXPECT_TRUE(error.isEmpty()) << error.toStdString();
}

TEST(CinematicScene, RejectsInvalidAnimatedFields)
{
    auto withActor = [](const QString &key, const QJsonValue &value) {
        QJsonObject actor{{"id","a"},{"asset","a.glb"}};
        actor[key] = value;
        return Cinematic::validate({{"version",1},{"objects",QJsonArray{actor}},{"camera","Wide"},
            {"cameras",QJsonArray{QJsonObject{{"id","Wide"},{"path","0:0,2,5>0,1,0"}}}}}, {}, false);
    };
    EXPECT_TRUE(withActor("breathing",1).isEmpty());
    EXPECT_FALSE(withActor("materialKeys",QJsonArray{QJsonObject{{"frame",0},{"emission",QJsonArray{999,0,0}}}}).isEmpty());
    EXPECT_FALSE(withActor("speedKeys",QJsonArray{QJsonObject{{"frame",4},{"speed",1}},QJsonObject{{"frame",2},{"speed",1}}}).isEmpty());
    EXPECT_FALSE(withActor("clips",QJsonArray{QJsonObject{{"frame",0},{"clip","Walk"},{"blend",30}}}).isEmpty());
    EXPECT_FALSE(withActor("footsteps",QJsonObject{{"files",QJsonArray{}}}).isEmpty());
    EXPECT_FALSE(Cinematic::validate({{"version",1},{"tracks",QJsonArray{QJsonObject{{"targets","@missing"}}}}}, {}, false).isEmpty());
    // A sound without files, in an otherwise valid scene, fails on the sound itself.
    const auto noFiles = Cinematic::validate({{"version",1},{"objects",QJsonArray{QJsonObject{{"id","a"},{"asset","a.glb"}}}},
        {"camera","Wide"},{"cameras",QJsonArray{QJsonObject{{"id","Wide"},{"path","0:0,2,5>0,1,0"}}}},
        {"sounds",QJsonArray{QJsonObject{{"frame",0}}}}}, {}, false);
    EXPECT_TRUE(noFiles.contains("sound files")) << noFiles.toStdString();
    EXPECT_TRUE(withActor("lookLimit",-1).contains("lookLimit"));
    EXPECT_TRUE(withActor("lookLimit",90).isEmpty());
}
