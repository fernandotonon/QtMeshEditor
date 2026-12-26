#include "RenderCore/Volume.h"
#include "Cinematic.h"
#include <QJsonArray>
#include <QJsonObject>
#include <gtest/gtest.h>

using RenderCore::VolumeGrid;

namespace {
VolumeGrid ramp()
{
    // 2x2x2 grid over [0,2]^3: value = x corner (0 or 1).
    VolumeGrid g;
    for (int a=0;a<3;++a) { g.min[a]=0; g.max[a]=2; }
    g.nx=g.ny=g.nz=2;
    g.scale=3;
    g.values={0,1,0,1,0,1,0,1};
    g.peak=1;
    return g;
}
}

TEST(RenderCoreVolume, TrilinearDensityInsideAndZeroOutside)
{
    const auto g=ramp();
    EXPECT_FLOAT_EQ(g.density(0,1,1),0.f);
    EXPECT_FLOAT_EQ(g.density(2,1,1),3.f);
    EXPECT_FLOAT_EQ(g.density(1,.3f,1.7f),1.5f);
    EXPECT_FLOAT_EQ(g.density(-.01f,1,1),0.f);
    EXPECT_FLOAT_EQ(g.density(1,2.01f,1),0.f);
    EXPECT_FLOAT_EQ(g.majorant(),3.f);
}

TEST(RenderCoreVolume, ClipReturnsTheSegmentInsideTheBox)
{
    const auto g=ramp();
    const float o[3]={-1,1,1}, d[3]={1,0,0};
    float t0=0,t1=100;
    ASSERT_TRUE(g.clip(o,d,t0,t1));
    EXPECT_FLOAT_EQ(t0,1.f);
    EXPECT_FLOAT_EQ(t1,3.f);
    const float miss[3]={-1,5,1};
    float a=0,b=100;
    EXPECT_FALSE(g.clip(miss,d,a,b));
    float c=0,e=.5f;  // segment ends before the box
    EXPECT_FALSE(g.clip(o,d,c,e));
}

TEST(RenderCoreVolume, PackMatchesTheKernelLayout)
{
    const auto g=ramp();
    std::vector<RenderCore::Float4> packed;
    g.pack(packed);
    ASSERT_EQ(packed.size(),5u);  // 3 header + 8 values / 4
    EXPECT_FLOAT_EQ(packed[0].w,3.f);
    EXPECT_FLOAT_EQ(packed[1].x,2.f);
    EXPECT_FLOAT_EQ(packed[1].w,3.f);
    EXPECT_FLOAT_EQ(packed[2].x,2.f);
    EXPECT_FLOAT_EQ(packed[3].y,1.f);
    EXPECT_FLOAT_EQ(packed[4].w,1.f);
    VolumeGrid empty;
    empty.pack(packed);
    ASSERT_EQ(packed.size(),3u);
    EXPECT_FLOAT_EQ(packed[0].w,0.f) << "an empty grid must read as 'no grid' in the kernel";
}

TEST(RenderCoreVolume, NoiseIsDeterministicBoundedAndFadesAtTheBox)
{
    VolumeGrid a, b;
    for (auto *g:{&a,&b}) {
        for (int k=0;k<3;++k) { g->min[k]=-1; g->max[k]=1; }
        g->nx=g->ny=g->nz=24;
        g->scale=1;
    }
    RenderCore::VolumeNoise noise;
    noise.coverage=.2f;
    RenderCore::fillNoise(a,noise);
    RenderCore::fillNoise(b,noise);
    ASSERT_EQ(a.values,b.values);
    ASSERT_GT(a.peak,0.f);
    for (float v:a.values) { EXPECT_GE(v,0.f); EXPECT_LE(v,1.f); }
    EXPECT_FLOAT_EQ(a.values.front(),0.f) << "fadeEdges zeroes the box corners";
    noise.seed=2;
    RenderCore::fillNoise(b,noise);
    EXPECT_NE(a.values,b.values);
}

TEST(RenderCoreVolume, SceneTraceVolumeIsValidatedAndBuilt)
{
    const QJsonObject good{{"min",QJsonArray{-1,0,-1}},{"max",QJsonArray{1,2,1}},{"resolution",16},
                           {"density",2},{"coverage",.3},{"seed",4}};
    EXPECT_TRUE(Cinematic::parseTraceVolume(good,nullptr).isEmpty());
    VolumeGrid grid;
    ASSERT_TRUE(Cinematic::parseTraceVolume(good,&grid).isEmpty());
    EXPECT_EQ(grid.nx,16);
    EXPECT_FLOAT_EQ(grid.scale,2.f);
    EXPECT_FALSE(grid.empty());
    EXPECT_TRUE(Cinematic::parseTraceVolume(QJsonValue(QJsonValue::Undefined),nullptr).isEmpty()) << "absent = no grid";
    EXPECT_FALSE(Cinematic::parseTraceVolume(QJsonValue(),nullptr).isEmpty()) << "null is not a grid";
    for (const auto &bad:{QJsonObject{{"min",QJsonArray{0,0,0}},{"max",QJsonArray{0,1,1}}},
                          QJsonObject{{"min",QJsonArray{0,0,0}},{"max",QJsonArray{1,1,1}},{"resolution",500}},
                          QJsonObject{{"min",QJsonArray{0,0,0}},{"max",QJsonArray{1,1,1}},{"density",-1}},
                          QJsonObject{{"min",QJsonArray{0,0,0}},{"max",QJsonArray{1,1,1}},{"shape","cloud"}},
                          QJsonObject{{"min",QJsonArray{0,0}},{"max",QJsonArray{1,1,1}}}})
        EXPECT_FALSE(Cinematic::parseTraceVolume(bad,nullptr).isEmpty());
    const auto look=[](QJsonObject l) { return QJsonObject{{"version",1},{"look",l}}; };
    // The look passes; the bare test scene then fails later, on its missing objects.
    const auto accepted=Cinematic::validate(look({{"traceScatterSteps",8},{"traceVolumeBounces",3},{"traceVolume",good}}),{},false);
    EXPECT_FALSE(accepted.contains("Invalid") || accepted.contains("Unknown")) << accepted.toStdString();
    EXPECT_FALSE(Cinematic::validate(look({{"traceScatterSteps",0}}),{},false).isEmpty());
    EXPECT_FALSE(Cinematic::validate(look({{"traceVolumeBounces",9}}),{},false).isEmpty());
    EXPECT_FALSE(Cinematic::validate(look({{"traceVolume",QJsonObject{{"min",QJsonArray{0,0,0}}}}}),{},false).isEmpty());
}
