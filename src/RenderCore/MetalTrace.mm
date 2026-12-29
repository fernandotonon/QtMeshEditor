#include "TraceBackend.h"
#import <Metal/Metal.h>
#import <Foundation/Foundation.h>
#include <algorithm>
#include <cstring>

namespace RenderCore {
static const char *source =
#include "TraceKernel.inc"
;

static std::string message(NSError *err) {
    return err ? err.localizedDescription.UTF8String : "Metal resource unavailable";
}

class Metal final : public Backend {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLComputePipelineState> pipeline;
    id<MTLBuffer> texels=nil, environment=nil;
    size_t textureCount=0;
    id<MTLAccelerationStructure> cached=nil;
    id<MTLBuffer> points=nil;
    unsigned refits=0;
    template<typename T>
    id<MTLBuffer> upload(const std::vector<T> &v) {
        const auto bytes=v.size()*sizeof(T);
        if (!bytes) return [device newBufferWithLength:16 options:MTLResourceStorageModeShared];
        if (bytes>device.maxBufferLength) return nil;
        return [device newBufferWithBytes:v.data() length:bytes options:MTLResourceStorageModeShared];
    }
public:
    explicit Metal(id<MTLDevice> gpu):device(gpu) {}
    std::string name() const override { return std::string("Metal/")+device.name.UTF8String; }
    bool initialize(std::string &error) {
        queue=[device newCommandQueue];
        NSError *err=nil;
        auto lib=[device newLibraryWithSource:[NSString stringWithUTF8String:source] options:nil error:&err];
        if (!lib || !queue) { error=message(err); return false; }
        auto fn=[lib newFunctionWithName:@"traceScene"];
        if (fn) pipeline=[device newComputePipelineStateWithFunction:fn error:&err];
        if (!pipeline) { error=message(err); return false; }
        return true;
    }

    Status trace(const Scene &s,const Camera &camera,std::vector<Pixel> &out,
                 const std::function<bool()> &cancelled,std::string &error) override {
        @autoreleasepool {
            if (@available(macOS 11.0,*)) {
                error="Metal allocation or dispatch failed";
                const auto &dims=camera.sizeSamplesDepth;
                const size_t count=size_t(dims.x)*dims.y;
                if (!count || count>device.maxBufferLength/sizeof(Pixel) || s.triangles.empty()) return Status::Unavailable;
                const size_t bytes=s.vertices.size()*sizeof(Float4);
                // Geometry is an unindexed triangle list so a constant byte count
                // preserves primitive slots even when object visibility changes.
                const bool compatible=cached && points.length==bytes;
                const bool unchanged=compatible && !std::memcmp(points.contents,s.vertices.data(),bytes);
                const bool refit=compatible && !unchanged && refits<32;
                if (!unchanged) points=upload(s.vertices);
                auto attrib=upload(s.normalsUV), triangles=upload(s.triangles);
                auto surfaces=upload(s.surfaces), lights=upload(s.lights), volume=upload(volumeBuffer(s));
                // Texture atlas is append-only for the lifetime of one scene.
                if (!texels || textureCount!=s.texels.size()) {
                    texels=upload(s.texels);
                    textureCount=s.texels.size();
                }
                if (!environment) environment=upload(s.environment);
                auto pixels=[device newBufferWithLength:count*sizeof(Pixel) options:MTLResourceStorageModeShared];
                if (!points || !attrib || !triangles || !surfaces || !lights || !texels || !environment || !pixels || !volume)
                    return Status::Unavailable;
                auto geom=[MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
                geom.vertexBuffer=points;
                geom.vertexStride=sizeof(Float4);
                geom.triangleCount=s.triangles.size();
                geom.opaque=YES;
                auto desc=[MTLPrimitiveAccelerationStructureDescriptor descriptor];
                desc.geometryDescriptors=@[geom];
                desc.usage=MTLAccelerationStructureUsageRefit;
                auto sizes=[device accelerationStructureSizesWithDescriptor:desc];
                if (!unchanged && !refit)
                    cached=[device newAccelerationStructureWithSize:sizes.accelerationStructureSize];
                auto accel=cached;
                const auto scratchSize=refit ? sizes.refitScratchBufferSize : sizes.buildScratchBufferSize;
                auto scratch=[device newBufferWithLength:std::max<NSUInteger>(unchanged ? 0 : scratchSize,16)
                                                 options:MTLResourceStorageModePrivate];
                if (!accel || !scratch) return Status::Unavailable;
                const unsigned rows=std::clamp(2000000u/dims.x/dims.z,1u,256u);
                for (unsigned y=0;y<dims.y;y+=rows) {
                    if (cancelled()) { cached=nil; return Status::Cancelled; }
                    @autoreleasepool {
                        auto cmd=[queue commandBuffer];
                        if (!y && !unchanged) {
                            auto build=[cmd accelerationStructureCommandEncoder];
                            if (!build) return Status::Unavailable;
                            if (refit) {
                                [build refitAccelerationStructure:accel descriptor:desc destination:nil
                                                    scratchBuffer:scratch scratchBufferOffset:0];
                                ++refits;
                            } else {
                                [build buildAccelerationStructure:accel descriptor:desc scratchBuffer:scratch scratchBufferOffset:0];
                                refits=0;
                            }
                            [build endEncoding];
                        }
                        auto enc=[cmd computeCommandEncoder];
                        if (!enc) return Status::Unavailable;
                        [enc setComputePipelineState:pipeline];
                        Camera c=camera;
                        c.modeLightsRowCube.z=y;
                        [enc setBytes:&c length:sizeof(c) atIndex:0];
                        [enc setAccelerationStructure:accel atBufferIndex:1];
                        [enc setBuffer:attrib offset:0 atIndex:2];
                        [enc setBuffer:triangles offset:0 atIndex:3];
                        [enc setBuffer:surfaces offset:0 atIndex:4];
                        [enc setBuffer:lights offset:0 atIndex:5];
                        [enc setBuffer:texels offset:0 atIndex:6];
                        [enc setBuffer:environment offset:0 atIndex:7];
                        [enc setBuffer:pixels offset:0 atIndex:8];
                        [enc setBuffer:points offset:0 atIndex:9];
                        [enc setBuffer:volume offset:0 atIndex:10];
                        [enc dispatchThreads:MTLSizeMake(dims.x,std::min(rows,dims.y-y),1)
                          threadsPerThreadgroup:MTLSizeMake(8,8,1)];
                        [enc endEncoding];
                        [cmd commit];
                        [cmd waitUntilCompleted];
                        if (cmd.status!=MTLCommandBufferStatusCompleted) {
                            error=message(cmd.error);
                            return Status::Unavailable;
                        }
                    }
                }
                auto data=static_cast<const Pixel*>(pixels.contents);
                out.assign(data,data+count);
                return Status::Success;
            }
            return Status::Unavailable;
        }
    }
};

std::unique_ptr<Backend> makeMetal(std::string &error) {
    @autoreleasepool {
        if (@available(macOS 11.0,*)) {
            auto device=MTLCreateSystemDefaultDevice();
            // Keep "no device" distinct from "no ray tracing": CI accepts only the
            // latter as an expected environment limit.
            if (!device) { error="No Metal device"; return {}; }
            if (device.supportsRaytracing) {
                auto backend=std::make_unique<Metal>(device);
                if (!backend->initialize(error)) return {};
                return backend;
            }
        }
        error="Metal ray tracing is unavailable on this device";
        return {};
    }
}
}
