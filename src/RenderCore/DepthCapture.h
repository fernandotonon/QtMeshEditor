#pragma once
#include <vector>

namespace RenderCore {
// A reader returns normalized depth in the same row order as the color
// capture. Render-system adapters own synchronization and depth conventions.
using DepthReader = bool (*)(int,int,float*);

inline std::vector<float> captureDepth(DepthReader read,int w,int h,int factor,float nearClip,float farClip) {
    if (!read || w<=0 || h<=0 || factor<=0 || nearClip<=0 || farClip<=nearClip) return {};
    std::vector<float> raw(std::size_t(w)*h*factor*factor,-1);
    if (!read(w*factor,h*factor,raw.data())) return {};
    const float k=1-nearClip/farClip;
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        const float d=raw[(y*factor)*w*factor+x*factor];
        if (!(d>=0 && d<=1)) return {};
        raw[y*w+x]=d>=1 ? farClip : nearClip/(1-d*k);
    }
    raw.resize(std::size_t(w)*h);
    return raw;
}
}
