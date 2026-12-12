/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "DccToolsController.h"
#include "MCPServer.h"

#include <QSignalSpy>

class DccToolsControllerTest : public ::testing::Test {
protected:
    void SetUp() override { ctl = DccToolsController::instance(); ctl->setServer(nullptr); }
    DccToolsController* ctl = nullptr;
};

TEST_F(DccToolsControllerTest, HelpersParseAndSplit)
{
    const QVariantList p = ctl->parsePoints("0,0,0; 1, 2.5 ,3;-4,5,6");
    ASSERT_EQ(p.size(), 3);
    EXPECT_DOUBLE_EQ(p[1].toList()[1].toDouble(), 2.5);
    EXPECT_TRUE(ctl->parsePoints("1,2").isEmpty());          // wrong arity
    EXPECT_TRUE(ctl->parsePoints("1,2,x").isEmpty());        // not a number
    EXPECT_TRUE(ctl->parsePoints("").isEmpty());
    EXPECT_EQ(ctl->splitList(" normal , ao,,height "), (QStringList{"normal", "ao", "height"}));
    EXPECT_TRUE(ctl->splitList("").isEmpty());
}

TEST_F(DccToolsControllerTest, CircleProfileIsClosedAndClamped)
{
    const QVariantList c = ctl->circleProfile(2.0, 8);
    ASSERT_EQ(c.size(), 8);
    for (const QVariant& v : c) {
        const QVariantList xy = v.toList();
        EXPECT_NEAR(std::hypot(xy[0].toDouble(), xy[1].toDouble()), 2.0, 1e-9);
    }
    EXPECT_EQ(ctl->circleProfile(1.0, 1).size(), 3);     // at least a triangle
    EXPECT_EQ(ctl->circleProfile(1.0, 1000).size(), 64); // capped
    EXPECT_NEAR(std::hypot(ctl->circleProfile(-1.0, 4)[0].toList()[0].toDouble(), 0.0), 0.1, 1e-9); // bad radius falls back
}

TEST_F(DccToolsControllerTest, RunWithoutAServerReportsAnError)
{
    QSignalSpy spy(ctl, &DccToolsController::statusChanged);
    EXPECT_FALSE(ctl->run("list_cameras", {}));
    EXPECT_TRUE(ctl->statusIsError());
    EXPECT_FALSE(ctl->status().isEmpty());
    EXPECT_GE(spy.count(), 1);
    EXPECT_FALSE(ctl->busy());
}

TEST_F(DccToolsControllerTest, RunForwardsToolResultsAndErrors)
{
    MCPServer server;
    ctl->setServer(&server);
    EXPECT_FALSE(ctl->run("no_such_tool", {}));
    EXPECT_TRUE(ctl->statusIsError());
    EXPECT_FALSE(ctl->run("create_text", {{"text", ""}}));                    // a rejected call surfaces its message
    EXPECT_TRUE(ctl->statusIsError());
    EXPECT_FALSE(ctl->status().isEmpty());
    EXPECT_FALSE(ctl->run("create_curve", {{"name", "c"}, {"points", QVariantList{}}}));
    EXPECT_FALSE(ctl->busy());
    ctl->setServer(nullptr);
}

TEST_F(DccToolsControllerTest, DefaultOutputDirEndsWithTheLeaf)
{
    EXPECT_TRUE(ctl->defaultOutputDir("QtMeshEditor_maps").endsWith("QtMeshEditor_maps"));
}
