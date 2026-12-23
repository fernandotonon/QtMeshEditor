// Epic #743 — MCP stylized-shader tools: listing, argument validation, live edit.

#include <gtest/gtest.h>

#include <QJsonArray>
#include <QJsonObject>

#define private public
#include "MCPServer.h"
#undef private

#include "MaterialPresetLibrary.h"
#include "TestHelpers.h"

namespace {
QString textOf(const QJsonObject& r)
{
    const QJsonArray c = r["content"].toArray();
    return c.isEmpty() ? QString() : c[0].toObject()["text"].toString();
}
bool isError(const QJsonObject& r) { return r["isError"].toBool(); }
} // namespace

class MCPServerStylizedTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(tryInitOgre());
        server = std::make_unique<MCPServer>();
    }
    std::unique_ptr<MCPServer> server;
};

TEST_F(MCPServerStylizedTest, PresetListMentionsTheStylizedFamily)
{
    const QString t = textOf(server->toolListMaterialPresets({}));
    for (const QString& n : {"Toon", "Toon + Outline", "Hologram", "X-Ray", "Vertex Color"})
        EXPECT_TRUE(t.contains(n)) << n.toStdString();
    EXPECT_TRUE(t.contains("list_stylized_tunables"));
}

TEST_F(MCPServerStylizedTest, ListTunablesValidatesThePreset)
{
    EXPECT_TRUE(isError(server->toolListStylizedTunables({})));
    EXPECT_TRUE(isError(server->toolListStylizedTunables({{"preset", "Plastic (Red)"}})));
    const auto ok = server->toolListStylizedTunables({{"preset", "Toon + Outline"}});
    EXPECT_FALSE(isError(ok));
    const QString t = textOf(ok);
    EXPECT_TRUE(t.contains("bands"));
    EXPECT_TRUE(t.contains("outlineWidth"));
}

TEST_F(MCPServerStylizedTest, SetTunableValidatesEveryArgument)
{
    EXPECT_TRUE(isError(server->toolSetStylizedTunable({{"key", "bands"}, {"value", 3}})));                 // no preset
    EXPECT_TRUE(isError(server->toolSetStylizedTunable({{"preset", "Toon"}, {"value", 3}})));               // no key
    EXPECT_TRUE(isError(server->toolSetStylizedTunable({{"preset", "Toon"}, {"key", "bands"}})));           // no value
    EXPECT_TRUE(isError(server->toolSetStylizedTunable({{"preset", "Toon"}, {"key", "nope"}, {"value", 1}})));
    EXPECT_TRUE(isError(server->toolSetStylizedTunable({{"preset", "Toon"}, {"key", "bands"}, {"value", true}})));
    EXPECT_TRUE(isError(server->toolSetStylizedTunable(
        {{"preset", "Toon"}, {"key", "baseColour"}, {"value", QJsonArray{1.0, "x", 0.0}}})));              // non-numeric colour
    EXPECT_TRUE(isError(server->toolSetStylizedTunable(
        {{"preset", "Toon"}, {"key", "baseColour"}, {"value", "not a colour"}})));
}

TEST_F(MCPServerStylizedTest, SetTunableAppliesNumbersColourStringsAndArrays)
{
    EXPECT_FALSE(isError(server->toolSetStylizedTunable({{"preset", "Toon"}, {"key", "bands"}, {"value", 5}})));
    EXPECT_FALSE(isError(server->toolSetStylizedTunable(
        {{"preset", "Toon"}, {"key", "baseColour"}, {"value", "#336699"}})));
    EXPECT_FALSE(isError(server->toolSetStylizedTunable(
        {{"preset", "Toon"}, {"key", "shadowColour"}, {"value", QJsonArray{0.1, 0.2, 0.3}}})));

    double bands = 0;
    QString base;
    for (const QVariant& v : MaterialPresetLibrary::instance()->presetTunables("Toon")) {
        const QVariantMap m = v.toMap();
        if (m["key"] == "bands") bands = m["value"].toDouble();
        if (m["key"] == "baseColour") base = m["value"].toString();
    }
    EXPECT_DOUBLE_EQ(bands, 5.0);
    EXPECT_EQ(base.toLower(), "#336699");
}
