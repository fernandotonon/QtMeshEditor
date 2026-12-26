#include "Denoise.h"
#include <algorithm>
#include <cmath>
#ifdef QTMESH_OIDN
#include <OpenImageDenoise/oidn.hpp>
#endif

namespace RenderCore {
namespace {
float luminance(const float c[3]) { return .2126f*c[0]+.7152f*c[1]+.0722f*c[2]; }

bool stop(const std::function<bool()> &cancelled, int row)
{
    return row%16==0 && cancelled && cancelled();
}

// Same weights as the joint bilateral filter the tracer always used, so
// "filter" keeps existing renders bit-identical.
bool bilateral(std::vector<DenoisePixel> &px, int w, int h, const std::function<bool()> &cancelled)
{
    std::vector<DenoisePixel> src=px;
    for (int y=0;y<h;++y) {
        if (stop(cancelled,y)) return false;
        for (int x=0;x<w;++x) {
            const auto &a=src[size_t(y)*w+x];
            if (a.surface<0) continue;
            const int radius=a.filter ? 2 : 0;
            float total[3]={0,0,0}, weight=0;
            for (int j=std::max(0,y-radius);j<=std::min(h-1,y+radius);++j)
                for (int i=std::max(0,x-radius);i<=std::min(w-1,x+radius);++i) {
                    const auto &b=src[size_t(j)*w+i];
                    if (a.surface!=b.surface || std::abs(a.distance-b.distance)>a.distance*.025f) continue;
                    const float align=std::max(0.f,a.normal[0]*b.normal[0]+a.normal[1]*b.normal[1]+a.normal[2]*b.normal[2]);
                    const float wgt=std::pow(align,16.f)/(1+.35f*((x-i)*(x-i)+(y-j)*(y-j)));
                    weight+=wgt;
                    for (int k=0;k<3;++k) total[k]+=b.color[k]*wgt;
                }
            for (int k=0;k<3;++k) px[size_t(y)*w+x].color[k]=total[k]/std::max(.001f,weight);
        }
    }
    return true;
}

// Edge-avoiding a-trous wavelet filter (Dammertz et al. 2010) with the
// luminance edge stop scaled by a local variance estimate (as in SVGF, without
// the temporal part). Lighting is filtered with the albedo divided out, then
// re-multiplied, so texture detail survives heavy filtering.
bool atrous(std::vector<DenoisePixel> &px, int w, int h, const DenoiseOptions &o,
            const std::function<bool()> &cancelled)
{
    const size_t n=size_t(w)*h;
    std::vector<float> light(3*n), next(3*n), variance(n,0.f);
    auto albedoOf=[&](size_t i,int k) {
        const float a=px[i].albedo[k];
        return a>.02f ? a : 1.f;  // unknown / near-black albedo: filter radiance directly
    };
    for (size_t i=0;i<n;++i)
        for (int k=0;k<3;++k) light[3*i+k]=px[i].color[k]/albedoOf(i,k);
    // Local luminance variance over a 3x3 window of the same surface.
    for (int y=0;y<h;++y) {
        if (stop(cancelled,y)) return false;
        for (int x=0;x<w;++x) {
            const size_t c=size_t(y)*w+x;
            if (px[c].surface<0) continue;
            float sum=0,sum2=0; int count=0;
            for (int j=std::max(0,y-1);j<=std::min(h-1,y+1);++j)
                for (int i=std::max(0,x-1);i<=std::min(w-1,x+1);++i) {
                    const size_t q=size_t(j)*w+i;
                    if (px[q].surface!=px[c].surface) continue;
                    const float l=luminance(&light[3*q]);
                    sum+=l; sum2+=l*l; ++count;
                }
            const float mean=sum/count;
            variance[c]=std::max(0.f,sum2/count-mean*mean);
        }
    }
    static const float kernel[3]={3.f/8.f,1.f/4.f,1.f/16.f};  // B3 spline, symmetric
    for (int pass=0;pass<std::max(1,o.iterations);++pass) {
        const int step=1<<pass;
        std::vector<float> nextVariance(variance);
        for (int y=0;y<h;++y) {
            if (stop(cancelled,y)) return false;
            for (int x=0;x<w;++x) {
                const size_t c=size_t(y)*w+x;
                const auto &a=px[c];
                if (a.surface<0 || !a.filter) {
                    for (int k=0;k<3;++k) next[3*c+k]=light[3*c+k];
                    continue;
                }
                const float lc=luminance(&light[3*c]);
                const float spread=o.colorSigma*std::sqrt(variance[c])+1e-4f;
                float total[3]={0,0,0}, weight=0, varTotal=0;
                for (int dy=-2;dy<=2;++dy) for (int dx=-2;dx<=2;++dx) {
                    const int qx=x+dx*step, qy=y+dy*step;
                    if (qx<0 || qy<0 || qx>=w || qy>=h) continue;
                    const size_t q=size_t(qy)*w+qx;
                    const auto &b=px[q];
                    if (b.surface!=a.surface) continue;
                    if (std::abs(a.distance-b.distance)>a.distance*o.depthSigma*step) continue;
                    const float align=std::max(0.f,a.normal[0]*b.normal[0]+a.normal[1]*b.normal[1]+a.normal[2]*b.normal[2]);
                    const float wn=std::pow(align,o.normalPower);
                    const float wl=std::exp(-std::abs(luminance(&light[3*q])-lc)/spread);
                    const float wgt=kernel[std::abs(dx)]*kernel[std::abs(dy)]*wn*wl;
                    weight+=wgt;
                    varTotal+=wgt*wgt*variance[q];
                    for (int k=0;k<3;++k) total[k]+=light[3*q+k]*wgt;
                }
                if (weight<=0) {
                    for (int k=0;k<3;++k) next[3*c+k]=light[3*c+k];
                    continue;
                }
                for (int k=0;k<3;++k) next[3*c+k]=total[k]/weight;
                nextVariance[c]=varTotal/(weight*weight);
            }
        }
        light.swap(next);
        variance.swap(nextVariance);
    }
    for (size_t i=0;i<n;++i)
        if (px[i].surface>=0)
            for (int k=0;k<3;++k) px[i].color[k]=light[3*i+k]*albedoOf(i,k);
    return true;
}

#ifdef QTMESH_OIDN
bool oidnFilter(std::vector<DenoisePixel> &px, int w, int h, std::string &error)
{
    const size_t n=size_t(w)*h;
    std::vector<float> color(3*n), albedo(3*n), normal(3*n), output(3*n);
    for (size_t i=0;i<n;++i)
        for (int k=0;k<3;++k) {
            color[3*i+k]=px[i].color[k];
            albedo[3*i+k]=px[i].surface>=0 ? px[i].albedo[k] : 0.f;
            normal[3*i+k]=px[i].surface>=0 ? px[i].normal[k] : 0.f;
        }
    oidn::DeviceRef device=oidn::newDevice();
    device.commit();
    oidn::FilterRef filter=device.newFilter("RT");
    filter.setImage("color",color.data(),oidn::Format::Float3,w,h);
    filter.setImage("albedo",albedo.data(),oidn::Format::Float3,w,h);
    filter.setImage("normal",normal.data(),oidn::Format::Float3,w,h);
    filter.setImage("output",output.data(),oidn::Format::Float3,w,h);
    filter.set("hdr",true);
    filter.commit();
    filter.execute();
    const char *message=nullptr;
    if (device.getError(message)!=oidn::Error::None) {
        error=message ? message : "Open Image Denoise failed";
        return false;
    }
    for (size_t i=0;i<n;++i)
        if (px[i].surface>=0 && px[i].filter)  // deterministic mirror rays stay as traced
            for (int k=0;k<3;++k) px[i].color[k]=output[3*i+k];
    return true;
}
#endif
}

bool parseDenoiseMethod(const std::string &id, DenoiseMethod &out)
{
    if (id=="off") out=DenoiseMethod::Off;
    else if (id=="filter" || id=="bilateral") out=DenoiseMethod::Bilateral;
    else if (id=="atrous") out=DenoiseMethod::Atrous;
    else if (id=="oidn") out=DenoiseMethod::Oidn;
    else if (id=="auto") out=oidnAvailable() ? DenoiseMethod::Oidn : DenoiseMethod::Atrous;
    else return false;
    return true;
}

const char *denoiseMethodId(DenoiseMethod m)
{
    switch (m) {
    case DenoiseMethod::Off: return "off";
    case DenoiseMethod::Bilateral: return "filter";
    case DenoiseMethod::Atrous: return "atrous";
    case DenoiseMethod::Oidn: return "oidn";
    }
    return "off";
}

bool oidnAvailable()
{
#ifdef QTMESH_OIDN
    return true;
#else
    return false;
#endif
}

bool denoise(std::vector<DenoisePixel> &pixels, int width, int height, DenoiseMethod method,
             const DenoiseOptions &options, const std::function<bool()> &cancelled, DenoiseReport *report)
{
    DenoiseReport local;
    auto &r=report ? *report : local;
    r={};
    if (width<=0 || height<=0 || pixels.size()!=size_t(width)*height) return true;
    if (method==DenoiseMethod::Oidn) {
#ifdef QTMESH_OIDN
        std::string error;
        if (oidnFilter(pixels,width,height,error)) { r.used=DenoiseMethod::Oidn; return true; }
        r.note="Open Image Denoise failed ("+error+"); used the a-trous filter";
#else
        r.note="Open Image Denoise is not compiled into this build; used the a-trous filter";
#endif
        method=DenoiseMethod::Atrous;
    }
    r.used=method;
    switch (method) {
    case DenoiseMethod::Off: return true;
    case DenoiseMethod::Bilateral: return bilateral(pixels,width,height,cancelled);
    case DenoiseMethod::Atrous: return atrous(pixels,width,height,options,cancelled);
    case DenoiseMethod::Oidn: break;
    }
    return true;
}
}
