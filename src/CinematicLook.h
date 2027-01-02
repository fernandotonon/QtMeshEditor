#pragma once
#include "HDR/HdrTonemap.h"
#include <QImage>
#include <QJsonObject>
#include <array>
#include <vector>

namespace Cinematic {
// All depth samples are positive eye-space distances, in scene units.
// Never retain an earlier frame. A frame seek must give the same result.
struct Look {
    float exposure, contrast, saturation, warmth, bloom, fog, aperture, occlusion, shadows;
    QString curve;
    // Atmospheric perspective: the colour distant surfaces fade into (linear
    // light, default the original blue-grey mist) and the distance where it starts.
    std::array<float,3> mist{.122f,.184f,.323f};
    float fogStart = 0;
    bool customMist = false;
    explicit Look(const QJsonObject &o)
        : exposure(o["exposure"].toDouble()), contrast(o["contrast"].toDouble(1)),
          saturation(o["saturation"].toDouble(1)),
          warmth(o["warmth"].toDouble()), bloom(o["bloom"].toDouble()), fog(o["fog"].toDouble()),
          aperture(o["aperture"].toDouble()), occlusion(o["occlusion"].toDouble()),
          shadows(o["shadows"].toDouble()), curve(o["curve"].toString("Off")),
          fogStart(float(o["fogStart"].toDouble()))
    {
        const auto c = o["fogColor"].toArray();
        if (c.size() == 3) {
            mist = {float(c[0].toDouble()), float(c[1].toDouble()), float(c[2].toDouble())};
            customMist = true;
        }
    }

    bool needsDepth() const { return fog || aperture || occlusion || shadows; }

    static QImage blur(const QImage &source, int scale)
    {
        const QSize small(std::max(1,source.width()/scale),std::max(1,source.height()/scale));
        return source.scaled(small,Qt::IgnoreAspectRatio,Qt::SmoothTransformation)
            .scaled(source.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation)
            .convertToFormat(QImage::Format_RGBA8888);
    }

    // Positive and negative samples cancel slopes on continuous surfaces.
    // Reject large discontinuities so a background wall doesn't acquire a
    // full-size silhouette of a foreground character.
    float contact(const float *z, int w, int h, int x, int y) const
    {
        const float center = z[y*w+x];
        auto sample = [&](int dx, int dy) {
            const int sx = std::clamp(x+dx,0,w-1), sy = std::clamp(y+dy,0,h-1);
            const float diff = (center-z[sy*w+sx])/center;
            return std::clamp(diff*90.f,-1.f,1.f)*std::max(0.f,1.f-std::abs(diff)*8.f);
        };
        float ao = 0;
        for (int scale : {3,9,21}) {
            const int r = std::max(1,h*scale/720);
            if (occlusion) {
                ao += std::max(0.f,sample(r,0)+sample(-r,0));
                ao += std::max(0.f,sample(0,r)+sample(0,-r));
                ao += std::max(0.f,sample(r,r)+sample(-r,-r));
                ao += std::max(0.f,sample(-r,r)+sample(r,-r));
            }
        }
        return std::max(.42f,1.f-ao*occlusion/17.f);
    }

    // Resolve the floating point target before converting to display bytes.
    // Legacy Ogre materials already output display-referred values.
    QImage resolve(const QImage &input, bool decoded=false) const
    {
        QImage output(input.size(), QImage::Format_RGBA8888);
        const auto op=curve=="AgX" ? HdrTonemap::Operator::AgX :
                      curve=="ACES" ? HdrTonemap::Operator::ACES : HdrTonemap::Operator::Reinhard;
        auto linear=[decoded](float v) {
            if (decoded) return std::max(0.f,v);
            v=std::isfinite(v) ? std::clamp(v,0.f,64.f) : 0;
            return v<.04045f ? v/12.92f : std::pow((v+.055f)/1.055f,2.4f);
        };
        auto byte=[](float v) {return uchar(qRound(255*std::clamp(v,0.f,1.f)));};
        // Resolve independent channels with a high-resolution lookup table.
        // AgX mixes RGB, so it must still run on full triples.
        std::array<uchar, 16385> lookup;
        if (curve!="AgX") {
            for (size_t i=0;i<lookup.size();++i) {
                const float value=linear(i/4096.f);
                HdrTonemap::Rgb rgb{value,value,value};
                rgb=curve=="Off" ? HdrTonemap::applyExposure(rgb,exposure) : HdrTonemap::tonemap(rgb,op,exposure,4);
                lookup[i]=byte(HdrTonemap::linearToSrgb(rgb).r);
            }
        }
        for (int y=0;y<input.height();++y) {
            auto *dst=output.scanLine(y);
            auto *src=reinterpret_cast<const float *>(input.constScanLine(y));
            for (int x=0;x<input.width();++x,src+=4,dst+=4) {
                if (curve!="AgX" && std::max({src[0],src[1],src[2]})<=4) {
                    for (int i=0;i<3;++i)
                        dst[i]=lookup[qRound(4096*std::clamp(std::isfinite(src[i]) ? src[i] : 0.f,0.f,4.f))];
                    dst[3]=255;
                    continue;
                }
                HdrTonemap::Rgb rgb{linear(src[0]),linear(src[1]),linear(src[2])};
                rgb=curve=="Off" ? HdrTonemap::applyExposure(rgb,exposure) : HdrTonemap::tonemap(rgb,op,exposure,4);
                rgb=HdrTonemap::linearToSrgb(rgb);
                dst[0]=byte(rgb.r); dst[1]=byte(rgb.g); dst[2]=byte(rgb.b); dst[3]=255;
            }
        }
        return output;
    }

    template<class T>
    QImage defocus(const QImage &image,const std::vector<float> &z,float focus) const
    {
        const int w=image.width(), h=image.height();
        QImage soft=image.copy();
        for (int y=0;y<h;++y) {
            auto *dst=reinterpret_cast<T *>(soft.scanLine(y));
            for (int x=0;x<w;++x,dst+=4) {
                const float center=z[y*w+x];
                const float radius=std::clamp((std::abs(1-focus/center)-.06f)*aperture,0.f,1.f)*h/95.f;
                if (radius<1) continue;
                float sum[3]={float(dst[0]),float(dst[1]),float(dst[2])};
                int count=1;
                static const auto disk=[] {
                    std::array<QPointF,24> offsets;
                    for (int i=0;i<24;++i)
                        offsets[i]=QPointF(std::cos(i*2.4),std::sin(i*2.4))*std::sqrt((i+.5)/24);
                    return offsets;
                }();
                for (auto d:disk) {
                    const int sx=std::clamp(x+qRound(d.x()*radius),0,w-1);
                    const int sy=std::clamp(y+qRound(d.y()*radius),0,h-1);
                    if (std::abs(z[sy*w+sx]-center)>.08f*center) continue;
                    auto *src=reinterpret_cast<const T *>(image.constScanLine(sy))+4*sx;
                    for (int c=0;c<3;++c) sum[c]+=src[c];
                    ++count;
                }
                for (int c=0;c<3;++c) dst[c]=T(sum[c]/count);
            }
        }
        return soft;
    }

    // Sprite layer of two float frames of one view: the frame with sprites
    // minus the same frame without them. Additive sprites give positive RGB,
    // alpha-blended smoke may darken. Empty when the frames do not match.
    static QImage spriteLayer(const QImage &with, const QImage &without)
    {
        if (with.format()!=QImage::Format_RGBA32FPx4 || without.format()!=with.format()
            || with.size()!=without.size()) return {};
        QImage layer=with;
        for (int y=0;y<layer.height();++y) {
            auto *d=reinterpret_cast<float *>(layer.scanLine(y));
            const auto *b=reinterpret_cast<const float *>(without.constScanLine(y));
            for (int x=0;x<layer.width()*4;++x) d[x]-=b[x];
        }
        return layer;
    }

    // Adds a sprite layer's RGB over a float frame, never below zero. Alpha is kept.
    static void addSprites(QImage &frame, const QImage &layer)
    {
        if (layer.isNull() || layer.size()!=frame.size() || frame.format()!=QImage::Format_RGBA32FPx4) return;
        for (int y=0;y<frame.height();++y) {
            auto *d=reinterpret_cast<float *>(frame.scanLine(y));
            const auto *o=reinterpret_cast<const float *>(layer.constScanLine(y));
            for (int x=0;x<frame.width();++x)
                for (int c=0;c<3;++c) d[x*4+c]=std::max(0.f,d[x*4+c]+o[x*4+c]);
        }
    }

    static void decode(QImage &frame)
    {
        // The GL material path writes display-referred RGB, even to float targets.
        static const auto lut=[] {
            std::array<float,16385> values;
            for (size_t i=0;i<values.size();++i) {
                const float v=i/4096.f;
                values[i]=v<.04045f ? v/12.92f : std::pow((v+.055f)/1.055f,2.4f);
            }
            return values;
        }();
        for (int y=0;y<frame.height();++y) {
            auto *p=reinterpret_cast<float *>(frame.scanLine(y));
            for (int x=0;x<frame.width();++x,p+=4) {
                for (int c=0;c<3;++c) {
                    const float v=std::isfinite(p[c]) ? std::clamp(p[c],0.f,64.f) : 0.f;
                    p[c]=v<=4 ? lut[qRound(v*4096)] : std::pow((v+.055f)/1.055f,2.4f);
                }
                p[3]=1;
            }
        }
    }

    QImage finishLinear(QImage image, const std::vector<float> &z, float focus) const
    {
        const int w=image.width(), h=image.height();
        const bool depth=z.size()==size_t(w)*h;
        const float tint[]={1+.11f*warmth,1,1-.13f*warmth};
        for (int y=0;y<h;++y) {
            auto *p=reinterpret_cast<float *>(image.scanLine(y));
            for (int x=0;x<w;++x,p+=4) {
                const float haze=depth && fog ? 1-std::exp(-fog*std::max(0.f,z[y*w+x]-fogStart)) : 0;
                const float light=depth && occlusion ? contact(z.data(),w,h,x,y) : 1;
                const float luma=.213f*p[0]+.715f*p[1]+.072f*p[2];
                for (int c=0;c<3;++c) {
                    const float v=std::max(0.f,luma+(p[c]-luma)*saturation)*light*tint[c];
                    p[c]=v+(mist[c]-v)*haze;
                }
            }
        }
        if (aperture && depth) image=defocus<float>(image,z,focus);
        if (bloom) {
            QImage highlights=image.copy();
            for (int y=0;y<h;++y) {
                auto *p=reinterpret_cast<float *>(highlights.scanLine(y));
                for (int x=0;x<w;++x,p+=4) {
                    const float peak=std::max({p[0],p[1],p[2]});
                    const float gain=std::max(0.f,peak-.55f)/std::max(peak,.55f);
                    for (int c=0;c<3;++c) p[c]*=gain;
                }
            }
            for (int scale : {std::max(3,h/100),std::max(6,h/28)}) {
                const auto glow=highlights.scaled(std::max(1,w/scale),std::max(1,h/scale),
                    Qt::IgnoreAspectRatio,Qt::SmoothTransformation).scaled(image.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
                for (int y=0;y<h;++y) {
                    auto *p=reinterpret_cast<float *>(image.scanLine(y));
                    auto *g=reinterpret_cast<const float *>(glow.constScanLine(y));
                    for (int x=0;x<w;++x,p+=4,g+=4)
                        for (int c=0;c<3;++c) p[c]+=bloom*.16f*g[c];
                }
            }
        }
        // Pivot at middle grey and preserve chromaticity by scaling all
        // channels together, after bloom and before exposure and tone mapping.
        if (contrast!=1) {
            for (int y=0;y<h;++y) {
                auto *p=reinterpret_cast<float *>(image.scanLine(y));
                for (int x=0;x<w;++x,p+=4) {
                    const float luma=.213f*p[0]+.715f*p[1]+.072f*p[2];
                    const float gain=std::pow(std::max(luma,.0001f)/.18f,contrast-1);
                    for (int c=0;c<3;++c) p[c]*=gain;
                }
            }
        }
        return resolve(image,true);
    }

    void apply(QImage &image, const std::vector<float> &z, float focus) const
    {
        const bool depth = z.size()==size_t(image.width())*image.height();
        if (!bloom && !exposure && saturation==1 && !warmth && curve=="Off" &&
            !(needsDepth() && depth)) return;
        image = image.convertToFormat(QImage::Format_RGBA8888);
        const int w=image.width(), h=image.height();
        QImage soft, glow;
        if (aperture && depth) {
            // Reject taps across silhouettes to avoid smearing foreground colors onto distant geometry.
            soft=defocus<uchar>(image,z,focus);
        }
        if (bloom) {
            glow = image.scaled(std::max(1,w/3),std::max(1,h/3),Qt::IgnoreAspectRatio,Qt::SmoothTransformation)
                        .convertToFormat(QImage::Format_RGBA8888);
            for (int y=0; y<glow.height(); ++y) {
                auto *p = glow.scanLine(y);
                for (int x=0; x<glow.width(); ++x,p+=4) {
                    const float amount = std::max(0.f,(std::max({p[0],p[1],p[2]})-158)/97.f);
                    for (int c=0;c<3;++c) p[c] = uchar(p[c]*amount);
                }
            }
            glow = blur(glow,std::max(3,h/96)).scaled(image.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation)
                       .convertToFormat(QImage::Format_RGBA8888);
        }
        // Ogre's capture target is display-referred RGBA8. Approximate linear
        // light for exposure and the editor's tone curves using a lookup table.
        std::array<uchar,1024> lut;
        std::array<float,1024> linearInput;
        for (int i=0;i<1024;++i) {
            const float v = i/255.f;
            const float linear = v<.04045f ? v/12.92f : std::pow((v+.055f)/1.055f,2.4f);
            linearInput[i] = linear;
            if (curve=="AgX") continue; // AgX mixes channels.
            HdrTonemap::Rgb rgb{linear,linear,linear};
            if (curve=="Off") rgb = HdrTonemap::applyExposure(rgb,exposure);
            else rgb = HdrTonemap::tonemap(rgb,curve=="ACES" ? HdrTonemap::Operator::ACES : HdrTonemap::Operator::Reinhard,exposure,4);
            lut[i] = uchar(std::clamp(qRound(255*HdrTonemap::linearToSrgb(rgb).r),0,255));
        }
        const bool agx = curve=="AgX";
        const float tint[] = {1+.11f*warmth,1,1-.13f*warmth};
        // Display-referred bytes: the linear mist colour encoded for this path.
        float mist8[3]={98,119,154}; // the original display-referred mist
        if (customMist) for (int c=0;c<3;++c) mist8[c]=255.f*std::pow(std::clamp(mist[c],0.f,1.f),1/2.2f);
        for (int y=0;y<h;++y) {
            auto *p = image.scanLine(y);
            const auto *g = glow.isNull() ? nullptr : glow.constScanLine(y);
            const auto *b = soft.isNull() ? nullptr : soft.constScanLine(y);
            for (int x=0;x<w;++x,p+=4) {
                const float distance = depth ? z[y*w+x] : 1;
                const float mix = b ? std::clamp((std::abs(1-focus/distance)-.06f)*aperture,0.f,1.f) : 0;
                const float haze = depth && fog ? 1-std::exp(-fog*std::max(0.f,distance-fogStart)) : 0;
                const float light = depth && occlusion ? contact(z.data(),w,h,x,y) : 1;
                const float luma = .213f*p[0]+.715f*p[1]+.072f*p[2];
                int index[3];
                for (int c=0;c<3;++c) {
                    float v = luma+(p[c]-luma)*saturation;
                    if (b) v += mix*(b[4*x+c]-v);
                    v *= light*tint[c];
                    v += (mist8[c]-v)*haze;
                    if (g) v += bloom*g[4*x+c];
                    index[c] = std::clamp(qRound(v),0,1023);
                }
                if (agx) {
                    const HdrTonemap::Rgb input{linearInput[index[0]],linearInput[index[1]],linearInput[index[2]]};
                    const auto out=HdrTonemap::linearToSrgb(HdrTonemap::tonemap(input,HdrTonemap::Operator::AgX,exposure,4));
                    p[0]=uchar(qRound(out.r*255));
                    p[1]=uchar(qRound(out.g*255));
                    p[2]=uchar(qRound(out.b*255));
                } else {
                    for (int c=0;c<3;++c) p[c] = lut[index[c]];
                }
            }
        }
    }
};
}
