#include "RenderCore/Denoise.h"
#include <gtest/gtest.h>
#include <cmath>
#include <random>

using namespace RenderCore;

namespace {
// Two flat surfaces side by side (left id 0 lit at 0.2, right id 1 lit at 0.8)
// with uniform white noise of the given amplitude on every sample.
std::vector<DenoisePixel> twoSurfaces(int w, int h, float noise, unsigned seed=7)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> jitter(-noise, noise);
    std::vector<DenoisePixel> px(size_t(w)*h);
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        auto &p=px[size_t(y)*w+x];
        const bool right=x>=w/2;
        const float base=right ? .8f : .2f;
        for (int k=0;k<3;++k) { p.color[k]=base+jitter(rng); p.albedo[k]=1; }
        p.normal[2]=1;
        p.distance=5;
        p.surface=right ? 1 : 0;
    }
    return px;
}

// RMS error against the noise-free value over one surface, skipping a border.
float rmsError(const std::vector<DenoisePixel> &px, int w, int h, bool right)
{
    double sum=0; int n=0;
    for (int y=4;y<h-4;++y) for (int x=4;x<w-4;++x) {
        if ((x>=w/2)!=right) continue;
        const float truth=right ? .8f : .2f;
        for (int k=0;k<3;++k) { const double d=px[size_t(y)*w+x].color[k]-truth; sum+=d*d; ++n; }
    }
    return float(std::sqrt(sum/n));
}
}

TEST(RenderCoreDenoise, ParsesMethodIdsAndRejectsUnknownOnes)
{
    DenoiseMethod m;
    ASSERT_TRUE(parseDenoiseMethod("off",m)); EXPECT_EQ(m,DenoiseMethod::Off);
    ASSERT_TRUE(parseDenoiseMethod("filter",m)); EXPECT_EQ(m,DenoiseMethod::Bilateral);
    ASSERT_TRUE(parseDenoiseMethod("atrous",m)); EXPECT_EQ(m,DenoiseMethod::Atrous);
    ASSERT_TRUE(parseDenoiseMethod("oidn",m)); EXPECT_EQ(m,DenoiseMethod::Oidn);
    ASSERT_TRUE(parseDenoiseMethod("auto",m));
    EXPECT_EQ(m,oidnAvailable() ? DenoiseMethod::Oidn : DenoiseMethod::Atrous);
    EXPECT_FALSE(parseDenoiseMethod("svgf",m));
    for (auto method:{DenoiseMethod::Off,DenoiseMethod::Bilateral,DenoiseMethod::Atrous,DenoiseMethod::Oidn}) {
        DenoiseMethod back;
        ASSERT_TRUE(parseDenoiseMethod(denoiseMethodId(method),back));
        EXPECT_EQ(back,method);
    }
}

TEST(RenderCoreDenoise, OffLeavesSamplesUntouched)
{
    auto px=twoSurfaces(32,16,.1f);
    const auto before=px;
    ASSERT_TRUE(denoise(px,32,16,DenoiseMethod::Off,{},{}));
    for (size_t i=0;i<px.size();++i) EXPECT_EQ(px[i].color[0],before[i].color[0]);
}

TEST(RenderCoreDenoise, AtrousRemovesMoreNoiseThanTheBilateralFilter)
{
    const int w=64,h=32;
    auto noisy=twoSurfaces(w,h,.15f);
    auto bil=noisy, atr=noisy;
    ASSERT_TRUE(denoise(bil,w,h,DenoiseMethod::Bilateral,{},{}));
    ASSERT_TRUE(denoise(atr,w,h,DenoiseMethod::Atrous,{},{}));
    for (bool right:{false,true}) {
        const float raw=rmsError(noisy,w,h,right), b=rmsError(bil,w,h,right), a=rmsError(atr,w,h,right);
        EXPECT_LT(b,raw);
        EXPECT_LT(a,b*.6f) << "a-trous " << a << " vs bilateral " << b << " (raw " << raw << ")";
    }
}

TEST(RenderCoreDenoise, AtrousNeverBlendsAcrossSurfaces)
{
    const int w=64,h=16;
    auto px=twoSurfaces(w,h,0.f);
    ASSERT_TRUE(denoise(px,w,h,DenoiseMethod::Atrous,{},{}));
    for (int y=0;y<h;++y) {
        EXPECT_NEAR(px[size_t(y)*w+w/2-1].color[0],.2f,1e-5f);
        EXPECT_NEAR(px[size_t(y)*w+w/2].color[0],.8f,1e-5f);
    }
}

TEST(RenderCoreDenoise, AtrousKeepsAlbedoDetailWhileSmoothingLight)
{
    // One surface, constant light 0.5, checkerboard albedo 0.2/0.9, noisy lighting.
    const int w=48,h=48;
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> jitter(-.12f,.12f);
    std::vector<DenoisePixel> px(size_t(w)*h);
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        auto &p=px[size_t(y)*w+x];
        const float a=((x/4+y/4)%2) ? .9f : .2f;
        for (int k=0;k<3;++k) { p.albedo[k]=a; p.color[k]=a*(.5f+jitter(rng)); }
        p.normal[2]=1; p.distance=3; p.surface=0;
    }
    ASSERT_TRUE(denoise(px,w,h,DenoiseMethod::Atrous,{},{}));
    double err=0; int n=0;
    for (int y=4;y<h-4;++y) for (int x=4;x<w-4;++x) {
        const float a=((x/4+y/4)%2) ? .9f : .2f;
        err+=std::abs(px[size_t(y)*w+x].color[0]-a*.5f); ++n;
    }
    EXPECT_LT(err/n,.02) << "the checkerboard should come back sharp";
}

TEST(RenderCoreDenoise, DeterministicRaysAndMissesStaySharp)
{
    const int w=16,h=16;
    auto px=twoSurfaces(w,h,.2f);
    px[5*w+3].filter=false;
    px[6*w+3].surface=-1;
    const float keep=px[5*w+3].color[0], miss=px[6*w+3].color[0];
    for (auto m:{DenoiseMethod::Bilateral,DenoiseMethod::Atrous}) {
        auto copy=px;
        ASSERT_TRUE(denoise(copy,w,h,m,{},{}));
        EXPECT_FLOAT_EQ(copy[5*w+3].color[0],keep);
        EXPECT_FLOAT_EQ(copy[6*w+3].color[0],miss);
    }
}

TEST(RenderCoreDenoise, OidnRequestReportsWhatRan)
{
    auto px=twoSurfaces(32,16,.1f);
    DenoiseReport report;
    ASSERT_TRUE(denoise(px,32,16,DenoiseMethod::Oidn,{},{},&report));
    if (oidnAvailable()) {
        EXPECT_EQ(report.used,DenoiseMethod::Oidn);
        EXPECT_LT(rmsError(px,32,16,true),.1f);
    } else {
        EXPECT_EQ(report.used,DenoiseMethod::Atrous);
        EXPECT_NE(report.note.find("not compiled"),std::string::npos);
    }
}

TEST(RenderCoreDenoise, CancellationStopsTheFilter)
{
    auto px=twoSurfaces(64,64,.1f);
    EXPECT_FALSE(denoise(px,64,64,DenoiseMethod::Atrous,{},[] { return true; }));
    EXPECT_FALSE(denoise(px,64,64,DenoiseMethod::Bilateral,{},[] { return true; }));
}
