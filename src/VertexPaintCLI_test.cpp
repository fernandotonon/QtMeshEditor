// `qtmesh vertex-paint` / `vertex-bake` (#631): the argument parsing that needs no mesh,
// plus the PS1 MAT shading vocabulary the RSD round trip relies on.

#include <gtest/gtest.h>

#include "PS1/PS1MAT.h"
#include "VertexPaintCLI.h"
#include "VertexShading.h"

#include <QTemporaryDir>

TEST(VertexPaintCLI, FaceListParsing)
{
    std::vector<int> f;
    ASSERT_TRUE(VertexPaintCLI::parseFaceList("0,2,5-8", &f));
    EXPECT_EQ(f, (std::vector<int>{0, 2, 5, 6, 7, 8}));
    ASSERT_TRUE(VertexPaintCLI::parseFaceList(" 3 ", &f));
    EXPECT_EQ(f, (std::vector<int>{3}));
    EXPECT_FALSE(VertexPaintCLI::parseFaceList("", &f));
    EXPECT_FALSE(VertexPaintCLI::parseFaceList("a,b", &f));
    EXPECT_FALSE(VertexPaintCLI::parseFaceList("-1", &f));
    EXPECT_FALSE(VertexPaintCLI::parseFaceList("5-2", &f));
    EXPECT_FALSE(VertexPaintCLI::parseFaceList("1-2-3", &f));
    EXPECT_FALSE(VertexPaintCLI::parseFaceList("0-99999999999", &f));
}

TEST(VertexPaintPs1, MatLettersMapToShadingModesAndBack)
{
    struct Row { char letter; FaceShadingMode mode; bool textured; char back; };
    const Row rows[] = {
        {'C', FaceShadingMode::Flat, false, 'C'},
        {'G', FaceShadingMode::Smooth, false, 'G'},
        {'D', FaceShadingMode::Textured, true, 'D'},
        {'H', FaceShadingMode::TexturedSmooth, true, 'H'},
    };
    for (const Row& r : rows) {
        FaceShadingMode m;
        ASSERT_TRUE(VertexShading::modeFromMatType(r.letter, &m)) << r.letter;
        EXPECT_EQ(m, r.mode) << r.letter;
        EXPECT_EQ(VertexShading::matTypeFor(m, r.textured), r.back) << r.letter;
    }
    FaceShadingMode m;
    EXPECT_TRUE(VertexShading::modeFromMatType('T', &m)); // textured, no colour == a white tint
    EXPECT_EQ(m, FaceShadingMode::Textured);
    EXPECT_FALSE(VertexShading::modeFromMatType('Z', &m));
    // A mode that needs a texture degrades to its untextured letter on an untextured face.
    EXPECT_EQ(VertexShading::matTypeFor(FaceShadingMode::Textured, false), 'C');
    EXPECT_EQ(VertexShading::matTypeFor(FaceShadingMode::TexturedSmooth, false), 'G');
    EXPECT_EQ(VertexShading::matTypeFor(FaceShadingMode::Smooth, true), 'H');
    EXPECT_EQ(VertexShading::matTypeFor(FaceShadingMode::Flat, true), 'D');
}

TEST(VertexPaintPs1, MixedShadingMatRoundTripsLetterForLetter)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.filePath("mixed.mat");
    QVector<PS1MAT::MatEntry> in;
    const auto colourOnly = [](char type, QColor c, int n) {
        PS1MAT::MatEntry e;
        e.typeChar = type;
        e.rgb = c;
        for (int i = 0; i < n; ++i) e.vertColors.push_back(i == 0 ? c : QColor(c.red() / 2, c.green(), c.blue(), 255));
        return e;
    };
    in.push_back(colourOnly('C', QColor(10, 20, 30), 1));
    in.push_back(colourOnly('G', QColor(200, 100, 50), 4));
    PS1MAT::MatEntry d = colourOnly('D', QColor(1, 2, 3), 1);
    d.textured = true; d.textureIndex = 0; d.uvs = {{0, 0}, {8, 0}, {8, 8}, {0, 8}};
    in.push_back(d);
    PS1MAT::MatEntry h = colourOnly('H', QColor(90, 80, 70), 4);
    h.textured = true; h.textureIndex = 0; h.uvs = {{0, 0}, {8, 0}, {8, 8}, {0, 8}};
    in.push_back(h);
    ASSERT_TRUE(PS1MAT::writeMatFile(path, in));
    QVector<PS1MAT::MatEntry> out;
    ASSERT_TRUE(PS1MAT::parseMatFile(path, out));
    ASSERT_EQ(out.size(), in.size());
    for (int i = 0; i < in.size(); ++i) {
        EXPECT_EQ(out[i].typeChar, in[i].typeChar) << i;
        FaceShadingMode a, b;
        ASSERT_TRUE(VertexShading::modeFromMatType(in[i].typeChar, &a));
        ASSERT_TRUE(VertexShading::modeFromMatType(out[i].typeChar, &b));
        EXPECT_EQ(a, b) << i;
        EXPECT_EQ(out[i].vertColors.size(), in[i].vertColors.size()) << i;
    }
}

TEST(VertexPaintPs1, ShadingModesSurviveTheMeshBindingRoundTripCodec)
{
    // What the exporter reads back (`readModesFromMesh`) is the same RLE blob the editor writes.
    std::vector<uint8_t> modes{0, 0, 1, 1, 1, 3, 2, 0};
    std::vector<uint8_t> back;
    ASSERT_TRUE(VertexShading::decodeModes(VertexShading::encodeModes(modes), &back));
    EXPECT_EQ(back, modes);
}
