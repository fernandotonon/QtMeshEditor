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
#include "RenderCore/TraceBackend.h"
#include "RenderCore/Denoise.h"
#include "RenderCore/Volume.h"
#include <stdexcept>
#include <atomic>
#include <array>
#include <cmath>
#include <system_error>
#include <thread>
#include <map>
#include <tuple>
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
        const Ogre::Image *albedo=nullptr,*packed=nullptr,*normalMap=nullptr;
        float scatter=0;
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
        V light=V::ZERO,normal=V::ZERO,albedo=V::ZERO;  // albedo: path-mode denoiser guide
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
            // One record per (entity, material, UV availability): a closed mesh
            // split across subentities that share a material stays one solid for
            // scattering, whose boundary checks compare these indices (CPU and
            // GPU). Texture maps need UVs, so a UV-less subentity keeps its own.
            const auto key=std::make_tuple(static_cast<const void*>(mesh),static_cast<const void*>(mat.get()),uv.stride!=0);
            if (auto known=materialIndex.find(key); known!=materialIndex.end()) {
                faceMaterials.insert(faceMaterials.end(),count/3,known->second);
                continue;
            }
            materialIndex[key]=uint32_t(materials.size());
            auto *pass=mat->getTechnique(0)->getPass(0);
            Material m{rgb(pass->getDiffuse()),rgb(pass->getSelfIllumination()),
                       float(spec["rayReflection"].toDouble()),float(spec["rayRoughness"].toDouble(.15))};
            m.scatter=float(spec["scatterDistance"].toDouble());
            if (uv.stride) {
                if (normalMaps) m.normalMap=texture(pass,"normal_map");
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
    V position(uint32_t id) const { return V(&positions[3*id]); }
    std::vector<float> cumulative;
    static float luminance(V c) { return c.dotProduct(V(.2126f,.7152f,.0722f)); }

    // Pick a triangle by emitted power, then a uniform point on its surface.
    // Diffuse continuation rays omit direct emission when using this estimator.
    V emitter(V origin,V n,Random &rng) const {
        const float target=rng.next()*cumulative.back();
        const auto it=std::upper_bound(cumulative.begin(),cumulative.end(),target);
        if (it==cumulative.end()) return V::ZERO;
        const size_t face=it-cumulative.begin();
        const auto i=indices.data()+face*3;
        const V a=position(i[0]),e=position(i[1])-a,f=position(i[2])-a;
        const float u=std::sqrt(rng.next()),v=rng.next();
        V to=a+(e*(1-v)+f*v)*u-origin;
        const float dist=to.normalise();
        const float cosine=n.dotProduct(to);
        if (dist<=2*eps || cosine<=0) return V::ZERO;
        Hit blocker;
        if (tree.intersect(vec(origin),vec(to),eps,dist-eps,blocker,int(face))) return V::ZERO;
        const auto color=materials[faceMaterials[face]].emission;
        const float alignment=std::abs(to.dotProduct(e.crossProduct(f).normalisedCopy()));
        // The surface-to-emitter segment crosses the medium like a lamp's
        // shadow ray, so it gets the same transmittance.
        const float shadow=transmittance(origin,to,dist,rng);
        return color*(shadow*cosine*alignment*cumulative.back()/(3.14159265f*dist*dist*luminance(color)));
    }

    Ogre::Vector2 uvAt(const Hit &hit) const {
        auto i=indices.data()+hit.face*3;
        return vertices[i[0]].uv*(1-hit.u-hit.v)+vertices[i[1]].uv*hit.u+vertices[i[2]].uv*hit.v;
    }
    static V baseAt(const Material &m,Ogre::Vector2 uv) {
        if (!m.albedo) return m.base;
        const V color=texel(m.albedo,uv);
        return m.base*color*color;
    }

    V normalAt(const Hit &hit,V direction) const {
        auto i=indices.data()+hit.face*3;
        V n=vertices[i[0]].normal*(1-hit.u-hit.v)+vertices[i[1]].normal*hit.u+vertices[i[2]].normal*hit.v;
        if (n.normalise()<eps) {
            const auto f=tree.faceNormal(hit.face);
            n=V(f.x,f.y,f.z);
        }
        const auto *map=materials[faceMaterials[hit.face]].normalMap;
        if (map) {
            const auto uv=vertices[i[0]].uv;
            const auto u=vertices[i[1]].uv-uv,v=vertices[i[2]].uv-uv;
            const float det=u.x*v.y-u.y*v.x;
            if (std::abs(det)>1e-8f) {
                const V e=position(i[1])-position(i[0]),f=position(i[2])-position(i[0]);
                V t=(e*v.y-f*u.y)/det;
                t-=n*t.dotProduct(n);
                if (t.normalise()>eps) {
                    V b=n.crossProduct(t);
                    if (b.dotProduct((f*u.x-e*v.x)/det)<0) b=-b;
                    const V local=texel(map,uv+u*hit.u+v*hit.v)*2-V::UNIT_SCALE;
                    const V mapped=t*local.x+b*local.y+n*local.z;
                    if (mapped.squaredLength()>eps) n=mapped.normalisedCopy();
                }
            }
        }
        return direction.dotProduct(n)>0 ? -n : n;
    }

    // Participating medium: the uniform scene density plus the optional grid.
    bool mediumActive() const { return density>0 || !volume.empty(); }
    static V sphere(Random &rng) {
        const float z=1-2*rng.next(), a=6.2831853f*rng.next(), r=std::sqrt(std::max(0.f,1-z*z));
        return V(r*std::cos(a),r*std::sin(a),z);
    }
    // Distance to the next real collision in [0,limit), or limit when none.
    // The uniform part is sampled analytically (one random number, as before);
    // the grid by Woodcock delta tracking inside its box only, and the nearer
    // collision wins (independent media). An exhausted budget inside the box
    // means an optically thick medium: collide there instead of escaping.
    float freeFlight(V o,V d,float limit,Random &rng) const {
        float best=limit;
        if (density>0) best=std::min(limit,-std::log(1-rng.next())/density);
        if (volume.empty()) return best;
        const float o3[3]={o.x,o.y,o.z}, d3[3]={d.x,d.y,d.z};
        float t0=0, t1=best;
        if (!volume.clip(o3,d3,t0,t1)) return best;
        const float majorant=volume.majorant();
        float t=t0;
        for (int step=0;step<4096;++step) {
            t+=-std::log(1-rng.next())/majorant;
            if (t>=t1) return best;
            const V p=o+d*t;
            if (rng.next()*majorant<volume.density(p.x,p.y,p.z)) return t;
        }
        return t;
    }
    // Transmittance over [0,dist]: analytic for the uniform part, ratio
    // tracking through the grid box. `uniform` false skips the uniform part
    // (directional lights never attenuated through the scene's uniform fog).
    float transmittance(V o,V d,float dist,Random &rng,bool uniform=true) const {
        float T=uniform && density>0 ? std::exp(-density*dist) : 1.f;
        if (volume.empty() || T<=0) return T;
        const float o3[3]={o.x,o.y,o.z}, d3[3]={d.x,d.y,d.z};
        float t0=0, t1=dist;
        if (!volume.clip(o3,d3,t0,t1)) return T;
        const float majorant=volume.majorant();
        float t=t0, sum=0;
        int steps=0;
        for (;steps<4096;++steps) {
            t+=-std::log(1-rng.next())/majorant;
            if (t>=t1) return T;
            const V p=o+d*t;
            const float sigma=volume.density(p.x,p.y,p.z);
            sum+=sigma;
            T*=1-sigma/majorant;
            if (T<1e-5f) return 0;
        }
        // Budget exhausted before t1: attenuate the rest by the mean density seen so far
        // rather than reporting the partial estimate as the whole segment.
        return T*std::exp(-sum/float(steps)*(t1-t));
    }

    // Isotropic scattering toward the lights. For a closed solid, require an exit
    // through the same material before tracing the remaining shadow segment in air.
    V scattered(V point,int solid,float extinction,Random &rng) const {
        V value=V::ZERO;
        for (const auto &l:lights) {
            V to=l.directional ? -l.direction : l.position-point;
            const float dist=l.directional ? 1e7f : to.normalise();
            if (!l.directional && (dist>l.range || dist<eps)) continue;
            float cone=1;
            if (l.outer>=-1)
                cone=std::clamp((-to.dotProduct(l.direction)-l.outer)/std::max(.0001f,l.inner-l.outer),0.f,1.f);
            if (!cone) continue;
            Hit boundary;
            float inside=0;
            if (solid>=0) {
                if (!tree.intersect(vec(point),vec(to),eps,dist,boundary)
                    || int(faceMaterials[boundary.face])!=solid) continue;
                inside=boundary.t;
            }
            if (tree.intersect(vec(point),vec(to),inside+eps,dist,boundary)) continue;
            const float att=l.directional ? 1.f : std::max(.001f,l.constant+dist*(l.linear+l.quadratic*dist));
            const float air=l.directional ? 0.f : dist-inside;
            if (volume.empty())
                value+=l.color*(cone*std::exp(-extinction*inside-density*air)/(12.5663706f*att));
            else
                value+=l.color*(cone*std::exp(-extinction*inside)
                                *transmittance(point+to*inside,to,dist-inside,rng,!l.directional)/(12.5663706f*att));
        }
        return value;
    }

    // One medium segment of a path, up to the surface `hit`. Per segment, one of
    // two unbiased estimators. If the path may still scatter, a real collision
    // scatters it (delta tracking: no collision means full weight to the
    // surface). Otherwise the historic estimator: light the collision point and
    // continue to the surface weighted by the transmittance.
    enum class Segment { Surface, Scattered, Escaped };
    Segment mediumSegment(V &origin,V &dir,Hit &hit,V &throughput,V &result,bool canScatter,Random &rng) const {
        const float t=freeFlight(origin,dir,hit.t,rng);
        if (t<hit.t) {
            result+=throughput*scattered(origin+dir*t,-1,0,rng);
            if (canScatter) {
                origin+=dir*t;
                dir=sphere(rng);
                if (tree.intersect(vec(origin),vec(dir),eps,1e7f,hit)) return Segment::Scattered;
                // Still inside the medium: the sky arrives through what remains of it.
                result+=throughput*environment(dir)*transmittance(origin,dir,1e7f,rng);
                return Segment::Escaped;
            }
        }
        if (!canScatter) throughput*=transmittance(origin,dir,hit.t,rng);
        return Segment::Surface;
    }

    // Random walk inside a closed scattering solid, after the first event at p
    // (which follows the view ray: the historic single scattering). Later events
    // scatter isotropically and lose the base colour each time. Returns the
    // light gathered by those later events, before the caller's weights.
    V solidWalk(V p,int solid,float scatter,V base,Random &rng) const {
        V walk=V::UNIT_SCALE, sum=V::ZERO;
        for (int step=1;step<scatterSteps;++step) {
            const V w=sphere(rng);
            Hit boundary;
            if (!tree.intersect(vec(p),vec(w),eps,1e7f,boundary)
                || int(faceMaterials[boundary.face])!=solid) break;
            const float s=-std::log(1-rng.next())*scatter;
            if (s>=boundary.t) break;
            p+=w*s;
            walk=walk*base;
            sum+=walk*scattered(p,solid,1/scatter,rng);
        }
        return sum;
    }

    // Lambertian next-event estimation and stochastic glossy/diffuse paths.
    V radiance(V origin,V dir,Hit hit,int depth,Random &rng) const {
        V throughput=V::UNIT_SCALE,result=V::ZERO;
        bool addEmission=true;
        int mediumBounces=volumeBounces;
        for (int d=0;d<depth;++d) {
            if (mediumActive()) {
                const auto segment=mediumSegment(origin,dir,hit,throughput,result,
                                                 mediumBounces>0 && d+1<depth,rng);
                if (segment!=Segment::Surface) {
                    --mediumBounces;
                    addEmission=true;
                    if (segment==Segment::Escaped) break;
                    continue;
                }
            }
            const Material &m=materials[faceMaterials[hit.face]];
            const V n=normalAt(hit,dir);
            origin+=dir*hit.t+n*eps;
            const auto uv=uvAt(hit);
            const V base=baseAt(m,uv);
            const auto mr=m.packed ? texel(m.packed,uv) : V(0,m.roughness,0);
            const float glossy=std::clamp(std::max(m.reflectivity,.04f+.96f*mr.z),0.f,1.f);
            V diffuse=base*(1-glossy);
            float diffuseWeight=1;  // a solid exit also halves diffuse continuation
            if (m.scatter>0) {
                Hit exit;
                const V start=origin-n*(2*eps);
                if (tree.intersect(vec(start),vec(dir),eps,1e7f,exit,hit.face)
                    && faceMaterials[exit.face]==faceMaterials[hit.face]) {
                    const int solid=int(faceMaterials[hit.face]);
                    const float t=-std::log(1-rng.next())*m.scatter;
                    if (t<exit.t) {
                        const V p=start+dir*t;
                        const V first=scattered(p,solid,1/m.scatter,rng);  // sequenced: both draw from rng
                        const V rest=solidWalk(p,solid,m.scatter,base,rng);
                        result+=throughput*diffuse*(first+rest)*.5f;
                    }
                    diffuse*=.5f;
                    diffuseWeight=.5f;
                }
            }
            const float rough=m.reflectivity>0 ? m.roughness : mr.y;
            const float alpha=std::max(.03f,rough*rough);
            const V f0=V::UNIT_SCALE*(.04f*(1-mr.z))+base*mr.z;
            const float nv=std::max(.001f,-n.dotProduct(dir));
            if (addEmission) result+=throughput*m.emission;
            addEmission=true;
            if (!cumulative.empty() && glossy<1 && d+1<depth)
                result+=throughput*diffuse*emitter(origin,n,rng);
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
                if (mediumActive()) cone*=transmittance(origin,to,distance,rng,!l.directional);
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
                addEmission=cumulative.empty();
                dir=rng.lobe(n,1);
                throughput=throughput*base*diffuseWeight;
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
    std::map<std::tuple<const void*,const void*,bool>,uint32_t> materialIndex;
    void refreshAnimation(Ogre::Entity *entity) {
        auto *states=entity->getAllAnimationStates();
        if (!states || !(entity->hasSkeleton() || entity->getMesh()->hasVertexAnimation())) return;
        if (softwareAnimated.insert(entity).second) entity->addSoftwareAnimationRequest(true);
        states->_notifyDirty();
        entity->_updateAnimation();
    }
    std::unique_ptr<RenderCore::Backend> accelerator;
    RenderCore::Scene gpu;
    std::map<const Ogre::Image*,RenderCore::UInt4> offsets;

    RenderCore::UInt4 atlas(const Ogre::Image *image) {
        if (!image) return {};
        auto existing=offsets.find(image);
        if (existing!=offsets.end()) return existing->second;
        const uint32_t w=image->getWidth(),h=image->getHeight();
        const size_t start=gpu.texels.size(),end=start+size_t(w)*h;
        if (end>128*1024*1024 || !w || !h) throw std::runtime_error("Unsupported texture atlas size");
        gpu.texels.resize(end);
        Ogre::PixelUtil::bulkPixelConversion(image->getPixelBox(),
            Ogre::PixelBox(w,h,1,Ogre::PF_BYTE_RGBA,gpu.texels.data()+start));
        return offsets[image]={uint32_t(start),w,h,0};
    }

    RenderCore::Status dispatch(const ModelTurntableRenderer::CameraShot &eye,float pixel,
                                int w,int h,bool full,int samples,int depth,
                                const std::function<bool()> &cancelled,std::vector<Sample> &film) {
        using namespace RenderCore;
        auto pack=[](V v,float a) { return Float4{v.x,v.y,v.z,a}; };
        gpu.vertices.clear();
        gpu.vertices.reserve(indices.size());
        for (size_t i:indices)
            gpu.vertices.push_back({positions[3*i],positions[3*i+1],positions[3*i+2],0});
        // The fourth position component is ignored by triangle intersection.
        for (size_t i=0;i<cumulative.size();++i) gpu.vertices[3*i].w=cumulative[i];
        gpu.normalsUV.clear();
        for (auto &v:vertices) {
            gpu.normalsUV.push_back(pack(v.normal,0));
            gpu.normalsUV.push_back({v.uv.x,v.uv.y,0,0});
        }
        gpu.triangles.clear();
        for (size_t i=0;i<indices.size();i+=3)
            gpu.triangles.push_back({indices[i],indices[i+1],indices[i+2],faceMaterials[i/3]});
        gpu.surfaces.clear();
        for (auto &m:materials)
            gpu.surfaces.push_back({pack(m.base,m.reflectivity),pack(m.emission,m.roughness),
                                    atlas(m.albedo),atlas(m.packed),atlas(m.normalMap),{m.scatter,0,0,0}});
        gpu.lights.clear();
        for (auto &l:lights)
            gpu.lights.push_back({pack(l.color,l.range),pack(l.position,l.constant),pack(l.direction,l.linear),
                                  {l.directional?1.f:0.f,l.inner,l.outer,l.quadratic}});
        const uint32_t width=hdr.getWidth();
        if (width && gpu.environment.empty()) {
            if (width>2048) throw std::runtime_error("Environment exceeds GPU atlas budget");
            gpu.environment.reserve(6ull*width*width);
            for (auto &face:faces) for (unsigned y=0;y<width;++y) for (unsigned x=0;x<width;++x)
                gpu.environment.push_back(pack(rgb(face.getColourAt(x,y,0)),0));
        }
        if (gpu.volume.empty()) volume.pack(gpu.volume);  // static for the whole job
        RenderCore::Camera camera{pack(eye.position,eye.nearClip),
            pack(eye.orientation*V::NEGATIVE_UNIT_Z,eye.farClip),pack(eye.orientation*V::UNIT_X,pixel),
            pack(eye.orientation*V::UNIT_Y,float(cumulative.size())),pack(sky,skyScale),
            {uint32_t(w),uint32_t(h),uint32_t(samples),uint32_t(depth)},
            {(full?1u:0u)|(adaptive?2u:0u),uint32_t(lights.size()),0,width},
            {density,float(scatterSteps),float(volumeBounces),0}};
        std::vector<Pixel> output;
        std::string reason;
        auto status=accelerator->trace(gpu,camera,output,cancelled,reason);
        if (status==Status::Cancelled) return status;
        if (status!=Status::Success || output.size()!=film.size()) throw std::runtime_error(reason);
        for (size_t i=0;i<film.size();++i) {
            auto c=output[i].colorDistance,n=output[i].normalSurface,a=output[i].albedo;
            if (!std::isfinite(c.x+c.y+c.z+c.w+n.x+n.y+n.z+n.w) || n.w< -1 || n.w>=materials.size())
                throw std::runtime_error("Invalid GPU sample");
            // Same rule as the kernel's sample count: a one-bounce zero-roughness
            // mirror is a single deterministic ray and must stay unfiltered.
            const bool mirror=n.w>=0 && !full && materials[size_t(n.w)].roughness<=.001f && depth==1;
            film[i]={{c.x,c.y,c.z},{n.x,n.y,n.z},{a.x,a.y,a.z},c.w,int(n.w),!mirror && samples>1};
        }
        return status;
    }
    void buildTree() {
        tree.build(positions.data(),int(vertices.size()),indices.data(),int(indices.size()));
    }
public:
    float density=0;
    bool adaptive=false,normalMaps=false,sampleLights=false;
    RenderCore::DenoiseMethod denoiseMethod=RenderCore::DenoiseMethod::Bilateral;
    RenderCore::VolumeGrid volume;  // optional heterogeneous medium on top of `density`
    int scatterSteps=1;             // random-walk events inside scattering solids (1 = single)
    int volumeBounces=0;            // medium scattering events per path (0 = single scattering)
    bool denoiseReported=false;
    void selectBackend(QString choice) {
        const QString overrideName=qEnvironmentVariable("QTMESH_TRACE_BACKEND");
        if (!overrideName.isEmpty()) choice=overrideName;
        std::string reason;
        accelerator=RenderCore::openBackend(choice.toStdString(),reason);
        fprintf(stderr,"QTMESH_TRACE_BACKEND %s %s\n",accelerator?accelerator->name().c_str():"cpu",reason.c_str());
    }
    void setEnvironment(const Ogre::TexturePtr &cube,float intensity) {
        if (!cube || cube->getNumFaces()!=6) return;
        cube->convertToImage(hdr);
        skyScale=intensity;
        for (unsigned i=0;i<6;++i) faces[i]=hdr.getPixelBox(i,0);
    }

    bool hasGeometry() const { return !indices.empty(); }
    // The traced materials carry no transparency: an instance faded (materialKeys
    // opacity) below half is left out of the trace, above half it stays opaque.
    static bool faded(Ogre::Entity *entity) {
        if (entity->getNumSubEntities()==0) return false;
        const auto material=entity->getSubEntity(0)->getMaterial();
        if (!material || material->getNumTechniques()==0 || material->getTechnique(0)->getNumPasses()==0) return false;
        return material->getTechnique(0)->getPass(0)->getDiffuse().a < .5f;
    }
    template<class Actors>
    bool snapshot(const Actors &actors,Ogre::SceneManager *sm) {
        vertices.clear(); positions.clear(); indices.clear(); faceMaterials.clear(); materials.clear(); lights.clear();
        materialIndex.clear();
        for (const auto &a:actors) for (auto *entity:a.meshes) {
            if (!entity->isVisible() || faded(entity)) continue;
            refreshAnimation(entity);
            if (!addMesh(entity,a.spec)) return false;
        }
        // Keyed visibility may hide every actor: that frame is background only.
        if (indices.empty()) return true;
        cumulative.clear();
        if (sampleLights) {
            float total=0;
            for (size_t face=0;face<faceMaterials.size();++face) {
                const float power=luminance(materials[faceMaterials[face]].emission);
                if (power>0) {
                    auto i=indices.data()+face*3;
                    V a=position(i[0]);
                    total+=.5f*power*(position(i[1])-a).crossProduct(position(i[2])-a).length();
                }
                cumulative.push_back(total);
            }
            if (!(total>0) || !std::isfinite(total)) cumulative.clear();
        }
        if (!accelerator) buildTree();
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
                const std::function<bool()> &cancelled) {
        const int w=frame.width(),h=frame.height(),stride=int(frame.bytesPerLine()/sizeof(float));
        auto *pixels=reinterpret_cast<float*>(frame.bits());
        const float pixel=2*std::tan(Ogre::Degree(eye.fovYDegrees*.5f).valueRadians())/h;
        std::vector<Sample> film(size_t(w)*h);
        if (accelerator) {
            try {
                if (dispatch(eye,pixel,w,h,full,samples,depth,cancelled,film)==RenderCore::Status::Cancelled)
                    return false;
            } catch (const std::exception &e) {
                fprintf(stderr,"QTMESH_TRACE_BACKEND cpu fallback: %s\n",e.what());
                accelerator.reset();
                gpu={};
                offsets.clear();
                std::fill(film.begin(),film.end(),Sample{});
                buildTree();
            }
        }
        if (!accelerator) {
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
                        float mean=0,variance=0;
                        int taken=0;
                        for (int s=0;s<count;++s) {
                            const V before=value;
                            if (full) value+=radiance(eye.position,dir,hit,depth+1,rng);
                            else {
                                const V r=m.roughness<=.001f ? mirror : rng.lobe(mirror,2.f/(m.roughness*m.roughness)-1);
                                Hit reflected;
                                if (r.dotProduct(n)>0 && tree.intersect(vec(start),vec(r),eps,1e7f,reflected,hit.face))
                                    value+=radiance(start,r,reflected,depth,rng)*m.reflectivity;
                            }
                            ++taken;
                            if (adaptive) {
                                const float delta=(value-before).dotProduct(V(.2126f,.7152f,.0722f))-mean;
                                mean+=delta/taken;
                                variance+=delta*delta*(taken-1)/taken;
                                const float tolerance=.002f+.02f*mean;
                                if (taken>=16 && variance<tolerance*tolerance*taken*(taken-1)) break;
                            }
                        }
                        film[y*w+x]={value/float(taken),n,full ? baseAt(m,uvAt(hit)) : V::ZERO,hit.t,
                                     int(faceMaterials[hit.face]),count>1};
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
        }
        // Denoise the traced contribution, then composite. Every method keeps
        // objects apart (surface id, distance, normal) and leaves deterministic
        // one-ray mirrors sharp; "filter" is the historic small bilateral.
        std::vector<RenderCore::DenoisePixel> guide(film.size());
        for (size_t i=0;i<film.size();++i) {
            const auto &s=film[i];
            auto &g=guide[i];
            for (int k=0;k<3;++k) { g.color[k]=s.light[k]; g.albedo[k]=s.albedo[k]; g.normal[k]=s.normal[k]; }
            g.distance=s.distance; g.surface=s.surface; g.filter=s.filter;
        }
        RenderCore::DenoiseReport report;
        if (!RenderCore::denoise(guide,w,h,denoiseMethod,{},cancelled,&report)) return false;
        if (!denoiseReported) {
            denoiseReported=true;
            fprintf(stderr,"QTMESH_TRACE_DENOISE %s %s\n",RenderCore::denoiseMethodId(report.used),report.note.c_str());
        }
        for (int y=0;y<h;++y) {
            if (y%16==0 && cancelled()) return false;
            for (int x=0;x<w;++x) {
                const auto &g=guide[size_t(y)*w+x];
                if (g.surface<0) continue;
                auto *p=pixels+y*stride+4*x;
                for (int k=0;k<3;++k) p[k]=(full ? 0.f : p[k])+g.color[k];
            }
        }
        return true;
    }
};
}
