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

float alignment(const DenoisePixel &a, const DenoisePixel &b)
{
    return std::max(0.f,a.normal[0]*b.normal[0]+a.normal[1]*b.normal[1]+a.normal[2]*b.normal[2]);
}

// Same weights as the joint bilateral filter the tracer always used, so
// "filter" keeps existing renders bit-identical.
void bilateralPixel(const std::vector<DenoisePixel> &src, int w, int h, int x, int y, float out[3])
{
    const auto &a=src[size_t(y)*w+x];
    const int radius=a.filter ? 2 : 0;
    float total[3]={0,0,0}, weight=0;
    for (int j=std::max(0,y-radius);j<=std::min(h-1,y+radius);++j)
        for (int i=std::max(0,x-radius);i<=std::min(w-1,x+radius);++i) {
            const auto &b=src[size_t(j)*w+i];
            if (a.surface!=b.surface || std::abs(a.distance-b.distance)>a.distance*.025f) continue;
            const float wgt=std::pow(alignment(a,b),16.f)/(1+.35f*((x-i)*(x-i)+(y-j)*(y-j)));
            weight+=wgt;
            for (int k=0;k<3;++k) total[k]+=b.color[k]*wgt;
        }
    for (int k=0;k<3;++k) out[k]=total[k]/std::max(.001f,weight);
}

bool bilateral(std::vector<DenoisePixel> &px, int w, int h, const std::function<bool()> &cancelled)
{
    const std::vector<DenoisePixel> src=px;
    for (int y=0;y<h;++y) {
        if (stop(cancelled,y)) return false;
        for (int x=0;x<w;++x)
            if (src[size_t(y)*w+x].surface>=0) bilateralPixel(src,w,h,x,y,px[size_t(y)*w+x].color);
    }
    return true;
}

// State of the a-trous filter: lighting with the albedo divided out, and the
// per-pixel luminance variance that scales its edge stop.
struct Atrous {
    const std::vector<DenoisePixel> &px;
    int w, h;
    const DenoiseOptions &o;
    std::vector<float> light, next, variance, nextVariance;

    float albedo(size_t i, int k) const
    {
        const float a=px[i].albedo[k];
        return a>.02f ? a : 1.f;  // unknown / near-black albedo: filter radiance directly
    }

    // Local luminance variance over a 3x3 window of the same surface.
    float localVariance(int x, int y) const
    {
        const size_t c=size_t(y)*w+x;
        float sum=0, sum2=0;
        int count=0;
        for (int j=std::max(0,y-1);j<=std::min(h-1,y+1);++j)
            for (int i=std::max(0,x-1);i<=std::min(w-1,x+1);++i) {
                const size_t q=size_t(j)*w+i;
                if (px[q].surface!=px[c].surface) continue;
                const float l=luminance(&light[3*q]);
                sum+=l; sum2+=l*l; ++count;
            }
        const float mean=sum/count;
        return std::max(0.f,sum2/count-mean*mean);
    }

    // One pixel of one pass with hole spacing `step`.
    void filterPixel(int x, int y, int step)
    {
        static const float kernel[3]={3.f/8.f,1.f/4.f,1.f/16.f};  // B3 spline, symmetric
        const size_t c=size_t(y)*w+x;
        const auto &a=px[c];
        const float lc=luminance(&light[3*c]);
        const float spread=o.colorSigma*std::sqrt(variance[c])+1e-4f;
        float total[3]={0,0,0}, weight=0, varTotal=0;
        for (int dy=-2;dy<=2;++dy) for (int dx=-2;dx<=2;++dx) {
            const int qx=x+dx*step, qy=y+dy*step;
            if (qx<0 || qy<0 || qx>=w || qy>=h) continue;
            const size_t q=size_t(qy)*w+qx;
            const auto &b=px[q];
            if (b.surface!=a.surface || std::abs(a.distance-b.distance)>a.distance*o.depthSigma*step) continue;
            const float wl=std::exp(-std::abs(luminance(&light[3*q])-lc)/spread);
            const float wgt=kernel[std::abs(dx)]*kernel[std::abs(dy)]*std::pow(alignment(a,b),o.normalPower)*wl;
            weight+=wgt;
            varTotal+=wgt*wgt*variance[q];
            for (int k=0;k<3;++k) total[k]+=light[3*q+k]*wgt;
        }
        if (weight<=0) {
            for (int k=0;k<3;++k) next[3*c+k]=light[3*c+k];
            return;
        }
        for (int k=0;k<3;++k) next[3*c+k]=total[k]/weight;
        nextVariance[c]=varTotal/(weight*weight);
    }

    bool pass(int step, const std::function<bool()> &cancelled)
    {
        nextVariance=variance;
        for (int y=0;y<h;++y) {
            if (stop(cancelled,y)) return false;
            for (int x=0;x<w;++x) {
                const size_t c=size_t(y)*w+x;
                if (px[c].surface>=0 && px[c].filter) filterPixel(x,y,step);
                else for (int k=0;k<3;++k) next[3*c+k]=light[3*c+k];
            }
        }
        light.swap(next);
        variance.swap(nextVariance);
        return true;
    }
};

// Edge-avoiding a-trous wavelet filter (Dammertz et al. 2010) with the
// luminance edge stop scaled by a local variance estimate (as in SVGF, without
// the temporal part). Lighting is filtered with the albedo divided out, then
// re-multiplied, so texture detail survives heavy filtering.
bool atrous(std::vector<DenoisePixel> &px, int w, int h, const DenoiseOptions &o,
            const std::function<bool()> &cancelled)
{
    const size_t n=size_t(w)*h;
    Atrous f{px,w,h,o,std::vector<float>(3*n),std::vector<float>(3*n),std::vector<float>(n,0.f),{}};
    for (size_t i=0;i<n;++i)
        for (int k=0;k<3;++k) f.light[3*i+k]=px[i].color[k]/f.albedo(i,k);
    for (int y=0;y<h;++y) {
        if (stop(cancelled,y)) return false;
        for (int x=0;x<w;++x)
            if (px[size_t(y)*w+x].surface>=0) f.variance[size_t(y)*w+x]=f.localVariance(x,y);
    }
    for (int p=0;p<std::max(1,o.iterations);++p)
        if (!f.pass(1<<p,cancelled)) return false;
    for (size_t i=0;i<n;++i)
        if (px[i].surface>=0)
            for (int k=0;k<3;++k) px[i].color[k]=f.light[3*i+k]*f.albedo(i,k);
    return true;
}

#ifdef QTMESH_OIDN
// Returns false with an empty error when cancelled, false with a message on failure.
bool oidnFilter(std::vector<DenoisePixel> &px, int w, int h, const std::function<bool()> &cancelled,
                std::string &error)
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
    // OIDN polls this between tiles; returning false aborts the filter.
    filter.setProgressMonitorFunction([](void *user,double) {
        const auto *c=static_cast<const std::function<bool()> *>(user);
        return !(*c && (*c)());
    },const_cast<std::function<bool()> *>(&cancelled));
    filter.commit();
    if (cancelled && cancelled()) return false;
    filter.execute();
    if (cancelled && cancelled()) return false;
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
        if (oidnFilter(pixels,width,height,cancelled,error)) { r.used=DenoiseMethod::Oidn; return true; }
        if (error.empty() && cancelled && cancelled()) return false;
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
