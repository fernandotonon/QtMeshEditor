#include <gtest/gtest.h>

#include "MhcloFit.h"

using namespace CharacterGen;

namespace {
const char* kMhclo = R"(# comment
name test
obj_file test.obj
x_scale 0 1 2.0
y_scale 0 2 4.0
z_scale 0 3 1.0
material test.mhmat
verts 0
1
0 1 2 0.5 0.25 0.25 1.0 0.0 0.0
delete_verts
3 - 4 7
)";
}

TEST(Mhclo, ParsesBindingsScalesAndDeleteRanges)
{
    Mhclo::Asset a;
    QString err;
    ASSERT_TRUE(Mhclo::parse(kMhclo, a, &err)) << err.toStdString();
    EXPECT_EQ(a.name, "test");
    EXPECT_EQ(a.objFile, "test.obj");
    ASSERT_EQ(a.verts.size(), 2u);
    EXPECT_EQ(a.verts[0].count, 1);
    EXPECT_EQ(a.verts[0].v[0], 1);
    EXPECT_EQ(a.verts[1].count, 3);
    EXPECT_FLOAT_EQ(a.verts[1].w[0], 0.5f);
    EXPECT_FLOAT_EQ(a.verts[1].offset[0], 1.0f);
    EXPECT_FLOAT_EQ(a.scaleDen[0], 2.0f);
    EXPECT_EQ(a.deleteVerts, (std::vector<int32_t>{3, 4, 7}));
}

TEST(Mhclo, KeepsReadingBindingsAfterAKeyLineInsideTheVertsBlock)
{
    Mhclo::Asset a;
    ASSERT_TRUE(Mhclo::parse("verts 0\nmaterial x.mhmat\n1\n2\n", a));
    EXPECT_EQ(a.verts.size(), 2u);
    EXPECT_EQ(a.material, "x.mhmat");
}

TEST(Mhclo, RejectsAMalformedFile)
{
    Mhclo::Asset a;
    QString err;
    EXPECT_FALSE(Mhclo::parse("name x\n", a, &err));                       // no verts block
    EXPECT_FALSE(Mhclo::parse("verts 0\n1 2 3\n", a, &err));               // a binding with 3 numbers
    EXPECT_FALSE(Mhclo::parse("x_scale 0 1 0\nverts 0\n1\n", a, &err));    // a zero denominator
}

TEST(Mhclo, FitScalesTheOffsetsByTheShapedBody)
{
    Mhclo::Asset a;
    ASSERT_TRUE(Mhclo::parse(kMhclo, a));
    // base vertices 0..3: the x scale uses |x0 - x1| / 2, y uses |y0 - y2| / 4, z uses |z0 - z3| / 1
    const std::vector<float> shaped = {0, 0, 0,  4, 0, 0,  0, 8, 0,  0, 0, 3};
    const std::vector<float> out = Mhclo::fit(a, shaped);
    ASSERT_EQ(out.size(), 6u);
    EXPECT_FLOAT_EQ(out[0], 4.0f); EXPECT_FLOAT_EQ(out[1], 0.0f); EXPECT_FLOAT_EQ(out[2], 0.0f);   // bound to vertex 1
    // weights 0.5 v0 + 0.25 v1 + 0.25 v2 = (1, 2, 0), plus offset (1,0,0) * scale_x (4/2 = 2)
    EXPECT_FLOAT_EQ(out[3], 3.0f); EXPECT_FLOAT_EQ(out[4], 2.0f); EXPECT_FLOAT_EQ(out[5], 0.0f);
    EXPECT_TRUE(Mhclo::fit(a, {0, 0, 0}).empty());   // bindings outside the mesh
}

TEST(Mhclo, DeltasFollowTheBindingWeights)
{
    Mhclo::Asset a;
    ASSERT_TRUE(Mhclo::parse(kMhclo, a));
    const std::vector<float> d = {1, 0, 0,  0, 2, 0,  0, 0, 4,  0, 0, 0};
    const std::vector<float> out = Mhclo::fitDelta(a, d);
    ASSERT_EQ(out.size(), 6u);
    EXPECT_FLOAT_EQ(out[1], 2.0f);                                  // single binding to vertex 1
    EXPECT_FLOAT_EQ(out[3], 0.5f);                                  // 0.5 * 1
    EXPECT_FLOAT_EQ(out[4], 0.5f);                                  // 0.25 * 2
    EXPECT_FLOAT_EQ(out[5], 1.0f);                                  // 0.25 * 4
}

TEST(Mhclo, ReadsAnObjWithNgonsAndOptionalUvs)
{
    Mhclo::ObjMesh o;
    QString err;
    ASSERT_TRUE(Mhclo::parseObj("v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nf 1/1 2/2 3/3 4/4\nf 1 2 3\n", o, &err)) << err.toStdString();
    EXPECT_EQ(o.faceSize, (std::vector<int32_t>{4, 3}));
    EXPECT_EQ(o.faceVertex.size(), 7u);
    EXPECT_EQ(o.faceUv[4], -1);   // no uv on the triangle
    EXPECT_FALSE(Mhclo::parseObj("v 0 0 0\nf 1 2 3\n", o, &err));   // vertex out of range
}
