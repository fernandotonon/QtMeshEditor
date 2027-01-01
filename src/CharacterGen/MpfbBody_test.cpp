#include <gtest/gtest.h>

#include "MpfbBody.h"
#include "MpfbController.h"
#include <QJsonArray>
#include <QJsonObject>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <cstring>

using namespace CharacterGen;
using namespace CharacterGen::Mpfb;

namespace {

void putBlob(QByteArray& out, const char* name, uint8_t dtype, std::vector<uint64_t> shape, const QByteArray& raw)
{
    const uint32_t nl = uint32_t(std::strlen(name)), nd = uint32_t(shape.size());
    out.append(reinterpret_cast<const char*>(&nl), 4);
    out.append(name, int(nl));
    out.append(char(dtype));
    out.append(reinterpret_cast<const char*>(&nd), 4);
    for (uint64_t d : shape) out.append(reinterpret_cast<const char*>(&d), 8);
    const uint64_t bl = uint64_t(raw.size());
    out.append(reinterpret_cast<const char*>(&bl), 8);
    out.append(raw);
}
template <typename T> QByteArray bytesOf(const std::vector<T>& v) { return QByteArray(reinterpret_cast<const char*>(v.data()), int(v.size() * sizeof(T))); }
uint16_t half(float f) { if (f == 0.0f) return 0; if (f == 1.0f) return 0x3C00; if (f == -1.0f) return 0xBC00; if (f == 0.5f) return 0x3800; ADD_FAILURE() << "unsupported half"; return 0; }

const char* kMacro = R"({"macrotargets":{
 "gender":{"parts":[{"lowest":-0.01,"highest":1.01,"low":"female","high":"male"}]},
 "age":{"parts":[{"lowest":-0.01,"highest":1.01,"low":"young","high":"old"}]},
 "muscle":{"parts":[{"lowest":-0.01,"highest":1.01,"low":"averagemuscle","high":""}]},
 "weight":{"parts":[{"lowest":-0.01,"highest":1.01,"low":"averageweight","high":""}]},
 "height":{"parts":[{"lowest":-0.01,"highest":1.01,"low":"minheight","high":"maxheight"}]},
 "proportions":{"parts":[{"lowest":-0.01,"highest":1.01,"low":"idealproportions","high":""}]}}})";

/// Vertices 0..3 are the body (one quad), 4..5 are helper cube vertices; the rig is Root (cube "j-root") -> arm (cube "j-arm").
QByteArray syntheticBundle()
{
    std::vector<float> pos = {0, 0, 0,  10, 0, 0,  10, 10, 0,  0, 10, 0,  0, 0, 0,  5, 5, 0};
    std::vector<float> uv = {0, 0, 1, 0, 1, 1, 0, 1};
    std::vector<int32_t> fsize = {4}, fvert = {0, 1, 2, 3}, fuv = {0, 1, 2, 3};
    const QByteArray gnames = "j-arm\nj-root";
    std::vector<int32_t> gstart = {0, 1, 2}, granges = {5, 5, 4, 4};
    const QByteArray tnames = "macrodetails/universal-female-young-averagemuscle-averageweight\nmacrodetails/universal-male-young-averagemuscle-averageweight\nnose/test-incr";
    std::vector<int32_t> tstart = {0, 0, 1, 2}, tindex = {2, 2};
    std::vector<uint16_t> tdelta = {half(0), half(1), half(0),  half(0), half(0), half(1)};   // male: vertex 2 up by 1; nose: vertex 2 forward by 1
    const QByteArray rig = R"({"Root":{"parent":"","head":{"strategy":"CUBE","cube_name":"j-root"},"tail":{"strategy":"CUBE","cube_name":"j-root"}},
        "arm":{"parent":"Root","head":{"strategy":"CUBE","cube_name":"j-arm"},"tail":{"strategy":"CUBE","cube_name":"j-arm"}}})";
    const QByteArray weights = R"({"Root":[[0,1.0],[3,0.5],[4,1.0]],"arm":[[1,1.0],[2,1.0],[3,0.5]]})";
    const QByteArray meta = R"({"bodyVertices":4,"rig":"test"})";
    QByteArray b("QMCB1\0\0\0", 8);
    const uint32_t count = 16;
    b.append(reinterpret_cast<const char*>(&count), 4);
    putBlob(b, "base.positions", 0, {6, 3}, bytesOf(pos));
    putBlob(b, "base.texcoords", 0, {4, 2}, bytesOf(uv));
    putBlob(b, "body.face_size", 2, {1}, bytesOf(fsize));
    putBlob(b, "body.face_vertex", 2, {4}, bytesOf(fvert));
    putBlob(b, "body.face_uv", 2, {4}, bytesOf(fuv));
    putBlob(b, "groups.names", 3, {uint64_t(gnames.size())}, gnames);
    putBlob(b, "groups.start", 2, {3}, bytesOf(gstart));
    putBlob(b, "groups.ranges", 2, {2, 2}, bytesOf(granges));
    putBlob(b, "targets.names", 3, {uint64_t(tnames.size())}, tnames);
    putBlob(b, "targets.start", 2, {4}, bytesOf(tstart));
    putBlob(b, "targets.index", 2, {2}, bytesOf(tindex));
    putBlob(b, "targets.delta", 1, {2, 3}, bytesOf(tdelta));
    const QByteArray macro(kMacro);
    putBlob(b, "macro", 3, {uint64_t(macro.size())}, macro);
    putBlob(b, "rig", 3, {uint64_t(rig.size())}, rig);
    putBlob(b, "weights", 3, {uint64_t(weights.size())}, weights);
    putBlob(b, "meta", 3, {uint64_t(meta.size())}, meta);
    return b;
}

Data load()
{
    QmcBundle q;
    QString err;
    EXPECT_TRUE(q.parse(syntheticBundle(), &err)) << err.toStdString();
    Data d;
    EXPECT_TRUE(loadData(q, d, &err)) << err.toStdString();
    return d;
}

}  // namespace

TEST(MpfbBody, MacroWeightsAreLinearBetweenTheTwoNeighbouringTargets)
{
    const QJsonObject macro = QJsonDocument::fromJson(kMacro).object().value("macrotargets").toObject();
    Macros m;
    m.gender = 0.25f; m.age = 0.0f; m.muscle = 0.0f; m.weight = 0.0f;
    const auto stack = macroTargets(macro, m, 0.001f);
    float female = 0, male = 0;
    for (const auto& t : stack) {
        if (t.name == "macrodetails/universal-female-young-averagemuscle-averageweight") female = t.weight;
        if (t.name == "macrodetails/universal-male-young-averagemuscle-averageweight") male = t.weight;
    }
    ASSERT_GT(female, 0.0f);
    ASSERT_GT(male, 0.0f);
    EXPECT_NEAR(male / female, 0.2549f / 0.7451f, 0.01f);   // gender 0.25 of (-0.01..1.01): t = 0.2549
}

TEST(MpfbBody, SmallWeightsAreDroppedAndSlidersClamp)
{
    const QJsonObject macro = QJsonDocument::fromJson(kMacro).object().value("macrotargets").toObject();
    Macros m;
    m.gender = 5.0f;   // clamped to 1
    m.age = -3.0f;
    m.clamp();
    EXPECT_EQ(m.gender, 1.0f);
    EXPECT_EQ(m.age, 0.0f);
    for (const auto& t : macroTargets(macro, m, 0.5f)) EXPECT_GT(t.weight, 0.5f);
}

TEST(MpfbBody, LoadsASyntheticBundleAndRejectsABrokenOne)
{
    const Data d = load();
    EXPECT_TRUE(d.valid());
    EXPECT_EQ(d.bodyVertices, 4);
    EXPECT_EQ(d.targetNames.size(), 3);
    QmcBundle q;
    QByteArray broken = syntheticBundle();
    broken.chop(40);
    QString err;
    EXPECT_FALSE(q.parse(broken, &err));
}

TEST(MpfbBody, TargetsMoveVerticesByTheirWeight)
{
    const Data d = load();
    Params p;
    p.macros.gender = 1.0f;   // male: weight ~0.96 on the male target (vertex 2 up)
    p.macros.age = 0.0f; p.macros.muscle = 0.0f; p.macros.weight = 0.0f;
    p.details.emplace_back("nose/test-incr", 0.5f);
    QStringList missing;
    const std::vector<float> pos = shapedPositions(d, p, &missing);
    EXPECT_GT(pos[2 * 3 + 1], 10.9f);                // 10 + ~1
    EXPECT_NEAR(pos[2 * 3 + 2], 0.5f, 1e-4f);        // forward by 0.5 * 1
    EXPECT_FLOAT_EQ(pos[0], 0.0f);                    // untouched vertices stay
    p.details.emplace_back("nope", 1.0f);
    shapedPositions(d, p, &missing);
    EXPECT_TRUE(missing.contains("nope"));
}

TEST(MpfbBody, BuildsASkinnedBodyWithTheSkeletonPlacedFromTheShapedCubes)
{
    const Data d = load();
    Params p;
    p.facePlusZ = true;
    BuildReport rep;
    QString err;
    const Dna::Rig rig = buildRig(d, p, &rep, &err);
    ASSERT_EQ(rig.meshes.size(), 1u) << err.toStdString();
    ASSERT_EQ(rig.joints.size(), 2u);
    EXPECT_EQ(rig.joints[0].name, "Root");
    EXPECT_EQ(rig.joints[0].parent, -1);
    EXPECT_EQ(rig.joints[1].name, "arm");
    EXPECT_EQ(rig.joints[1].parent, 0);
    // arm cube is vertex 5 (5,5,0) dm -> (0.5,0.5,0) m; Root cube is vertex 4 (0,0,0): the arm is parent-relative
    EXPECT_NEAR(rig.joints[1].translation[0], 0.5, 1e-5);
    EXPECT_NEAR(rig.joints[1].translation[1], 0.5, 1e-5);
    const Dna::Mesh& m = rig.meshes.front();
    EXPECT_EQ(m.positions.size(), size_t(4) * 3);
    EXPECT_NEAR(m.positions[3], 1.0f, 1e-5f);        // decimetres -> metres
    ASSERT_EQ(m.skin.size(), 4u);
    float sum = 0;
    for (const auto& s : m.skin[3]) sum += s.weight;   // vertex 3 splits between both bones
    EXPECT_NEAR(sum, 1.0f, 1e-5f);
    EXPECT_EQ(m.skin[3].size(), 2u);
    EXPECT_EQ(rep.bodyTriangles, 2);
    EXPECT_EQ(rep.joints, 2);
    EXPECT_NEAR(rep.heightMetres, 1.0f, 0.1f);   // the default macros add part of the male target
}

TEST(MpfbBody, FacesMinusZByDefaultByTurningTheRig)
{
    const Data d = load();
    Params plus, minus;
    plus.facePlusZ = true;
    const Dna::Rig a = buildRig(d, plus), b = buildRig(d, minus);
    ASSERT_FALSE(a.meshes.empty());
    ASSERT_FALSE(b.meshes.empty());
    EXPECT_NEAR(a.meshes[0].positions[3], -b.meshes[0].positions[3], 1e-4f);   // x mirrors under a 180 degree yaw
}

TEST(MpfbBody, ReportsAnUnloadedDataSetAsAnError)
{
    Data empty;
    QString err;
    const Dna::Rig rig = buildRig(empty, Params(), nullptr, &err);
    EXPECT_TRUE(rig.meshes.empty());
    EXPECT_FALSE(err.isEmpty());
}


TEST(MpfbParams, ReadsSlidersRaceAndRejectsBadValues)
{
    using namespace CharacterGen::Mpfb;
    Params p;
    QString err;
    ASSERT_TRUE(paramsFromJson(QJsonObject{{"gender", 0.0}, {"age", 0.25}, {"race", "asian"}, {"expressions", false}, {"clothes", QJsonArray{"a", "b"}}}, nullptr, nullptr, p, &err)) << err.toStdString();
    EXPECT_FLOAT_EQ(p.macros.gender, 0.0f);
    EXPECT_FLOAT_EQ(p.macros.age, 0.25f);
    EXPECT_FLOAT_EQ(p.macros.race[0], 1.0f);
    EXPECT_FLOAT_EQ(p.macros.race[1], 0.0f);
    EXPECT_FALSE(p.expressions);
    EXPECT_EQ(p.clothes.size(), 2);

    Params q;
    EXPECT_FALSE(paramsFromJson(QJsonObject{{"age", 1.5}}, nullptr, nullptr, q, &err));
    EXPECT_NE(err.indexOf("between 0 and 1"), -1);
    EXPECT_FALSE(paramsFromJson(QJsonObject{{"race", "martian"}}, nullptr, nullptr, q, &err));
    EXPECT_FALSE(paramsFromJson(QJsonObject{{"clothes", "shirt"}}, nullptr, nullptr, q, &err));
    EXPECT_FALSE(paramsFromJson(QJsonObject{{"hair", 3}}, nullptr, nullptr, q, &err));
}

TEST(MpfbParams, RaceWeightsHairColourAndSkinTint)
{
    using namespace CharacterGen::Mpfb;
    Params p;
    QString err;
    ASSERT_TRUE(paramsFromJson(QJsonObject{{"race_weights", QJsonArray{2.0, 2.0, 0.0}}, {"hair_colour", "#102030"}, {"skin", "#a06040"}}, nullptr, nullptr, p, &err)) << err.toStdString();
    EXPECT_FLOAT_EQ(p.macros.race[0], 0.5f);
    EXPECT_FLOAT_EQ(p.macros.race[2], 0.0f);
    EXPECT_TRUE(p.tintHair);
    EXPECT_TRUE(p.tintSkin);
    EXPECT_NEAR(p.hairColour[2], 0x30 / 255.0f, 0.02f);
    Params q;
    EXPECT_FALSE(paramsFromJson(QJsonObject{{"race_weights", QJsonArray{1.0}}}, nullptr, nullptr, q, &err));
    EXPECT_FALSE(paramsFromJson(QJsonObject{{"hair_colour", "chartreuse-ish"}}, nullptr, nullptr, q, &err));
}

TEST(MpfbBody, RaceWeightsAreRelative)
{
    Macros a, b;
    a.race = {1.0f, 1.0f, 1.0f};
    b.race = {2.0f, 0.0f, 0.0f};
    a.clamp(); b.clamp();
    for (float r : a.race) EXPECT_NEAR(r, 1.0f / 3.0f, 1e-5f);
    EXPECT_NEAR(b.race[0], 1.0f, 1e-5f);
}
