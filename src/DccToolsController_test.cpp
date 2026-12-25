/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "DccToolsController.h"
#include "LatticeDeformer.h"
#include "MCPServer.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>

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

TEST_F(DccToolsControllerTest, SaveAsPreservesSourceMeshAndHeightMap)
{
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QDir root(tmp.path());
    for (const auto folder : {"source", "destination"}) {
        ASSERT_TRUE(root.mkdir(folder));
        for (const auto name : {"hero.obj", "height.png"}) {
            QFile file(root.filePath(QString(folder) + "/" + name));
            ASSERT_TRUE(file.open(QIODevice::WriteOnly));
            file.write(folder);
        }
    }
    const QJsonObject doc{{"version",1},{"camera","Wide"},
        {"cameras",QJsonArray{QJsonObject{{"id","Wide"},{"path","0:0,2,4>0,0,0"}}}},
        {"objects",QJsonArray{QJsonObject{{"id","hero"},{"asset","hero.obj"},
            {"heightMap","height.png"},{"displacement",.02}}}}};
    const auto source = QUrl::fromLocalFile(root.filePath("source/shot.qmscene"));
    const auto dest = QUrl::fromLocalFile(root.filePath("destination/shot.qmscene"));
    ASSERT_TRUE(ctl->storeScene(source, doc).isEmpty());
    const auto loaded = ctl->loadScene(source);
    ASSERT_TRUE(loaded["error"].toString().isEmpty());
    ASSERT_TRUE(ctl->storeScene(dest, loaded["document"].toJsonObject()).isEmpty());
    QFile saved(dest.toLocalFile());
    ASSERT_TRUE(saved.open(QIODevice::ReadOnly));
    const auto actor = QJsonDocument::fromJson(saved.readAll()).object()["objects"].toArray().first().toObject();
    EXPECT_EQ(actor["asset"].toString(), QStringLiteral("../source/hero.obj"));
    EXPECT_EQ(actor["heightMap"].toString(), QStringLiteral("../source/height.png"));
}

TEST_F(DccToolsControllerTest, LatticeImportValidatesBeforeEmbedding)
{
    QTemporaryDir tmp;
    QFile file(tmp.filePath("cage.json"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("{}");
    file.close();
    const auto url=QUrl::fromLocalFile(file.fileName());
    EXPECT_FALSE(ctl->loadLatticeGrid(url)["error"].toString().isEmpty());
    auto grid=Lattice::Grid::fromBounds(Ogre::AxisAlignedBox(-1,-1,-1,1,1,1),3,3,3);
    grid.points[13].y+=.5f;
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(grid.toJson()).toJson());
    file.close();
    EXPECT_EQ(ctl->loadLatticeGrid(url)["grid"].toJsonObject(),grid.toJson());
}
