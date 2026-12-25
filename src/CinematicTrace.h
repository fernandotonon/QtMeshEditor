#pragma once

#include "GenericSeg/TriangleBvh.h"
#include "ModelTurntableRenderer.h"
#include <OgreEntity.h>
#include <OgreSubEntity.h>
#include <OgreLight.h>
#include <OgreSceneManager.h>
#include <OgreTechnique.h>
#include <OgreTexture.h>
#include <OgreHardwareIndexBuffer.h>
#include <OgreHardwareVertexBuffer.h>
#include <QImage>
#include <QJsonObject>
#include <atomic>
#include <array>
#include <cmath>
#include <system_error>
#include <thread>
#include <map>
#include <set>
#include <cstring>
#include <algorithm>
#include <functional>

namespace Cinematic {
// A CPU snapshot per shutter sample. Only the owning thread touches Ogre.
// All ray workers read immutable geometry, textures and light parameters.
class TraceScene {
    using V=Ogre::Vector3;
    using BVH=GenericSeg::TriangleBvh;
    using Hit=BVH::Hit;
    using RayVec=GenericSeg::Vec3;
    static constexpr float eps=0.0001f;
    static V rgb(const Ogre::ColourValue &c) { return {c.r,c.g,c.b}; }
    static RayVec vec(const V &v) { return {v.x,v.y,v.z}; }
    struct Random {
        uint32_t state;
        float next() {
            state^=state<<13; state^=state>>17; state^=state<<5;
            return float(state>>8)*(1.f/16777216.f);
        }
        V lobe(V axis,float power) {
            const float a=next()*6.2831853f, c=std::pow(next(),1.f/(power+1));
            V side=axis.perpendicular().normalisedCopy();
            return axis*c+(side*std::cos(a)+axis.crossProduct(side)*std::sin(a))*std::sqrt(std::max(0.f,1-c*c));
        }
    };
    struct Material {
        V base,emission;
        float reflectivity,roughness;
        const Ogre::Image *albedo=nullptr,*packed=nullptr;
    };
    struct Light {
        V color,position,direction;
        float range,constant,linear,quadratic;
        bool directional;
        float inner,outer;
    };
    struct Vertex { V normal; Ogre::Vector2 uv; };
    std::vector<Vertex> vertices;
    std::vector<float> positions;
    std::vector<uint32_t> indices,faceMaterials;
    std::vector<Material> materials;
    std::vector<Light> lights;
    std::map<Ogre::String,Ogre::Image> textures;
    V sky=V::ZERO;
    Ogre::Image hdr;
    std::array<Ogre::PixelBox,6> faces;
    float skyScale=1;
    V environment(V dir) const {
        if (!hdr.getWidth()) return sky;
        // Inverse of HdrEquirect::faceUvToDirection.
        const V a(std::abs(dir.x),std::abs(dir.y),std::abs(dir.z));
        int face;
        float u,v;
        if (a.x>=a.y && a.x>=a.z) {
            face=dir.x>0 ? 0 : 1;
            u=-dir.z/dir.x; v=-dir.y/a.x;
        } else if (a.y>=a.z) {
            face=dir.y>0 ? 2 : 3;
            u=dir.x/a.y; v=dir.z/dir.y;
        } else {
            face=dir.z>0 ? 4 : 5;
            u=dir.x/dir.z; v=-dir.y/a.z;
        }
        auto pixel=[&](float x) { return std::clamp(int((x*.5f+.5f)*hdr.getWidth()),0,int(hdr.getWidth())-1); };
        return rgb(faces[face].getColourAt(pixel(u),pixel(v),0))*skyScale;
    }
    struct Sample {
        V light=V::ZERO,normal=V::ZERO;
        float distance=0;
        int surface=-1;
        bool filter=false;  // false: a single deterministic ray, keep it sharp
    };
    BVH tree;

    const Ogre::Image *texture(Ogre::Pass *pass,const char *slot) {
        auto *unit=pass->getTextureUnitState(slot);
        if (!unit) return nullptr;
        auto tex=unit->_getTexturePtr();
        if (!tex || tex->getTextureType()!=Ogre::TEX_TYPE_2D) return nullptr;
        auto [it,added]=textures.try_emplace(tex->getName());
        if (added) {
            try { tex->convertToImage(it->second); }
            catch (const Ogre::Exception &) { textures.erase(it); return nullptr; }
        }
        const auto &img=it->second;
        return img.getWidth() && img.getHeight() && !Ogre::PixelUtil::isCompressed(img.getFormat()) ? &img : nullptr;
    }

    struct Stream {
        std::vector<unsigned char> bytes;
        size_t stride=0,offset=0;
        bool load(Ogre::VertexData *data,Ogre::VertexElementSemantic semantic,Ogre::VertexElementType type) {
            auto *element=data->vertexDeclaration->findElementBySemantic(semantic);
            if (!element || element->getType()!=type) return false;
            auto buffer=data->vertexBufferBinding->getBuffer(element->getSource());
            stride=buffer->getVertexSize();
            offset=element->getOffset();
            bytes.resize(data->vertexCount*stride);
            buffer->readData(data->vertexStart*stride,bytes.size(),bytes.data());
            return true;
        }
        V read(size_t i,int size=3) const {
            float v[3]={};
            if (stride) std::memcpy(v,bytes.data()+i*stride+offset,size*sizeof(float));
            return V(v);
        }
    };

    bool addMesh(Ogre::Entity *mesh,const QJsonObject &spec) {
        const auto world=mesh->getParentSceneNode()->_getFullTransform();
        const auto normalMatrix=world.linear().Inverse().Transpose();
        for (unsigned j=0;j<mesh->getNumSubEntities();++j) {
            auto *sub=mesh->getSubEntity(j);
            if (!sub->isVisible()) continue;
            Ogre::RenderOperation op;
            sub->getRenderOperation(op);
            auto *data=op.vertexData;
            if (op.operationType!=Ogre::RenderOperation::OT_TRIANGLE_LIST || !data || !data->vertexCount) return false;
            Stream pos,normal,uv;
            if (!pos.load(data,Ogre::VES_POSITION,Ogre::VET_FLOAT3)) return false;
            normal.load(data,Ogre::VES_NORMAL,Ogre::VET_FLOAT3);
            uv.load(data,Ogre::VES_TEXTURE_COORDINATES,Ogre::VET_FLOAT2);
            const uint32_t base=uint32_t(vertices.size());
            for (size_t i=0;i<data->vertexCount;++i) {
                const V p=world*pos.read(i),st=uv.read(i,2);
                positions.insert(positions.end(),{p.x,p.y,p.z});
                vertices.push_back({(normalMatrix*normal.read(i)).normalisedCopy(),{st.x,st.y}});
            }
            const auto *id=op.indexData;
            if (op.useIndexes && (!id || !id->indexBuffer)) return false;
            const size_t count=op.useIndexes ? id->indexCount : data->vertexCount;
            if (count%3) return false;
            std::vector<uint32_t> local(count);
            if (!op.useIndexes) {
                for (size_t k=0;k<count;++k) local[k]=uint32_t(k);
            } else if (id->indexBuffer->getIndexSize()==2) {
                std::vector<uint16_t> small(count);
                id->indexBuffer->readData(id->indexStart*2,count*2,small.data());
                std::copy(small.begin(),small.end(),local.begin());
            } else id->indexBuffer->readData(id->indexStart*4,count*4,local.data());
            for (auto index:local) {
                if (index>=data->vertexCount) return false;
                indices.push_back(base+index);
            }
            auto mat=sub->getMaterial();
            if (!mat || !mat->getNumTechniques() || !mat->getTechnique(0)->getNumPasses()) return false;
            auto *pass=mat->getTechnique(0)->getPass(0);
            Material m{rgb(pass->getDiffuse()),rgb(pass->getSelfIllumination()),
                       float(spec["rayReflection"].toDouble()),float(spec["rayRoughness"].toDouble(.15))};
            if (uv.stride) {
                m.albedo=texture(pass,"diffuse_map");
                if (!m.albedo) m.albedo=texture(pass,"albedo");
                if (pass->getUserObjectBindings().getUserAny("qtme.packedCapture").has_value())
                    m.packed=texture(pass,"metallic");
            }
            if (spec.contains("rayEmission")) m.emission*=float(spec["rayEmission"].toDouble());
            faceMaterials.insert(faceMaterials.end(),count/3,uint32_t(materials.size()));
            materials.push_back(m);
        }
        return true;
    }
    static V texel(const Ogre::Image *image,Ogre::Vector2 uv) {
        auto coord=[](float t,unsigned n) {
            if (!std::isfinite(t)) return 0u;
            return std::min(n-1,unsigned((t-std::floor(t))*n));
        };
        return rgb(image->getColourAt(coord(uv.x,image->getWidth()),coord(uv.y,image->getHeight()),0));
    }
    V normalAt(const Hit &hit,V direction) const {
        auto i=indices.data()+hit.face*3;
        V n=vertices[i[0]].normal*(1-hit.u-hit.v)+vertices[i[1]].normal*hit.u+vertices[i[2]].normal*hit.v;
        if (n.normalise()<eps) {
            const auto f=tree.faceNormal(hit.face);
            n=V(f.x,f.y,f.z);
        }
        return direction.dotProduct(n)>0 ? -n : n;
    }

    // Lambertian next-event estimation and stochastic glossy/diffuse paths.
    V radiance(V origin,V dir,Hit hit,int depth,Random &rng) const {
        V throughput=V::UNIT_SCALE,result=V::ZERO;
        for (int d=0;d<depth;++d) {
            const Material &m=materials[faceMaterials[hit.face]];
            const V n=normalAt(hit,dir);
            origin+=dir*hit.t+n*eps;
            auto i=indices.data()+hit.face*3;
            const auto uv=vertices[i[0]].uv*(1-hit.u-hit.v)+vertices[i[1]].uv*hit.u+vertices[i[2]].uv*hit.v;
            V base=m.base;
            if (m.albedo) {
                const V color=texel(m.albedo,uv);
                base=base*color*color;
            }
            const auto mr=m.packed ? texel(m.packed,uv) : V(0,m.roughness,0);
            const float glossy=std::clamp(std::max(m.reflectivity,.04f+.96f*mr.z),0.f,1.f);
            const V diffuse=base*(1-glossy);
            const float rough=m.reflectivity>0 ? m.roughness : mr.y;
            const float alpha=std::max(.03f,rough*rough);
            const V f0=V::UNIT_SCALE*(.04f*(1-mr.z))+base*mr.z;
            const float nv=std::max(.001f,-n.dotProduct(dir));
            result+=throughput*m.emission;
            for (const auto &l:lights) {
                V to=l.directional ? -l.direction : l.position-origin;
                const float distance=l.directional ? 1e7f : to.normalise();
                if (!l.directional && (distance>l.range || distance<eps)) continue;
                float cone=1;
                if (l.outer>=-1) {
                    const float alignment=-to.dotProduct(l.direction);
                    if (alignment<l.outer) continue;
                    cone=std::min(1.f,(alignment-l.outer)/std::max(.0001f,l.inner-l.outer));
                }
                const float cosine=n.dotProduct(to);
                if (cosine<=0) continue;
                Hit blocker;
                if (tree.intersect(vec(origin),vec(to),eps,distance,blocker,hit.face)) continue;
                const float att=l.directional ? 1.f : std::max(.001f,l.constant+distance*(l.linear+l.quadratic*distance));
                // GGX normal distribution, Smith visibility and Schlick Fresnel.
                const V halfVector=(to-dir).normalisedCopy();
                const float nh=std::clamp(n.dotProduct(halfVector),0.f,1.f);
                const float a2=alpha*alpha;
                const float denom=nh*nh*(a2-1)+1;
                const float vis=.5f/(cosine*std::sqrt(nv*nv*(1-a2)+a2)
                                     +nv*std::sqrt(cosine*cosine*(1-a2)+a2));
                const V f=f0+(V::UNIT_SCALE-f0)*std::pow(1-std::clamp(to.dotProduct(halfVector),0.f,1.f),5.f);
                const V spec=f*(a2*vis/(denom*denom));
                result+=throughput*(diffuse+spec)*l.color*(cone*cosine/(3.14159265f*att));
            }
            if (d+1==depth) break;
            if (rng.next()<glossy) {
                const V mirror=dir.reflect(n);
                dir=rough<=.001f ? mirror : rng.lobe(mirror,2.f/std::max(1e-6f,rough*rough)-1);
                if (dir.dotProduct(n)<=0) break;
                throughput=throughput*(V::UNIT_SCALE*(1-mr.z)+base*mr.z);
            } else {
                dir=rng.lobe(n,1);
                throughput=throughput*base;
            }
            const int previous=hit.face;
            if (!tree.intersect(vec(origin),vec(dir),eps,1e7f,hit,previous)) {
                result+=throughput*environment(dir);
                break;
            }
        }
        return result;
    }
    // Skinned and morph/pose animated entities only expose the posed vertices
    // in their software buffers. Hardware animation leaves the CPU copy at the
    // bind pose, and Ogre recomputes the software copy lazily per frame. Ask for
    // software animation once and refresh it so the snapshot reads this pose.
    std::set<Ogre::Entity*> softwareAnimated;
    void refreshAnimation(Ogre::Entity *entity) {
        auto *states=entity->getAllAnimationStates();
        if (!states || !(entity->hasSkeleton() || entity->getMesh()->hasVertexAnimation())) return;
        if (softwareAnimated.insert(entity).second) entity->addSoftwareAnimationRequest(true);
        states->_notifyDirty();
        entity->_updateAnimation();
    }
public:
    void setEnvironment(const Ogre::TexturePtr &cube,float intensity) {
        if (!cube || cube->getNumFaces()!=6) return;
        cube->convertToImage(hdr);
        skyScale=intensity;
        for (unsigned i=0;i<6;++i) faces[i]=hdr.getPixelBox(i,0);
    }

    template<class Actors>
    bool snapshot(const Actors &actors,Ogre::SceneManager *sm) {
        vertices.clear(); positions.clear(); indices.clear(); faceMaterials.clear(); materials.clear(); lights.clear();
        for (const auto &a:actors) for (auto *entity:a.meshes) {
            if (!entity->isVisible()) continue;
            refreshAnimation(entity);
            if (!addMesh(entity,a.spec)) return false;
        }
        if (indices.empty()) return false;
        tree.build(positions.data(),int(vertices.size()),indices.data(),int(indices.size()));
        sky=rgb(sm->getAmbientLight());
        for (auto &item:sm->getMovableObjects("Light")) {
            auto *l=static_cast<Ogre::Light*>(item.second);
            if (!l->isVisible() || !l->isAttached()) continue;
            lights.push_back({rgb(l->getDiffuseColour())*l->getPowerScale(),l->getDerivedPosition(),
                              l->getDerivedDirection(),l->getAttenuationRange(),l->getAttenuationConstant(),
                              l->getAttenuationLinear(),l->getAttenuationQuadric(),l->getType()==Ogre::Light::LT_DIRECTIONAL,
                              std::cos(.5f*l->getSpotlightInnerAngle().valueRadians()),
                              l->getType()==Ogre::Light::LT_SPOTLIGHT ?
                                std::cos(.5f*l->getSpotlightOuterAngle().valueRadians()) : -2.f});
        }
        return true;
    }

    bool render(QImage &frame,const ModelTurntableRenderer::CameraShot &eye,bool full,int samples,int depth,
                const std::function<bool()> &cancelled) const {
        const int w=frame.width(),h=frame.height(),stride=int(frame.bytesPerLine()/sizeof(float));
        auto *pixels=reinterpret_cast<float*>(frame.bits());
        const float pixel=2*std::tan(Ogre::Degree(eye.fovYDegrees*.5f).valueRadians())/h;
        std::vector<Sample> film(size_t(w)*h);
        std::atomic<int> nextRow{0};
        std::atomic<bool> stop{false};
        auto work=[&] {
            while (!stop) {
                const int y=nextRow++;
                if (y>=h) break;
                if (y%16==0 && cancelled()) { stop=true; break; }
                for (int x=0;x<w;++x) {
                    V dir=eye.orientation*V((x+.5f-w*.5f)*pixel,(h*.5f-y-.5f)*pixel,-1);
                    const float scale=dir.normalise();
                    Hit hit;
                    if (!tree.intersect(vec(eye.position),vec(dir),eye.nearClip*scale,eye.farClip*scale,hit)) continue;
                    const auto &m=materials[faceMaterials[hit.face]];
                    if (!full && m.reflectivity<=0) continue;
                    Random rng{(uint32_t(y*w+x)+1)*2654435761u};
                    V value=V::ZERO;
                    const auto n=normalAt(hit,dir);
                    const V mirror=dir.reflect(n), start=eye.position+dir*hit.t+n*eps;
                    const int count=!full && m.roughness<=.001f && depth==1 ? 1 : samples;
                    for (int s=0;s<count;++s) {
                        if (full) value+=radiance(eye.position,dir,hit,depth+1,rng);
                        else {
                            const V r=m.roughness<=.001f ? mirror : rng.lobe(mirror,2.f/(m.roughness*m.roughness)-1);
                            Hit reflected;
                            if (r.dotProduct(n)>0 && tree.intersect(vec(start),vec(r),eps,1e7f,reflected,hit.face))
                                value+=radiance(start,r,reflected,depth,rng)*m.reflectivity;
                        }
                    }
                    film[y*w+x]={value/float(count),n,hit.t,int(faceMaterials[hit.face]),count>1};
                }
            }
        };
        std::vector<std::thread> workers;
        const unsigned threads=std::clamp(std::thread::hardware_concurrency(),1u,12u);
        try {
            for (unsigned i=1;i<threads;++i) workers.emplace_back(work);
        } catch (const std::system_error &) {
            // Continue with the available workers on resource-constrained hosts.
        }
        work();
        for (auto &t:workers) t.join();
        if (stop) return false;
        // A small joint bilateral filter reduces noise without mixing adjacent
        // objects or smearing the raster pass. Preserve one-ray mirror detail:
        // a deterministic mirror has no noise, filtering would only blur it.
        for (int y=0;y<h;++y) {
            if (y%16==0 && cancelled()) return false;
            for (int x=0;x<w;++x) {
                const auto &a=film[y*w+x];
                if (a.surface<0) continue;
                const int radius=a.filter ? 2 : 0;
                V total=V::ZERO;
                float weight=0;
                for (int j=std::max(0,y-radius);j<=std::min(h-1,y+radius);++j)
                    for (int i=std::max(0,x-radius);i<=std::min(w-1,x+radius);++i) {
                        const auto &b=film[j*w+i];
                        if (a.surface!=b.surface || std::abs(a.distance-b.distance)>a.distance*.025f) continue;
                        const float align=std::max(0.f,a.normal.dotProduct(b.normal));
                        const float wgt=std::pow(align,16.f)/(1+.35f*((x-i)*(x-i)+(y-j)*(y-j)));
                        weight+=wgt;
                        total+=b.light*wgt;
                    }
                auto *p=pixels+y*stride+4*x;
                for (int k=0;k<3;++k) p[k]=(full ? 0.f : p[k])+total[k]/std::max(.001f,weight);
            }
        }
        return true;
    }
};
}
