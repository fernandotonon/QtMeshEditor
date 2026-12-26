/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "CurveObjects.h"

#include <Ogre.h>
#include "CLIPipeline.h"
#include "Manager.h"
#include "TestHelpers.h"

using namespace CurveObjects;
using Ogre::Vector3;

TEST(CurveObjects, ValidateRejectsBadCurves)
{
    QString e;
    Curve c;
    EXPECT_FALSE(validate(c, &e)); // no points
    c.points = {Vector3(0, 0, 0)};
    EXPECT_FALSE(validate(c, &e)); // one point
    c.points = {Vector3(0, 0, 0), Vector3(1, 0, 0)};
    EXPECT_TRUE(validate(c, &e));
    c.closed = true;
    EXPECT_FALSE(validate(c, &e)); // closed needs 3
    c.closed = false;
    c.samplesPerSpan = 0;
    EXPECT_FALSE(validate(c, &e));
    c.samplesPerSpan = 8;
    c.points[1].x = NAN;
    EXPECT_FALSE(validate(c, &e));
}

TEST(CurveObjects, SampleFollowsTheControlPointsAndSmoothFlag)
{
    Curve c;
    c.points = {Vector3(0, 0, 0), Vector3(1, 1, 0), Vector3(2, 0, 0)};
    c.samplesPerSpan = 4;
    const std::vector<Vector3> s = sample(c);
    EXPECT_EQ(s.size(), 2u * 4u + 1u);                 // 2 spans x 4 samples + the end point
    EXPECT_NEAR((s[4] - Vector3(1, 1, 0)).length(), 0.0f, 1e-5f); // passes through the control point
    c.smooth = false;
    EXPECT_EQ(sample(c).size(), 3u);                    // straight segments: the points themselves
    c.smooth = true;
    c.closed = true;
    EXPECT_EQ(sample(c).size(), 3u * 4u);               // closed: no repeated end point
}

class CurveObjectsSceneTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_TRUE(tryInitOgre()) << "Ogre init failed (Xvfb/GL required in CI)";
        createStandardOgreMaterials();
        ASSERT_TRUE(CLIPipeline::initOgreHeadless());
        mgr = Manager::getSingletonPtr();
        ASSERT_NE(mgr, nullptr);
    }
    void TearDown() override
    {
        if (!mgr) return;
        CurveObjects::remove(QStringLiteral("curvetest_a"));
        CurveObjects::remove(QStringLiteral("curvetest_b"));
    }
    Manager* mgr = nullptr;
};

TEST_F(CurveObjectsSceneTest, CreateEditAndRemove)
{
    Curve c;
    c.points = {Vector3(0, 0, 0), Vector3(1, 2, 0), Vector3(3, 0, 1)};
    QString err;
    Ogre::SceneNode* n = create("curvetest_a", Vector3(10, 0, 0), c, &err);
    ASSERT_NE(n, nullptr) << err.toStdString();
    EXPECT_TRUE(isCurve(n));
    EXPECT_TRUE(names().contains("curvetest_a"));
    EXPECT_EQ(create("curvetest_a", Vector3::ZERO, c, &err), nullptr); // duplicate name

    Curve back;
    ASSERT_TRUE(get(n, &back));
    EXPECT_EQ(back.points.size(), 3u);

    // world samples follow the node's transform
    std::vector<Vector3> w = sampleWorld(n);
    ASSERT_FALSE(w.empty());
    EXPECT_NEAR(w.front().x, 10.0f, 1e-4f);
    n->setPosition(Vector3(20, 0, 0));
    n->_update(true, false);
    EXPECT_NEAR(sampleWorld(n).front().x, 20.0f, 1e-4f);

    // edit: points change, the bad edit is refused and leaves the curve alone
    back.points.push_back(Vector3(5, 5, 5));
    ASSERT_TRUE(set(n, back, &err));
    Curve now;
    get(n, &now);
    EXPECT_EQ(now.points.size(), 4u);
    Curve bad = back;
    bad.points.resize(1);
    EXPECT_FALSE(set(n, bad, &err));
    get(n, &now);
    EXPECT_EQ(now.points.size(), 4u);

    // the overlay exists and can be hidden for captures
    EXPECT_TRUE(mgr->getSceneMgr()->hasManualObject("CurveLine_curvetest_a"));
    setOverlaysVisible(false);
    EXPECT_FALSE(mgr->getSceneMgr()->getSceneNode("Unnamed_CurveOverlay_curvetest_a")->getAttachedObject(0)->isVisible());
    setOverlaysVisible(true);

    CurveObjects::remove(QStringLiteral("curvetest_a"));
    EXPECT_FALSE(mgr->hasSceneNode("curvetest_a"));
    EXPECT_FALSE(mgr->getSceneMgr()->hasManualObject("CurveLine_curvetest_a"));
    EXPECT_FALSE(names().contains("curvetest_a"));
    // the name is reusable afterwards (stale overlay objects would throw)
    ASSERT_NE(create("curvetest_a", Vector3::ZERO, c, &err), nullptr) << err.toStdString();
}
