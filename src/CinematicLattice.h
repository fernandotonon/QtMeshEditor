#pragma once
#include "LatticeDeformer.h"
#include "AnimGenerators.h"
#include <OgreHardwareVertexBuffer.h>
#include <OgreVertexIndexData.h>
#include <QJsonArray>
#include <QImage>
#include <cstring>
#include <cmath>

namespace Cinematic {
inline QString validateLattice(const QJsonObject &o)
{
    if (!o.contains("lattice")) return {};
    const auto l=o["lattice"].toObject();
    if (l.isEmpty()) return "Expected lattice settings";
    if (o["bannerWind"].toDouble()>0) return "Use either lattice or banner wind";
    for (auto field : {"strength","frequency","phase"}) {
        double limit = QString(field)=="frequency" ? 5 : QString(field)=="phase" ? 360 : 1;
        if (l.contains(field) && (l[field].toDouble(-1)<0 || l[field].toDouble()>limit))
            return "Invalid lattice parameter";
    }
    if (l.contains("grid")) {
        Lattice::Grid g;
        QString error;
        if (!Lattice::Grid::fromJson(l["grid"].toObject(),g,&error)) return error;
    }
    if (l.contains("keys") && !l["keys"].isArray()) return "Invalid lattice keys";
    int last=-1;
    for (auto entry:l["keys"].toArray()) {
        auto k=entry.toObject();
        int frame=k["frame"].toInt(-1);
        if (frame<=last || frame>1000000 || k["strength"].toDouble(-1)<0 || k["strength"].toDouble()>1)
            return "Invalid lattice key";
        last=frame;
    }
    return {};
}

inline float latticeWeight(const QJsonObject &settings,double time,int fps)
{
    const auto keys=settings["keys"].toArray();
    if (!keys.isEmpty()) {
        auto a=keys.first().toObject();
        for (auto v:keys) {
            const auto b=v.toObject();
            if (time*fps<=b["frame"].toInt()) {
                const int start=a["frame"].toInt(), span=b["frame"].toInt()-start;
                const double t=span ? (time*fps-start)/span : 0;
                return a["strength"].toDouble()+(b["strength"].toDouble()-a["strength"].toDouble())*t*t*(3-2*t);
            }
            a=b;
        }
        return a["strength"].toDouble();
    }
    AnimGen::Generator wave;
    wave.duration=0;
    wave.frequency=settings["frequency"].toDouble(.24);
    wave.phaseDeg=settings["phase"].toDouble()-90;
    wave.offset=wave.amplitude=.5;
    const double strength=settings["strength"].toDouble(1);
    return strength*(wave.frequency>0 ? AnimGen::evaluateScalar(wave,time,time+1) : 1.);
}

// The cage shape is fixed. FFD is linear in control point displacement,
// so cache the full-strength offsets once and animate only the influence.
struct LatticeBuffer {
    using V=Ogre::Vector3;
    Ogre::HardwareVertexBufferSharedPtr buffer;
    size_t start=0,offset=0;
    std::vector<unsigned char> bytes;
    std::vector<V> rest,delta;

    bool bind(Ogre::VertexData *data,const Ogre::AxisAlignedBox &bounds,
              const QJsonObject &settings,const QImage &mask,float &padding)
    {
        const auto *pos=data->vertexDeclaration->findElementBySemantic(Ogre::VES_POSITION);
        if (!pos || pos->getType()!=Ogre::VET_FLOAT3 || !data->vertexCount) return false;
        buffer=data->vertexBufferBinding->getBuffer(pos->getSource());
        const size_t stride=buffer->getVertexSize();
        start=data->vertexStart*stride;
        offset=pos->getOffset();
        bytes.resize(stride*data->vertexCount);
        buffer->readData(start,bytes.size(),bytes.data());
        std::vector<unsigned char> texcoords;
        const auto *uv=data->vertexDeclaration->findElementBySemantic(Ogre::VES_TEXTURE_COORDINATES);
        size_t uvStride=0;
        if (!mask.isNull()) {
            if (!uv || uv->getType()!=Ogre::VET_FLOAT2) return false;
            auto source=data->vertexBufferBinding->getBuffer(uv->getSource());
            uvStride=source->getVertexSize();
            texcoords.resize(uvStride*data->vertexCount);
            source->readData(data->vertexStart*uvStride,texcoords.size(),texcoords.data());
        }
        Lattice::Grid grid;
        const bool chest=!settings.contains("grid");
        if (chest) {
            const float h=bounds.getSize().y;
            if (h<1e-6f) return false;
            const V center=bounds.getCenter()+V(0,.15f*h,0), radius=V(.23f,.19f,.24f)*h;
            grid=Lattice::Grid::fromBounds(Ogre::AxisAlignedBox(center-radius,center+radius),5,5,5,0);
            for (int i=1;i<4;++i) for (int j=1;j<4;++j) for (int k=1;k<4;++k) {
                const float falloff=j==2 ? 1.f : .45f;
                grid.points[grid.index(i,j,k)]+=V(.009f*(i-2),.005f,.017f*(k-2))*(h*falloff);
            }
        } else if (!Lattice::Grid::fromJson(settings["grid"].toObject(),grid)) return false;
        for (size_t i=0;i<data->vertexCount;++i) {
            float xyz[3];
            std::memcpy(xyz,bytes.data()+offset+i*stride,sizeof xyz);
            const V p(xyz);
            rest.push_back(p);
            V d=grid.deform(p)-p;
            if (uvStride) {
                float st[2];
                std::memcpy(st,texcoords.data()+uvStride*i+uv->getOffset(),sizeof st);
                if (!std::isfinite(st[0]) || !std::isfinite(st[1])) return false;
                const int x=qRound(std::clamp(st[0],0.f,1.f)*(mask.width()-1));
                const int y=qRound(std::clamp(st[1],0.f,1.f)*(mask.height()-1));
                d*=mask.constScanLine(y)[x]/255.f;
            }
            delta.push_back(d);
            padding=std::max(padding,d.length());
        }
        return true;
    }

    void pose(float weight)
    {
        for (size_t i=0;i<rest.size();++i) {
            const auto p=rest[i]+delta[i]*weight;
            std::memcpy(bytes.data()+offset+i*buffer->getVertexSize(),&p.x,3*sizeof(float));
        }
        buffer->writeData(start,bytes.size(),bytes.data(),false);
    }
};
}
