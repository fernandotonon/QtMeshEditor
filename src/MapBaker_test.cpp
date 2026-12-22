/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "MapBaker.h"

using namespace MapBaker;
using Ogre::Vector2;
using Ogre::Vector3;

namespace {
// A unit quad in the XY plane facing +Z, UV covering the whole [0,1] square.
Mesh quad(float z = 0.0f, bool uv = true)
{
    Mesh m;
    m.positions = {{0, 0, z}, {1, 0, z}, {1, 1, z}, {0, 1, z}};
    m.normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
    if (uv) m.uvs = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    m.indices = {0, 1, 2, 0, 2, 3};
    m.triMaterial = {0, 0};
    return m;
}
QRgb px(const Result& r, MapType t, int x, int y) { return r.maps.at(t).pixel(x, y); }
Options small() { Options o; o.resolution = 32; o.paddingPixels = 2; o.aoSamples = 16; o.cageDistance = 0.1f; o.aoDistance = 0.5f; return o; }
}

TEST(MapBaker, MapIdsRoundTrip)
{
    for (const QString& id : allMapIds()) {
        MapType t;
        ASSERT_TRUE(mapFromId(id, &t)) << id.toStdString();
        EXPECT_EQ(mapId(t), id);
    }
    MapType t;
    EXPECT_FALSE(mapFromId("bogus", &t));
}

TEST(MapBaker, BvhFindsNearestHitAndMisses)
{
    Mesh m = quad(0.0f);
    Mesh far = quad(2.0f);
    const uint32_t off = uint32_t(m.positions.size());
    for (auto& p : far.positions) m.positions.push_back(p);
    for (uint32_t i : far.indices) m.indices.push_back(i + off);
    Bvh bvh(m);
    Hit h;
    ASSERT_TRUE(bvh.closest({0.5f, 0.25f, 5.0f}, {0, 0, -1}, 100.0f, &h));
    EXPECT_NEAR(h.t, 3.0f, 1e-4f); // the z=2 quad is nearer than z=0
    EXPECT_FALSE(bvh.closest({0.5f, 0.25f, 5.0f}, {0, 0, -1}, 2.0f, &h)); // maxT too short
    EXPECT_FALSE(bvh.closest({5.0f, 5.0f, 5.0f}, {0, 0, -1}, 100.0f, &h));
    EXPECT_TRUE(bvh.occluded({0.5f, 0.25f, 5.0f}, {0, 0, -1}, 100.0f));
}

TEST(MapBaker, FlatHighOnFlatLowGivesFlatNormalAndMidHeight)
{
    Result r = bake(quad(), quad(), {MapType::NormalTangent, MapType::Height, MapType::NormalObject}, small());
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    EXPECT_EQ(r.texelsCovered, r.texelsHit);
    const QRgb n = px(r, MapType::NormalTangent, 16, 16);
    EXPECT_NEAR(qRed(n), 128, 1); EXPECT_NEAR(qGreen(n), 128, 1); EXPECT_EQ(qBlue(n), 255);
    EXPECT_NEAR(qRed(px(r, MapType::Height, 16, 16)), 128, 2); // coplanar -> 0.5
    const QRgb o = px(r, MapType::NormalObject, 16, 16);
    EXPECT_EQ(qBlue(o), 255);
}

TEST(MapBaker, HighSurfaceAboveLowReadsAsRaised)
{
    Result r = bake(quad(0.0f), quad(0.05f), {MapType::Height}, small());
    ASSERT_TRUE(r.ok());
    EXPECT_GT(qRed(px(r, MapType::Height, 16, 16)), 150); // above 0.5
    Result lo = bake(quad(0.0f), quad(-0.05f), {MapType::Height}, small());
    EXPECT_LT(qRed(px(lo, MapType::Height, 16, 16)), 110);
}

TEST(MapBaker, TiltedHighPlaneTiltsTheTangentNormal)
{
    Mesh high = quad(0.0f);
    // Raise x=1 edge: the surface slopes, its normal leans toward -X.
    high.positions[1].z = 0.04f; high.positions[2].z = 0.04f;
    high.normals.assign(4, Vector3(-0.2f, 0.0f, 1.0f).normalisedCopy());
    Result r = bake(quad(), high, {MapType::NormalTangent}, small());
    ASSERT_TRUE(r.ok());
    const QRgb n = px(r, MapType::NormalTangent, 16, 16);
    EXPECT_LT(qRed(n), 120);   // -X lean -> red below 0.5
    EXPECT_NEAR(qGreen(n), 128, 3);
}

TEST(MapBaker, AoIsFullyLitOnOpenPlaneAndDarkerInAGroove)
{
    Result open = bake(quad(), quad(), {MapType::AO}, small());
    ASSERT_TRUE(open.ok());
    EXPECT_EQ(qRed(px(open, MapType::AO, 16, 16)), 255);

    // High mesh: the plane plus a roof 0.1 above it -> the plane is heavily occluded.
    Mesh high = quad(0.0f);
    Mesh roof = quad(0.1f);
    const uint32_t off = uint32_t(high.positions.size());
    for (auto& p : roof.positions) high.positions.push_back(p);
    for (auto& n : roof.normals) high.normals.push_back(-n);
    for (uint32_t i : roof.indices) high.indices.push_back(i + off);
    high.triMaterial = {0, 0, 1, 1};
    Result closed = bake(quad(), high, {MapType::AO}, small());
    ASSERT_TRUE(closed.ok());
    EXPECT_LT(qRed(px(closed, MapType::AO, 16, 16)), 80);
}

TEST(MapBaker, MaterialIdSeparatesTwoMaterials)
{
    Mesh high = quad();
    high.triMaterial = {0, 7};
    Result r = bake(quad(), high, {MapType::MaterialId}, small());
    ASSERT_TRUE(r.ok());
    EXPECT_NE(px(r, MapType::MaterialId, 26, 26), px(r, MapType::MaterialId, 6, 6));
}

TEST(MapBaker, PaddingDilatesPastTheIsland)
{
    Mesh low = quad();
    for (auto& u : low.uvs) u = u * 0.5f; // island fills only the lower-left quarter
    Options o = small();
    o.paddingPixels = 3;
    Result r = bake(low, quad(), {MapType::NormalTangent}, o);
    ASSERT_TRUE(r.ok());
    // Just outside the island (island spans y 16..31 in image rows) is filled; far away is not.
    EXPECT_EQ(qAlpha(px(r, MapType::NormalTangent, 17, 14)), 255);
    EXPECT_EQ(qAlpha(px(r, MapType::NormalTangent, 28, 2)), 0);
}

TEST(MapBaker, FlipGreenInvertsTheGreenChannel)
{
    Mesh high = quad();
    high.normals.assign(4, Vector3(0.0f, 0.5f, 1.0f).normalisedCopy());
    Options o = small();
    Result a = bake(quad(), high, {MapType::NormalTangent}, o);
    o.flipGreen = true;
    Result b = bake(quad(), high, {MapType::NormalTangent}, o);
    EXPECT_NEAR(qGreen(px(a, MapType::NormalTangent, 16, 16)) + qGreen(px(b, MapType::NormalTangent, 16, 16)), 255, 2);
}

TEST(MapBaker, RejectsBadInput)
{
    Options o = small();
    EXPECT_FALSE(bake(quad(0, false), quad(), {MapType::AO}, o).ok()); // no UVs
    EXPECT_FALSE(bake(quad(), Mesh{}, {MapType::AO}, o).ok());
    EXPECT_FALSE(bake(quad(), quad(), {}, o).ok());
    o.resolution = 2;
    EXPECT_FALSE(bake(quad(), quad(), {MapType::AO}, o).ok());
    Mesh bad = quad(); bad.indices[0] = 99;
    EXPECT_FALSE(bake(bad, quad(), {MapType::AO}, small()).ok());
}

#include "MapBakerCLI.h"

namespace {
int runCli(std::initializer_list<const char*> a)
{
    std::vector<char*> v;
    for (const char* s : a) v.push_back(const_cast<char*>(s));
    return MapBakerCLI::run(int(v.size()), v.data());
}
}

TEST(MapBakerCLI, ArgumentGates)
{
    EXPECT_EQ(runCli({"qtmesh", "bake"}), 2);
    EXPECT_EQ(runCli({"qtmesh", "bake", "--low", "a.fbx", "--high", "b.fbx", "--maps", "normal"}), 2); // no -o
    EXPECT_EQ(runCli({"qtmesh", "bake", "--low", "a.fbx", "--high", "b.fbx", "--maps", "bogus", "-o", "/tmp/x"}), 1);
    EXPECT_EQ(runCli({"qtmesh", "bake", "--list-maps"}), 0);
    EXPECT_EQ(runCli({"qtmesh", "bake", "--low", "a.fbx", "--high", "b.fbx", "--maps", "normal", "-o", "/tmp/x", "--format", "tga"}), 2);
    EXPECT_EQ(runCli({"qtmesh", "bake", "--scene", "s.glb", "--maps", "normal"}), 2); // no -o
}

TEST(MapBaker, KeepFloatReturnsUnquantisedMapsMatchingThe8BitImage)
{
    Options o = small();
    o.keepFloat = true;
    const Result r = bake(quad(0.0f), quad(0.05f), {MapType::Height, MapType::Position}, o);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    ASSERT_EQ(r.floatMaps.size(), 2u);
    const std::vector<float>& h = r.floatMaps.at(MapType::Height);
    ASSERT_EQ(h.size(), size_t(32) * 32 * 4);
    const size_t centre = (size_t(16) * 32 + 16) * 4;
    EXPECT_NEAR(h[centre] * 255.0f, float(qRed(px(r, MapType::Height, 16, 16))), 0.51f); // same value, just not rounded
    EXPECT_FLOAT_EQ(h[centre + 3], 1.0f);
    // keepFloat off -> nothing extra is kept
    EXPECT_TRUE(bake(quad(0.0f), quad(0.05f), {MapType::Height}, small()).floatMaps.empty());
}

TEST(MapBaker, PairsLowAndHighByName)
{
    const std::vector<QString> names = {"Rock_low", "Rock_high", "tree LP", "tree.HP.001", "Barrel_low", "Lamp_high",
                                        "Crate", "wall-low", "WALL-high", "Rock_low.001"};
    const NamePairing p = pairByName(names);
    ASSERT_EQ(p.groups.size(), 3u); // Rock, tree, wall
    EXPECT_EQ(p.groups[0].base, "Rock");
    EXPECT_EQ(p.groups[0].low.size(), 2u);   // Rock_low + Rock_low.001 form one group
    EXPECT_EQ(p.groups[0].high.size(), 1u);
    EXPECT_EQ(p.groups[1].base.toLower(), "tree");
    EXPECT_EQ(p.groups[2].base.toLower(), "wall");
    ASSERT_EQ(p.unpaired.size(), 2u);        // Barrel (no high), Lamp (no low); "Crate" has no marker at all
    EXPECT_TRUE(p.unpaired.join(',').contains("Barrel (no high)"));
    EXPECT_TRUE(p.unpaired.join(',').contains("Lamp (no low)"));
    EXPECT_TRUE(pairByName({"low", "high", "highway"}).groups.empty()); // a bare marker has no base name
}

TEST(MapBaker, AppendMeshRebasesIndicesAndKeepsMaterials)
{
    Mesh a = quad(0.0f), b = quad(1.0f);
    b.triMaterial = {3, 3};
    appendMesh(a, b);
    EXPECT_EQ(a.positions.size(), 8u);
    EXPECT_EQ(a.indices.size(), 12u);
    EXPECT_EQ(a.indices[6], 4u);
    EXPECT_EQ(a.triMaterial.size(), 4u);
    EXPECT_EQ(a.triMaterial[3], 3);
    EXPECT_EQ(a.uvs.size(), 8u);
    EXPECT_EQ(a.normals.size(), 8u);
    Mesh c = quad(2.0f);
    c.normals.clear(); // mixed normals -> face normals everywhere
    appendMesh(a, c);
    EXPECT_TRUE(a.normals.empty());
}

// ---- MikkTSpace tangent basis -------------------------------------------------

TEST(MapBaker, MikkTSpaceIsTheDefaultAndMatchesTheUvFrameOnAnAlignedQuad)
{
    Mesh high = quad(0.0f);
    high.normals.assign(4, Vector3(-0.2f, 0.3f, 1.0f).normalisedCopy());
    Options mk = small();
    Options uvo = small();
    uvo.tangents = TangentBasis::Uv;
    ASSERT_EQ(mk.tangents, TangentBasis::Mikk);
    Result a = bake(quad(), high, {MapType::NormalTangent}, mk);
    Result b = bake(quad(), high, {MapType::NormalTangent}, uvo);
    ASSERT_TRUE(a.ok());
    ASSERT_TRUE(b.ok());
    EXPECT_EQ(a.tangentsUsed, TangentBasis::Mikk);
    EXPECT_EQ(b.tangentsUsed, TangentBasis::Uv);
    const QRgb pa = px(a, MapType::NormalTangent, 16, 16), pb = px(b, MapType::NormalTangent, 16, 16);
    EXPECT_NEAR(qRed(pa), qRed(pb), 2);
    EXPECT_NEAR(qGreen(pa), qGreen(pb), 2);
    EXPECT_NEAR(qBlue(pa), qBlue(pb), 2);
    EXPECT_LT(qRed(pa), 120);   // leans toward -X
    EXPECT_GT(qGreen(pa), 136); // leans toward +Y (V up)
}

TEST(MapBaker, MikkTSpaceHandlesMirroredUvs)
{
    // U flipped: the tangent (dP/du) now points along -X and the handedness flips.
    // A world lean toward -X therefore reads as +tangent, a +Y lean is still +bitangent.
    Mesh low = quad();
    low.uvs = {{1, 0}, {0, 0}, {0, 1}, {1, 1}};
    Mesh high = quad(0.0f);
    high.normals.assign(4, Vector3(-0.3f, 0.3f, 1.0f).normalisedCopy());
    for (TangentBasis tb : {TangentBasis::Mikk, TangentBasis::Uv}) {
        Options o = small();
        o.tangents = tb;
        Result r = bake(low, high, {MapType::NormalTangent}, o);
        ASSERT_TRUE(r.ok());
        const QRgb n = px(r, MapType::NormalTangent, 16, 16);
        EXPECT_GT(qRed(n), 136) << int(tb);
        EXPECT_GT(qGreen(n), 136) << int(tb);
    }
}

TEST(MapBaker, MikkTSpaceFrameIsOrthonormalOnACurvedLowMesh)
{
    // Two triangles folded along the diagonal with smooth normals: a decoded flat high plane must
    // never produce a non-unit or NaN texel.
    Mesh low = quad();
    low.positions[2].z = 0.2f;
    low.normals = {{0, 0, 1}, {0.1f, 0, 1}, {0.2f, 0.2f, 1}, {0, 0.1f, 1}};
    for (auto& n : low.normals) n.normalise();
    Result r = bake(low, quad(0.0f), {MapType::NormalTangent}, small());
    ASSERT_TRUE(r.ok());
    EXPECT_EQ(r.tangentsUsed, TangentBasis::Mikk);
    const QRgb n = px(r, MapType::NormalTangent, 16, 16);
    const float x = qRed(n) / 127.5f - 1, y = qGreen(n) / 127.5f - 1, z = qBlue(n) / 127.5f - 1;
    EXPECT_NEAR(x * x + y * y + z * z, 1.0f, 0.05f);
}
