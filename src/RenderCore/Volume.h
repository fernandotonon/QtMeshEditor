#pragma once
#include "TraceBackend.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace RenderCore {
// A heterogeneous participating medium: densities on a regular grid spanning an
// axis-aligned world box, interpolated trilinearly, zero outside the box.
// Pure data; the CPU tracer samples it directly and the GPU kernel reads the
// packed form (see pack()). The scene's uniform traceDensity is added on top.
struct VolumeGrid {
    float min[3]={0,0,0}, max[3]={0,0,0};
    int nx=0, ny=0, nz=0;
    float scale=0;              // world density of a grid value of 1
    std::vector<float> values;  // x fastest, then y, then z; 0..1
    float peak=0;               // max of values, for the majorant

    static constexpr int kMaxResolution=128;

    bool empty() const { return values.empty() || scale<=0 || peak<=0; }
    float majorant() const { return scale*peak; }

    float density(float x,float y,float z) const {
        if (empty()) return 0;
        const float p[3]={x,y,z};
        const int n[3]={nx,ny,nz};
        int i0[3]; float f[3];
        for (int a=0;a<3;++a) {
            if (!(p[a]>=min[a] && p[a]<=max[a])) return 0;
            const float u=(p[a]-min[a])/(max[a]-min[a])*float(n[a]-1);
            i0[a]=std::min(int(u),n[a]-2);
            f[a]=u-float(i0[a]);
        }
        float result=0;
        for (int c=0;c<8;++c) {
            const int dx=c&1, dy=(c>>1)&1, dz=(c>>2)&1;
            const float w=(dx?f[0]:1-f[0])*(dy?f[1]:1-f[1])*(dz?f[2]:1-f[2]);
            result+=w*values[size_t(i0[0]+dx)+size_t(nx)*(size_t(i0[1]+dy)+size_t(ny)*size_t(i0[2]+dz))];
        }
        return scale*result;
    }

    // Slab test: the part of [t0,t1] along origin+t*dir inside the box.
    bool clip(const float o[3],const float d[3],float &t0,float &t1) const {
        for (int a=0;a<3;++a) {
            if (std::abs(d[a])<1e-12f) {
                if (o[a]<min[a] || o[a]>max[a]) return false;
                continue;
            }
            float ta=(min[a]-o[a])/d[a], tb=(max[a]-o[a])/d[a];
            if (ta>tb) std::swap(ta,tb);
            t0=std::max(t0,ta);
            t1=std::min(t1,tb);
        }
        return t0<t1;
    }

    // GPU layout: [0]=min.xyz+scale, [1]=max.xyz+majorant, [2]=resolution as
    // floats, then the values four per element. Empty grids pack a zero header.
    void pack(std::vector<Float4> &out) const {
        out.assign(3,Float4{0,0,0,0});
        if (empty()) return;
        out[0]={min[0],min[1],min[2],scale};
        out[1]={max[0],max[1],max[2],majorant()};
        out[2]={float(nx),float(ny),float(nz),0};
        out.resize(3+(values.size()+3)/4,Float4{0,0,0,0});
        auto at=[this](size_t i) { return i<values.size() ? values[i] : 0.f; };
        for (size_t i=0;i<values.size();i+=4)
            out[3+i/4]={at(i),at(i+1),at(i+2),at(i+3)};
    }
};

struct VolumeNoise {
    float frequency=1.f;   // noise cells across the box's largest side
    int octaves=4;         // fBm octaves, 1..6
    float coverage=.4f;    // 0..0.9: values below this become empty space
    uint32_t seed=1;
    bool fadeEdges=true;   // taper to zero near the box faces (no hard box edge)
};

namespace detail {
inline float hash3(int x,int y,int z,uint32_t seed) {
    uint32_t h=uint32_t(x)*73856093u ^ uint32_t(y)*19349663u ^ uint32_t(z)*83492791u ^ seed*2654435761u;
    h^=h>>13; h*=0x5bd1e995u; h^=h>>15;
    return float(h&0xffffff)/16777215.f;
}
inline float valueNoise(float x,float y,float z,uint32_t seed) {
    const int ix=int(std::floor(x)), iy=int(std::floor(y)), iz=int(std::floor(z));
    auto smooth=[](float t) { return t*t*(3-2*t); };
    const float fx=smooth(x-float(ix)), fy=smooth(y-float(iy)), fz=smooth(z-float(iz));
    float r=0;
    for (int c=0;c<8;++c) {
        const int dx=c&1, dy=(c>>1)&1, dz=(c>>2)&1;
        r+=(dx?fx:1-fx)*(dy?fy:1-fy)*(dz?fz:1-fz)*hash3(ix+dx,iy+dy,iz+dz,seed);
    }
    return r;
}
}

namespace detail {
// fBm of value noise at a box-relative lattice point.
inline float fbm(const float p[3],int octaves,uint32_t seed) {
    float sum=0, amp=.5f, norm=0, f=1;
    for (int o=0;o<octaves;++o) {
        sum+=amp*valueNoise(p[0]*f,p[1]*f,p[2]*f,seed+uint32_t(o)*101u);
        norm+=amp; amp*=.5f; f*=2.03f;
    }
    return sum/norm;
}
// Smooth taper to zero over the outer 15% of the box along one axis.
inline float edgeFade(float u) {
    const float d=std::min(u,1-u)/.15f;
    return d>=1 ? 1.f : d*d*(3-2*d);
}
}

// Fill `grid` (box and resolution already set) with soft fBm clouds. Lattice
// coordinates are relative to the box corner, so they stay small (at most
// frequency x 2.03^5 cells) wherever the box sits in the world.
inline void fillNoise(VolumeGrid &grid,const VolumeNoise &noise) {
    const int n[3]={grid.nx,grid.ny,grid.nz};
    const float extent=std::max({grid.max[0]-grid.min[0],grid.max[1]-grid.min[1],grid.max[2]-grid.min[2]});
    grid.values.assign(size_t(n[0])*n[1]*n[2],0.f);
    grid.peak=0;
    const int octaves=std::clamp(noise.octaves,1,6);
    const float coverage=std::clamp(noise.coverage,0.f,.9f);
    for (size_t i=0;i<grid.values.size();++i) {
        const int idx[3]={int(i%size_t(n[0])),int(i/size_t(n[0])%size_t(n[1])),int(i/(size_t(n[0])*size_t(n[1])))};
        float p[3], edge=1;
        for (int a=0;a<3;++a) {
            const float u=n[a]>1 ? float(idx[a])/float(n[a]-1) : .5f;
            p[a]=u*(grid.max[a]-grid.min[a])/std::max(1e-6f,extent)*noise.frequency;
            if (noise.fadeEdges) edge*=detail::edgeFade(u);
        }
        const float v=std::clamp((detail::fbm(p,octaves,noise.seed)-coverage)/(1-coverage),0.f,1.f)*edge;
        grid.values[i]=v;
        grid.peak=std::max(grid.peak,v);
    }
}
}
