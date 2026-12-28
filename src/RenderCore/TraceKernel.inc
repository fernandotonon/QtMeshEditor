R"MSL(
#ifdef __METAL_VERSION__
#include <metal_stdlib>
#include <metal_raytracing>
using namespace metal;
using namespace raytracing;
#define RNG thread uint &
#define MISS intersection_type::none
#define HIT auto
#define INTERSECT(r) query.intersect(r,scene)
#define SAMPLE(info,uv) texel(atlas,info,uv)
#define SKY(dir) skyColor(dir,cam,env)
#define VOLP device const float4 *vol,
#define VOLA vol,
#define OUTF thread float &
#else
#define uint4 uvec4
#define uint2 uvec2
#define uint3 uvec3
#define VOLP
#define VOLA
#define OUTF inout float
#define float4 vec4
#define float3 vec3
#define float2 vec2
#define constant const
#define RNG inout uint
#define M_PI_F 3.141592653589793
#define powr pow
#define saturate(x) clamp(x,0.f,1.f)
#define MISS 0u
#define HIT Hit
#define INTERSECT(r) intersectScene(r)
#define SAMPLE(info,uv) texel(info,uv)
#define SKY(dir) skyColor(dir)
#endif
struct Surface { float4 base, emission; uint4 albedo, mr, normalMap; float4 medium; };
struct Lamp { float4 color, position, direction, attenuation; };
struct Camera { float4 origin, forward, right, up, sky; uint4 dims, mode; float4 medium; };
struct Pixel { float4 color, normal, albedo; };
#ifndef __METAL_VERSION__
layout(local_size_x=8,local_size_y=8) in;
layout(push_constant) uniform Parameters { Camera cam; };
layout(binding=1) uniform accelerationStructureEXT scene;
layout(binding=2,std430) readonly buffer Attributes { vec4 attrs[]; };
layout(binding=3,std430) readonly buffer Triangles { uvec4 tri[]; };
layout(binding=4,std430) readonly buffer Materials { Surface mat[]; };
layout(binding=5,std430) readonly buffer Lights { Lamp lamps[]; };
layout(binding=6,std430) readonly buffer Texels { uint atlas[]; };
layout(binding=7,std430) readonly buffer Environment { vec4 env[]; };
layout(binding=8,std430) writeonly buffer Output { Pixel pixels[]; };
layout(binding=9,std430) readonly buffer Positions { vec4 points[]; };
layout(binding=10,std430) readonly buffer Volume { vec4 vol[]; };
struct ray { vec3 origin; vec3 direction; float nearT; float farT; };
struct Hit { uint type; uint primitive_id; vec2 triangle_barycentric_coord; float distance; };
Hit intersectScene(ray r) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q,scene,gl_RayFlagsOpaqueEXT,255,r.origin,r.nearT,r.direction,r.farT);
    while (rayQueryProceedEXT(q)) {}
    if (rayQueryGetIntersectionTypeEXT(q,true)==gl_RayQueryCommittedIntersectionNoneEXT)
        return Hit(0u,0u,vec2(0),0.f);
    return Hit(1u,uint(rayQueryGetIntersectionPrimitiveIndexEXT(q,true)),
               rayQueryGetIntersectionBarycentricsEXT(q,true),rayQueryGetIntersectionTEXT(q,true));
}
#endif
constant float epsilon=0.0001f;

float nextValue(RNG r) {
    r^=r<<13; r^=r>>17; r^=r<<5;
    return float(r>>8)*(1.f/16777216.f);
}
float3 lobe(float3 axis,float power,RNG rng) {
    float a=nextValue(rng)*6.2831853f;
    float c=pow(nextValue(rng),1.f/(power+1));
    float3 side=normalize(abs(axis.x)>abs(axis.z) ? float3(-axis.y,axis.x,0) : float3(0,-axis.z,axis.y));
    return axis*c+(side*cos(a)+cross(axis,side)*sin(a))*sqrt(max(0.f,1-c*c));
}
float3 sphereDir(RNG rng) {
    float z=1-2*nextValue(rng), a=6.2831853f*nextValue(rng), s=sqrt(max(0.f,1-z*z));
    return float3(s*cos(a),s*sin(a),z);
}
// Heterogeneous medium grid (RenderCore::VolumeGrid::pack layout). The header's
// min.w is the density scale (0 = no grid) and max.w the grid majorant.
float gridDensity(VOLP float3 p) {
    float4 lo=vol[0], hi=vol[1];
    if (lo.w<=0 || p.x<lo.x || p.y<lo.y || p.z<lo.z || p.x>hi.x || p.y>hi.y || p.z>hi.z) return 0;
    float3 n=vol[2].xyz;
    float3 u=(p-lo.xyz)/(hi.xyz-lo.xyz)*(n-1);
    uint3 i0=min(uint3(u),uint3(n)-2u);
    float3 f=u-float3(i0);
    uint nx=uint(n.x), ny=uint(n.y);
    float r=0;
    for (uint c=0u;c<8u;++c) {
        uint3 d=uint3(c&1u,(c>>1)&1u,(c>>2)&1u);
        float3 w=mix(1-f,f,float3(d));
        uint i=(i0.x+d.x)+nx*((i0.y+d.y)+ny*(i0.z+d.z));
        r+=w.x*w.y*w.z*vol[3u+i/4u][i%4u];
    }
    return lo.w*r;
}
bool gridClip(VOLP float3 o,float3 d,OUTF t0,OUTF t1) {
    float3 lo=vol[0].xyz, hi=vol[1].xyz;
    for (int a=0;a<3;++a) {
        if (abs(d[a])<1e-12f) {
            if (o[a]<lo[a] || o[a]>hi[a]) return false;
            continue;
        }
        float ta=(lo[a]-o[a])/d[a], tb=(hi[a]-o[a])/d[a];
        t0=max(t0,min(ta,tb));
        t1=min(t1,max(ta,tb));
    }
    return t0<t1;
}
// Analytic uniform part times ratio tracking through the grid box.
float transmittanceT(VOLP float density,float3 o,float3 d,float dist,bool withUniform,RNG rng) {
    float T=withUniform && density>0 ? exp(-density*dist) : 1.f;
    if (vol[0].w<=0 || T<=0) return T;
    float t0=0, t1=dist;
    if (!gridClip(VOLA o,d,t0,t1)) return T;
    float majorant=vol[1].w, t=t0, sum=0;
    for (int s=0;s<4096;++s) {
        t+=-log(1-nextValue(rng))/majorant;
        if (t>=t1) return T;
        float sigma=gridDensity(VOLA o+d*t);
        sum+=sigma;
        T*=1-sigma/majorant;
        if (T<1e-5f) return 0;
    }
    // Budget exhausted before t1: attenuate the rest by the mean density seen so far.
    return T*exp(-sum/4096.f*(t1-t));
}
// Distance to the next real collision in [0,limit), limit when none. The
// uniform part is sampled analytically; the grid by Woodcock delta tracking
// inside its box only, and the nearer of the two collisions wins (the media
// are independent). An exhausted budget inside the box means an optically
// thick medium: collide there rather than let the ray escape.
float freeFlightT(VOLP float density,float3 o,float3 d,float limit,RNG rng) {
    float best=limit;
    if (density>0) best=min(limit,-log(1-nextValue(rng))/density);
    if (vol[0].w<=0) return best;
    float t0=0, t1=best;
    if (!gridClip(VOLA o,d,t0,t1)) return best;
    float majorant=vol[1].w, t=t0;
    for (int s=0;s<4096;++s) {
        t+=-log(1-nextValue(rng))/majorant;
        if (t>=t1) return best;
        if (nextValue(rng)*majorant<gridDensity(VOLA o+d*t)) return t;
    }
    return t;
}
#ifdef __METAL_VERSION__
float3 texel(device const uchar4 *atlas,uint4 info,float2 uv) {
#else
float3 texel(uint4 info,float2 uv) {
#endif
    uint2 xy=min(uint2(fract(uv)*float2(info.yz)),info.yz-1);
#ifndef __METAL_VERSION__
    return unpackUnorm4x8(atlas[info.x+xy.y*info.y+xy.x]).xyz;
}
float3 skyColor(float3 d) {
#else
    return float3(atlas[info.x+xy.y*info.y+xy.x].xyz)/255.f;
}
float3 skyColor(float3 d,constant Camera &cam,device const float4 *env) {
#endif
    uint w=cam.mode.w;
    if (w==0u) return cam.sky.xyz;
    float3 a=abs(d);
    uint f;
    float2 uv;
    if (a.x>=a.y && a.x>=a.z) {
        f=d.x>0 ? 0u : 1u;
        uv=float2(-d.z/d.x,-d.y/a.x);
    } else if (a.y>=a.z) {
        f=d.y>0 ? 2u : 3u;
        uv=float2(d.x/a.y,d.z/d.y);
    } else {
        f=d.z>0 ? 4u : 5u;
        uv=float2(d.x/d.z,-d.y/a.z);
    }
    uint2 p=min(uint2((uv*.5f+.5f)*w),uint2(w-1));
    return env[(f*w+p.y)*w+p.x].xyz*cam.sky.w;
}
#ifndef __METAL_VERSION__
void main() {
    uint2 p=gl_GlobalInvocationID.xy;
    if (p.x>=cam.dims.x || p.y+cam.mode.z>=cam.dims.y) return;
#else
kernel void traceScene(constant Camera &cam [[buffer(0)]],
                       primitive_acceleration_structure scene [[buffer(1)]],
                       device const float4 *attrs [[buffer(2)]],
                       device const uint4 *tri [[buffer(3)]],
                       device const Surface *mat [[buffer(4)]],
                       device const Lamp *lamps [[buffer(5)]],
                       device const uchar4 *atlas [[buffer(6)]],
                       device const float4 *env [[buffer(7)]],
                       device Pixel *pixels [[buffer(8)]],
                       device const float4 *points [[buffer(9)]],
                       device const float4 *vol [[buffer(10)]],
                       uint2 p [[thread_position_in_grid]]) {
#endif
    p.y+=cam.mode.z;
    uint index=p.y*cam.dims.x+p.x;
    pixels[index].color=float4(0);
    pixels[index].normal=float4(0,0,0,-1);
    pixels[index].albedo=float4(0);
    float2 offset=(float2(p)+.5f-.5f*float2(cam.dims.xy))*cam.right.w;
    float3 aim=cam.forward.xyz+cam.right.xyz*offset.x-cam.up.xyz*offset.y;
    float scale=length(aim);
    ray primary=ray(cam.origin.xyz,aim/scale,cam.origin.w*scale,cam.forward.w*scale);
#ifdef __METAL_VERSION__
    intersector<triangle_data> query;
    query.assume_geometry_type(geometry_type::triangle);
#endif
    HIT first=INTERSECT(primary);
    if (first.type==MISS) return;
    uint id=first.primitive_id;
    uint surface=tri[id].w;
    Surface top=mat[surface];
    bool full=(cam.mode.x&1u)!=0u;
    uint emitters=uint(cam.up.w);
    if (!full && top.base.w<=0) return;
    uint rng=(index+1)*2654435761u;
    uint samples=!full && top.emission.w<=.001f && cam.dims.w==1 ? 1u : cam.dims.z;
    float3 sum=float3(0), primaryNormal=float3(0), primaryAlbedo=float3(0);
    float mean=0,variance=0;
    uint taken=0;
    for (uint s=0;s<samples;++s) {
        float3 before=sum;
        HIT hit=first;
        ray r=primary;
        bool addEmission=true;
        float3 throughput=float3(1);
        uint mediumBounces=uint(cam.medium.z);
        for (uint depth=0;depth<=cam.dims.w;++depth) {
            uint face=hit.primitive_id;
            uint4 ids=tri[face];
            Surface m=mat[ids.w];
            float2 b=hit.triangle_barycentric_coord;
            float3 weights=float3(1-b.x-b.y,b.x,b.y);
            float3 n=attrs[ids.x*2].xyz*weights.x+attrs[ids.y*2].xyz*b.x+attrs[ids.z*2].xyz*b.y;
            if (length(n)<epsilon) {
                float3 a=points[face*3].xyz;
                n=cross(points[face*3+1].xyz-a,points[face*3+2].xyz-a);
            }
            n=normalize(n);
            if (m.normalMap.y!=0u) {
                float2 uv=attrs[ids.x*2+1].xy;
                float2 uv1=attrs[ids.y*2+1].xy-uv,uv2=attrs[ids.z*2+1].xy-uv;
                float det=uv1.x*uv2.y-uv1.y*uv2.x;
                if (abs(det)>1e-8f) {
                    float3 a=points[face*3].xyz;
                    float3 e=points[face*3+1].xyz-a,f=points[face*3+2].xyz-a;
                    float3 t=(e*uv2.y-f*uv1.y)/det;
                    t-=n*dot(n,t);
                    if (length(t)>epsilon) {
                        t=normalize(t);
                        float3 bt=cross(n,t);
                        if (dot(bt,(f*uv1.x-e*uv2.x)/det)<0) bt=-bt;
                        float3 local=SAMPLE(m.normalMap,uv+uv1*b.x+uv2*b.y)*2-1;
                        float3 mapped=t*local.x+bt*local.y+n*local.z;
                        if (dot(mapped,mapped)>epsilon) n=normalize(mapped);
                    }
                }
            }
            if (dot(n,r.direction)>0) n=-n;
            if (depth==0) primaryNormal=n;
            float3 point=r.origin+r.direction*hit.distance+n*epsilon;
            float3 dir;
            if (!full && depth==0u) {
                float rough=m.emission.w;
                dir=reflect(r.direction,n);
                if (rough>.001f) dir=lobe(dir,2.f/(rough*rough)-1,rng);
                throughput*=m.base.w;
            } else {
                float2 uv=attrs[ids.x*2+1].xy*weights.x+attrs[ids.y*2+1].xy*b.x+attrs[ids.z*2+1].xy*b.y;
                float3 base=m.base.xyz;
                if (m.albedo.y!=0u) {
                    float3 c=SAMPLE(m.albedo,uv);
                    base*=c*c;
                }
                float3 mr=m.mr.y!=0u ? SAMPLE(m.mr,uv) : float3(0,m.emission.w,0);
                float glossy=clamp(max(m.base.w,.04f+.96f*mr.z),0.f,1.f);
                float3 diffuse=base*(1-glossy);
                if (depth==0u) primaryAlbedo=base;  // denoiser guide (path mode)
                float diffuseWeight=1;  // a solid exit also halves diffuse continuation
                float density=cam.medium.x;
                bool gridOn=vol[0].w>0;
                bool scatterAir=false;
                float3 scatterAt=float3(0);
                // First integrate the path in air, then sample the interior
                // of closed surfaces with a nonzero scattering distance.
                for (int layer=0;layer<2;++layer) {
                    bool solid=layer==1;
                    float radius=m.medium.x;
                    if (solid ? radius<=0 : (density<=0 && !gridOn)) continue;
                    float3 start=solid ? point-n*(2*epsilon) : r.origin;
                    float limit=hit.distance;
                    if (solid) {
                        HIT boundary=INTERSECT(ray(start,r.direction,epsilon,1e7f));
                        if (boundary.type==MISS || tri[boundary.primitive_id].w!=ids.w) continue;
                        limit=boundary.distance;
                        diffuse*=.5f;
                        diffuseWeight=.5f;
                    }
                    float extinction=solid ? 1/radius : density;
                    // Air: with bounces left a collision scatters the path (delta
                    // tracking); otherwise the historic single-scattering estimator.
                    bool canScatter=!solid && mediumBounces>0u && depth<cam.dims.w;
                    // Solids: a random walk, the first event along the view ray.
                    uint steps=solid ? max(1u,uint(cam.medium.y)) : 1u;
                    float3 walk=float3(1), p=start, w=r.direction;
                    for (uint step=0u;step<steps;++step) {
                        float t;
                        if (step>0u) {
                            w=sphereDir(rng);
                            HIT wall=INTERSECT(ray(p,w,epsilon,1e7f));
                            if (wall.type==MISS || tri[wall.primitive_id].w!=ids.w) break;
                            t=-log(1-nextValue(rng))/extinction;
                            if (t>=wall.distance) break;
                            walk*=base;
                        } else {
                            t=solid ? -log(1-nextValue(rng))/extinction
                                    : freeFlightT(VOLA density,start,r.direction,limit,rng);
                            if (t>=limit) break;
                        }
                        float3 samplePoint=p+w*t;
                        p=samplePoint;
                        for (uint j=0;j<cam.mode.y;++j) {
                            Lamp l=lamps[j];
                            bool directional=l.attenuation.x!=0;
                            float3 to=directional ? -l.direction.xyz : l.position.xyz-samplePoint;
                            float dist=directional ? 1e7f : length(to);
                            if (!directional && (dist>l.color.w || dist<epsilon)) continue;
                            if (!directional) to/=dist;
                            float cone=1;
                            if (l.attenuation.z>=-1)
                                cone=saturate((-dot(to,l.direction.xyz)-l.attenuation.z)/max(.0001f,l.attenuation.y-l.attenuation.z));
                            if (cone<=0) continue;
                            float inside=0;
                            if (solid) {
                                HIT boundary=INTERSECT(ray(samplePoint,to,epsilon,dist));
                                if (boundary.type==MISS || tri[boundary.primitive_id].w!=ids.w) continue;
                                inside=boundary.distance;
                            }
                            if (inside+epsilon>=dist) continue;
                            HIT occlusion=INTERSECT(ray(samplePoint,to,inside+epsilon,dist));
                            if (occlusion.type!=MISS) continue;
                            float att=directional ? 1.f : max(.001f,l.position.w+dist*(l.direction.w+l.attenuation.w*dist));
                            float air=directional ? 0.f : dist-inside;
                            float shadow=gridOn ? exp(-extinction*inside)*
                                transmittanceT(VOLA density,samplePoint+to*inside,to,dist-inside,!directional,rng)
                                : exp(-extinction*inside-density*air);
                            sum+=throughput*(solid ? diffuse*walk : float3(1))*l.color.xyz*(cone*shadow/(12.5663706f*att));
                        }
                        if (canScatter) { scatterAir=true; scatterAt=samplePoint; }
                    }
                    if (!solid && !canScatter)
                        throughput*=gridOn ? transmittanceT(VOLA density,r.origin,r.direction,limit,true,rng)
                                           : exp(-density*limit);
                    if (scatterAir) break;
                }
                if (scatterAir) {
                    --mediumBounces;
                    dir=sphereDir(rng);
                    r=ray(scatterAt,dir,epsilon,1e7f);
                    hit=INTERSECT(r);
                    addEmission=true;
                    if (hit.type==MISS) {
                        // Still inside the medium: the sky arrives through what remains of it.
                        sum+=throughput*SKY(dir)*transmittanceT(VOLA cam.medium.x,scatterAt,dir,1e7f,true,rng);
                        break;
                    }
                    continue;
                }
                float rough=m.base.w>0 ? m.emission.w : mr.y;
                float alpha=max(.03f,rough*rough), a2=alpha*alpha;
                float3 f0=.04f*(1-mr.z)+base*mr.z;
                float nv=max(.001f,-dot(n,r.direction));
                if (addEmission) sum+=throughput*m.emission.xyz;
                addEmission=true;
                if (emitters>0u && glossy<1 && depth<cam.dims.w) {
                    float total=points[(emitters-1)*3].w;
                    float target=nextValue(rng)*total;
                    uint lo=0u,hi=emitters;
                    while (lo<hi) {
                        uint mid=(lo+hi)/2u;
                        if (points[mid*3].w<=target) lo=mid+1u;
                        else hi=mid;
                    }
                    if (lo<emitters) {
                        float3 a=points[lo*3].xyz;
                        float3 e=points[lo*3+1].xyz-a,f=points[lo*3+2].xyz-a;
                        float u=sqrt(nextValue(rng));
                        float v=nextValue(rng);
                        float3 to=a+(e*(1-v)+f*v)*u-point;
                        float dist=length(to);
                        if (dist>2*epsilon && dot(n,to)>0) {
                            to/=dist;
                            HIT blocker=INTERSECT(ray(point,to,epsilon,dist-epsilon));
                            if (blocker.type==MISS || blocker.primitive_id==lo) {
                                float3 color=mat[tri[lo].w].emission.xyz;
                                float alignment=abs(dot(to,normalize(cross(e,f))));
                                float power=dot(color,float3(.2126f,.7152f,.0722f));
                                // Medium transmittance along the emitter segment, as for lamps.
                                float transmittance=transmittanceT(VOLA cam.medium.x,point,to,dist,true,rng);
                                sum+=throughput*diffuse*color*(transmittance*dot(n,to)*alignment*total/(M_PI_F*dist*dist*power));
                            }
                        }
                    }
                }
                for (uint j=0;j<cam.mode.y;++j) {
                    Lamp l=lamps[j];
                    bool directional=l.attenuation.x!=0;
                    float3 to=directional ? -l.direction.xyz : l.position.xyz-point;
                    float dist=directional ? 1e7f : length(to);
                    if (!directional && (dist>l.color.w || dist<epsilon)) continue;
                    if (!directional) to/=dist;
                    float cosine=dot(n,to);
                    if (cosine<=0) continue;
                    float cone=1;
                    if (l.attenuation.z>=-1) {
                        float k=-dot(to,l.direction.xyz)-l.attenuation.z;
                        if (k<0) continue;
                        cone=min(1.f,k/max(.0001f,l.attenuation.y-l.attenuation.z));
                    }
                    if (density>0 || gridOn) cone*=transmittanceT(VOLA density,point,to,dist,!directional,rng);
                    HIT shadow=INTERSECT(ray(point,to,epsilon,dist));
                    if (shadow.type!=MISS && shadow.primitive_id!=face) continue;
                    float att=directional ? 1.f : max(.001f,l.position.w+dist*(l.direction.w+l.attenuation.w*dist));
                    float3 h=normalize(to-r.direction);
                    float nh=saturate(dot(n,h)),den=nh*nh*(a2-1)+1;
                    float vis=.5f/(cosine*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(cosine*cosine*(1-a2)+a2));
                    float3 fresnel=f0+(1-f0)*powr(1-saturate(dot(to,h)),5.f);
                    sum+=throughput*(diffuse+fresnel*(a2*vis/(den*den)))*l.color.xyz*(cone*cosine/(M_PI_F*att));
                }
                if (depth==cam.dims.w) break;
                if (nextValue(rng)<glossy) {
                    dir=reflect(r.direction,n);
                    if (rough>.001f) dir=lobe(dir,2.f/max(1e-6f,rough*rough)-1,rng);
                    throughput*=1-mr.z+base*mr.z;
                } else {
                    addEmission=emitters==0u;
                    dir=lobe(n,1,rng);
                    throughput*=base*diffuseWeight;
                }
            }
            if (dot(dir,n)<=0) break;
            r=ray(point,dir,epsilon,1e7f);
            hit=INTERSECT(r);
            if (hit.type==MISS) {
                if (full || depth>0) sum+=throughput*SKY(dir);
                break;
            }
            if (hit.primitive_id==face) break;
        }
        ++taken;
        if ((cam.mode.x&2u)!=0u) {
            float delta=dot(sum-before,float3(.2126f,.7152f,.0722f))-mean;
            mean+=delta/taken;
            variance+=delta*delta*(taken-1)/taken;
            float tolerance=.002f+.02f*mean;
            if (taken>=16 && variance<tolerance*tolerance*taken*(taken-1)) break;
        }
    }
    pixels[index].color=float4(sum/float(taken),first.distance);
    pixels[index].normal=float4(primaryNormal,float(surface));
    pixels[index].albedo=float4(primaryAlbedo,0);
}
)MSL"
