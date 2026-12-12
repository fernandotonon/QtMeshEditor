// qtmesh scan x map baking: pair planning, freshness, validation, config parsing.

#include "ScanBake.h"
#include "ScanConfig.h"
#include "ScanEngine.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

namespace {
QString touch(const QDir& d, const QString& name, const QByteArray& body = "x")
{
    const QString p = d.filePath(name);
    QFile f(p);
    EXPECT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(body);
    return p;
}
void setAge(const QString& path, int secondsAgo)
{
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::ReadWrite));
    f.setFileTime(QDateTime::currentDateTime().addSecs(-secondsAgo), QFileDevice::FileModificationTime);
}
ScanBake::Settings normalAo()
{
    ScanBake::Settings s;
    s.maps = {"normal", "ao"};
    return s;
}
} // namespace

TEST(ScanBake, ValidateRejectsBadSettings)
{
    EXPECT_TRUE(ScanBake::validate(normalAo()).isEmpty());
    ScanBake::Settings s = normalAo();
    s.maps = {"normal", "bogus"};
    EXPECT_FALSE(ScanBake::validate(s).isEmpty());
    s = normalAo(); s.format = "tga";
    EXPECT_FALSE(ScanBake::validate(s).isEmpty());
    s = normalAo(); s.tangents = "weird";
    EXPECT_FALSE(ScanBake::validate(s).isEmpty());
    s = normalAo(); s.resolution = 4;
    EXPECT_FALSE(ScanBake::validate(s).isEmpty());
    s = normalAo(); s.maps = {"all"};
    EXPECT_FALSE(ScanBake::validate(s).isEmpty()) << "'all' is expanded by the CLI/config layer, not by validate";
}

TEST(ScanBake, PairsFilesByNameWithinADirectoryAndFlagsMissingMaps)
{
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QDir d(tmp.path());
    const QString low = touch(d, "Rock_low.obj"), high = touch(d, "Rock_high.obj");
    touch(d, "Tree.obj"); // not a pair member
    const ScanBake::Plan plan = ScanBake::planPairs({low, high, d.filePath("Tree.obj")}, normalAo());
    ASSERT_EQ(plan.pairs.size(), 1u);
    EXPECT_EQ(plan.pairs[0].base, "Rock");
    EXPECT_EQ(plan.pairs[0].lowFiles, QStringList{low});
    EXPECT_EQ(plan.pairs[0].highFiles, QStringList{high});
    EXPECT_EQ(plan.pairs[0].stale, (QStringList{"normal", "ao"}));
    EXPECT_EQ(QDir(plan.pairs[0].outDir).absolutePath(), QDir(tmp.path()).absolutePath());
}

TEST(ScanBake, UpToDateMapsAreNotStaleButOlderOnesAre)
{
    QTemporaryDir tmp;
    const QDir d(tmp.path());
    const QString low = touch(d, "Rock_low.obj"), high = touch(d, "Rock_high.obj");
    setAge(low, 100); setAge(high, 100);
    const QString nrm = touch(d, "Rock_normal.png"); // fresh
    const QString ao = touch(d, "Rock_ao.png");
    setAge(ao, 500);                                 // older than the sources
    const ScanBake::Plan plan = ScanBake::planPairs({low, high}, normalAo());
    ASSERT_EQ(plan.pairs.size(), 1u);
    EXPECT_EQ(plan.pairs[0].stale, QStringList{"ao"});
    Q_UNUSED(nrm);
}

TEST(ScanBake, SameBaseInDifferentDirectoriesDoesNotPair)
{
    QTemporaryDir tmp;
    const QDir d(tmp.path());
    ASSERT_TRUE(d.mkpath("a"));
    ASSERT_TRUE(d.mkpath("b"));
    const QString low = touch(QDir(d.filePath("a")), "Rock_low.obj");
    const QString high = touch(QDir(d.filePath("b")), "Rock_high.obj");
    const ScanBake::Plan plan = ScanBake::planPairs({low, high}, normalAo());
    EXPECT_TRUE(plan.pairs.empty());
    EXPECT_EQ(plan.unpaired.size(), 2);
}

TEST(ScanBake, ExplicitOutputDirAndExrExtensionAreHonoured)
{
    QTemporaryDir tmp, out;
    const QDir d(tmp.path());
    const QString low = touch(d, "Rock_low.obj"), high = touch(d, "Rock_high.obj");
    touch(QDir(out.path()), "Rock_normal.png"); // wrong extension for exr: still missing
    ScanBake::Settings s;
    s.maps = {"normal"};
    s.format = "exr";
    s.outputDir = out.path();
    const ScanBake::Plan plan = ScanBake::planPairs({low, high}, s);
    ASSERT_EQ(plan.pairs.size(), 1u);
    EXPECT_EQ(plan.pairs[0].stale, QStringList{"normal"});
    EXPECT_EQ(QDir(plan.pairs[0].outDir).absolutePath(), QDir(out.path()).absolutePath());
}

TEST(ScanBake, ConfigParsesTheBakeSection)
{
    const ScanConfig c = ScanConfig::fromVariantMap(QVariantMap{
        {"bake", QVariantMap{{"maps", QStringList{"normal", "ao"}}, {"output_dir", "maps"}, {"resolution", 2048},
                             {"format", "exr"}, {"tangents", "uv"}, {"run", true}}}});
    EXPECT_EQ(c.bakeMaps, (QStringList{"normal", "ao"}));
    EXPECT_EQ(c.bakeDir, "maps");
    EXPECT_EQ(c.bakeResolution, 2048);
    EXPECT_EQ(c.bakeFormat, "exr");
    EXPECT_EQ(c.bakeTangents, "uv");
    EXPECT_TRUE(c.bakeRun);
    const ScanConfig d = ScanConfig::defaults();
    EXPECT_TRUE(d.bakeMaps.isEmpty()); // the pass is opt-in: existing scans are unchanged
    EXPECT_FALSE(d.bakeRun);
}

TEST(ScanBake, ScanReportsAnUnbakedPairWithoutWritingAnything)
{
    QTemporaryDir tmp;
    const QDir d(tmp.path());
    const char* obj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n";
    touch(d, "Rock_low.obj", obj);
    touch(d, "Rock_high.obj", obj);
    ScanConfig c = ScanConfig::defaults();
    c.bakeMaps = {"normal"};
    const ScanResult r = ScanEngine::run(c, tmp.path());
    int found = 0;
    for (const Finding& f : r.findings)
        if (f.rule == "unbaked_pair") {
            ++found;
            EXPECT_EQ(f.severity, Severity::Warning);
            EXPECT_EQ(f.file, "Rock_low.obj");
            EXPECT_FALSE(f.fixed);
        }
    EXPECT_EQ(found, 1);
    EXPECT_FALSE(QFileInfo(d.filePath("Rock_normal.png")).exists());
}
