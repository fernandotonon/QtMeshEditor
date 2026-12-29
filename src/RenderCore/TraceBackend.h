#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace RenderCore {
// The render worker owns all input buffers. Backends finish or cancel
// synchronously and only commit their output after a successful dispatch.
struct alignas(16) Float4 { float x,y,z,w; };
struct alignas(16) UInt4 { uint32_t x,y,z,w; };
struct Surface {
    Float4 baseReflection, emissionRoughness;
    UInt4 albedo, packed, normalMap;
    Float4 medium;
};
struct Lamp { Float4 colorRange, positionConstant, directionLinear, attenuation; };
struct Camera {
    Float4 originNear, forwardFar, rightPixel, up, sky;
    UInt4 sizeSamplesDepth, modeLightsRowCube;
    Float4 medium;  // x: uniform density, y: solid scatter steps, z: medium bounces, w: unused
};
struct Pixel { Float4 colorDistance, normalSurface, albedo; };  // albedo: first-hit base colour, denoiser guide
struct Scene {
    std::vector<Float4> vertices, normalsUV;
    std::vector<UInt4> triangles;
    std::vector<Surface> surfaces;
    std::vector<Lamp> lights;
    std::vector<uint32_t> texels;
    std::vector<Float4> environment;
    std::vector<Float4> volume;  // VolumeGrid::pack(): 3-element header, then densities
};
// The grid buffer a backend uploads: a scene without a grid still gets a zeroed
// header (scale 0 = no grid), never an uninitialised minimum-size buffer.
inline const std::vector<Float4> &volumeBuffer(const Scene &s) {
    static const std::vector<Float4> none(3,Float4{0,0,0,0});
    return s.volume.size()>=3 ? s.volume : none;
}
enum class Status { Success, Cancelled, Unavailable };
struct Backend {
    virtual ~Backend() = default;
    virtual std::string name() const = 0;
    virtual Status trace(const Scene&,const Camera&,std::vector<Pixel>&,
                         const std::function<bool()>&,std::string& error)=0;
};
#ifdef QTMESH_VULKAN_TRACE
std::unique_ptr<Backend> makeVulkan(std::string& error);
#endif
#ifdef QTMESH_METAL_TRACE
std::unique_ptr<Backend> makeMetal(std::string& error);
#endif
inline std::unique_ptr<Backend> openBackend(const std::string &choice,std::string &reason)
{
    reason.clear();
    if (choice=="vulkan") {
#ifdef QTMESH_VULKAN_TRACE
        return makeVulkan(reason);
#else
        reason="Vulkan ray queries were not compiled into this build";
        return {};
#endif
    }
    if (choice=="cpu") return {};
    if (choice!="auto" && choice!="metal") {
        reason="Unknown trace backend: "+choice;
        return {};
    }
#ifdef QTMESH_METAL_TRACE
    return makeMetal(reason);
#else
    reason="No automatic GPU tracer for this build";
    return {};
#endif
}
}
