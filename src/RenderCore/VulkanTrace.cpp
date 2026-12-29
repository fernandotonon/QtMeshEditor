// Optional Vulkan 1.2 ray queries. Vulkan-Hpp loads the system loader lazily.
#include "TraceBackend.h"
#include <vulkan/vulkan_raii.hpp>
#include "TraceSpirv.h"
#include <algorithm>
#include <cstring>

namespace RenderCore {
namespace {
namespace R=vk::raii;
using Usage=vk::BufferUsageFlagBits;
using Memory=vk::MemoryPropertyFlagBits;
using Descriptor=vk::DescriptorType;
using Stage=vk::PipelineStageFlagBits;
using Access=vk::AccessFlagBits;
using AS=vk::AccelerationStructureTypeKHR;

struct Buffer {
    R::DeviceMemory memory{nullptr};
    R::Buffer buffer{nullptr};
    vk::DeviceAddress address=0;
    vk::DeviceSize size=0;
};
struct Structure {
    Buffer storage;
    R::AccelerationStructureKHR handle{nullptr};
};

class Vulkan final : public Backend {
    R::Context context;
    R::Instance instance{nullptr};
    R::PhysicalDevice gpu{nullptr};
    R::Device device{nullptr};
    R::Queue queue{nullptr};
    R::CommandPool pool{nullptr};
    R::DescriptorSetLayout layout{nullptr};
    R::PipelineLayout pipelineLayout{nullptr};
    R::Pipeline pipeline{nullptr};
    uint32_t alignment=0;
    std::string label;

    Buffer allocate(vk::DeviceSize bytes,vk::BufferUsageFlags usage,bool shared,const void *source=nullptr) {
        Buffer b;
        b.size=std::max<vk::DeviceSize>(bytes,16);
        if ((usage & Usage::eStorageBuffer) && b.size>gpu.getProperties().limits.maxStorageBufferRange)
            throw std::runtime_error("Vulkan storage buffer exceeds device limits");
        b.buffer=R::Buffer(device,vk::BufferCreateInfo({},b.size,usage|Usage::eShaderDeviceAddress));
        auto req=b.buffer.getMemoryRequirements();
        auto props=gpu.getMemoryProperties();
        const auto flags=shared ? Memory::eHostVisible|Memory::eHostCoherent : vk::MemoryPropertyFlags(Memory::eDeviceLocal);
        uint32_t i=0;
        for (;i<props.memoryTypeCount;++i)
            if ((req.memoryTypeBits&(1u<<i)) && (props.memoryTypes[i].propertyFlags&flags)==flags) break;
        if (i==props.memoryTypeCount) throw std::runtime_error("Vulkan memory type unavailable");
        vk::MemoryAllocateFlagsInfo info(vk::MemoryAllocateFlagBits::eDeviceAddress);
        b.memory=R::DeviceMemory(device,vk::MemoryAllocateInfo(req.size,i,&info));
        b.buffer.bindMemory(*b.memory,0);
        b.address=device.getBufferAddress(vk::BufferDeviceAddressInfo(*b.buffer));
        if (source && bytes) {
            std::memcpy(b.memory.mapMemory(0,bytes),source,bytes);
            b.memory.unmapMemory();
        }
        return b;
    }
    template<class T> Buffer upload(const std::vector<T>& v,vk::BufferUsageFlags usage=Usage::eStorageBuffer) {
        return allocate(v.size()*sizeof(T),usage,true,v.data());
    }

    template<class F> void submit(F record) {
        auto commands=device.allocateCommandBuffers({*pool,vk::CommandBufferLevel::ePrimary,1});
        auto &cmd=commands.front();
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        record(cmd);
        cmd.end();
        vk::SubmitInfo submission;
        submission.setCommandBuffers(*cmd);
        queue.submit(submission);
        queue.waitIdle();
    }
    Structure build(AS type,const vk::AccelerationStructureGeometryKHR &geometry,uint32_t count) {
        vk::AccelerationStructureBuildGeometryInfoKHR info;
        info.setType(type).setGeometries(geometry).setMode(vk::BuildAccelerationStructureModeKHR::eBuild);
        auto sizes=device.getAccelerationStructureBuildSizesKHR(vk::AccelerationStructureBuildTypeKHR::eDevice,info,count);
        Structure result;
        result.storage=allocate(sizes.accelerationStructureSize,Usage::eAccelerationStructureStorageKHR,false);
        result.handle=R::AccelerationStructureKHR(device,vk::AccelerationStructureCreateInfoKHR(
            {},*result.storage.buffer,0,sizes.accelerationStructureSize,type));
        auto scratch=allocate(sizes.buildScratchSize+alignment,Usage::eStorageBuffer,false);
        info.dstAccelerationStructure=*result.handle;
        info.scratchData.deviceAddress=(scratch.address+alignment-1)&~vk::DeviceAddress(alignment-1);
        vk::AccelerationStructureBuildRangeInfoKHR range(count);
        const auto *ptr=&range;
        submit([&](const R::CommandBuffer &cmd) {
            cmd.buildAccelerationStructuresKHR(info,ptr);
            vk::MemoryBarrier barrier(Access::eAccelerationStructureWriteKHR,Access::eAccelerationStructureReadKHR);
            cmd.pipelineBarrier(Stage::eAccelerationStructureBuildKHR,
                Stage::eAccelerationStructureBuildKHR|Stage::eComputeShader,{},barrier,{},{});
        });
        return result;
    }
public:
    std::string name() const override { return label; }
    Vulkan() {
        vk::ApplicationInfo app("QtMesh Studio",1,nullptr,0,VK_API_VERSION_1_2);
        instance=R::Instance(context,vk::InstanceCreateInfo({},&app));
        const char *required[]={VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
            VK_KHR_RAY_QUERY_EXTENSION_NAME,VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME};
        for (auto &physical:instance.enumeratePhysicalDevices()) {
            auto props=physical.getProperties();
            if (props.apiVersion<VK_API_VERSION_1_2 || props.limits.maxPerStageDescriptorStorageBuffers<9) continue;
            auto extensions=physical.enumerateDeviceExtensionProperties();
            bool supported=true;
            for (auto ext:required)
                supported &= std::any_of(extensions.begin(),extensions.end(),
                    [&](auto &e){return !std::strcmp(ext,e.extensionName);});
            if (!supported) continue;
            auto features=physical.getFeatures2<vk::PhysicalDeviceFeatures2,vk::PhysicalDeviceBufferDeviceAddressFeatures,
                vk::PhysicalDeviceAccelerationStructureFeaturesKHR,vk::PhysicalDeviceRayQueryFeaturesKHR>();
            if (!features.get<vk::PhysicalDeviceBufferDeviceAddressFeatures>().bufferDeviceAddress ||
                !features.get<vk::PhysicalDeviceAccelerationStructureFeaturesKHR>().accelerationStructure ||
                !features.get<vk::PhysicalDeviceRayQueryFeaturesKHR>().rayQuery) continue;
            auto families=physical.getQueueFamilyProperties();
            uint32_t family=0;
            while (family<families.size() && !(families[family].queueFlags&vk::QueueFlagBits::eCompute)) ++family;
            if (family==families.size()) continue;
            const float priority=1;
            vk::DeviceQueueCreateInfo qi({},family,1,&priority);
            vk::PhysicalDeviceRayQueryFeaturesKHR query(true);
            vk::PhysicalDeviceAccelerationStructureFeaturesKHR accel;
            accel.setAccelerationStructure(true).setPNext(&query);
            vk::PhysicalDeviceBufferDeviceAddressFeatures address;
            address.setBufferDeviceAddress(true).setPNext(&accel);
            vk::DeviceCreateInfo di;
            di.setQueueCreateInfos(qi).setPEnabledExtensionNames(required).setPNext(&address);
            device=R::Device(physical,di);
            gpu=physical;
            queue=device.getQueue(family,0);
            pool=R::CommandPool(device,vk::CommandPoolCreateInfo({},family));
            label=std::string("Vulkan/")+props.deviceName.data();
            alignment=gpu.getProperties2<vk::PhysicalDeviceProperties2,vk::PhysicalDeviceAccelerationStructurePropertiesKHR>()
                .get<vk::PhysicalDeviceAccelerationStructurePropertiesKHR>().minAccelerationStructureScratchOffsetAlignment;
            break;
        }
        if (!*device) throw std::runtime_error("Vulkan ray queries unavailable");
        std::vector<vk::DescriptorSetLayoutBinding> bindings;
        for (unsigned i=1;i<=10;++i)
            bindings.emplace_back(i,i==1?Descriptor::eAccelerationStructureKHR:Descriptor::eStorageBuffer,1,vk::ShaderStageFlagBits::eCompute);
        layout=R::DescriptorSetLayout(device,vk::DescriptorSetLayoutCreateInfo({},bindings));
        vk::PushConstantRange range(vk::ShaderStageFlagBits::eCompute,0,sizeof(Camera));
        pipelineLayout=R::PipelineLayout(device,vk::PipelineLayoutCreateInfo({},*layout,range));
        R::ShaderModule shader(device,vk::ShaderModuleCreateInfo({},sizeof(qtmeshShader),qtmeshShader));
        vk::PipelineShaderStageCreateInfo stage({},vk::ShaderStageFlagBits::eCompute,*shader,"main");
        pipeline=R::Pipeline(device,nullptr,vk::ComputePipelineCreateInfo({},stage,*pipelineLayout));
    }
    Status trace(const Scene &s,const Camera &camera,std::vector<Pixel> &out,
                 const std::function<bool()> &cancelled,std::string &) override {
        const auto dims=camera.sizeSamplesDepth;
        const size_t count=size_t(dims.x)*dims.y;
        if (cancelled()) return Status::Cancelled;
        auto points=upload(s.vertices,Usage::eStorageBuffer|Usage::eAccelerationStructureBuildInputReadOnlyKHR);
        vk::AccelerationStructureGeometryTrianglesDataKHR triangles;
        triangles.setVertexFormat(vk::Format::eR32G32B32Sfloat).setVertexStride(sizeof(Float4))
                 .setMaxVertex(uint32_t(s.vertices.size()-1)).setIndexType(vk::IndexType::eNoneKHR);
        triangles.vertexData.deviceAddress=points.address;
        vk::AccelerationStructureGeometryKHR geometry;
        geometry.setGeometryType(vk::GeometryTypeKHR::eTriangles).setFlags(vk::GeometryFlagBitsKHR::eOpaque);
        geometry.geometry.triangles=triangles;
        auto mesh=build(AS::eBottomLevel,geometry,uint32_t(s.triangles.size()));
        vk::AccelerationStructureInstanceKHR item;
        for (unsigned i=0;i<3;++i) item.transform.matrix[i][i]=1;
        item.mask=255;
        item.accelerationStructureReference=device.getAccelerationStructureAddressKHR(
            vk::AccelerationStructureDeviceAddressInfoKHR(*mesh.handle));
        auto instances=allocate(sizeof(item),Usage::eAccelerationStructureBuildInputReadOnlyKHR,true,&item);
        geometry.geometryType=vk::GeometryTypeKHR::eInstances;
        geometry.geometry.instances=vk::AccelerationStructureGeometryInstancesDataKHR();
        geometry.geometry.instances.data.deviceAddress=instances.address;
        auto scene=build(AS::eTopLevel,geometry,1);
        Buffer buffers[]={upload(s.normalsUV),upload(s.triangles),upload(s.surfaces),upload(s.lights),
                          upload(s.texels),upload(s.environment),allocate(count*sizeof(Pixel),Usage::eStorageBuffer,true),std::move(points),
                          upload(volumeBuffer(s))};
        vk::DescriptorPoolSize sizes[]={{Descriptor::eStorageBuffer,9},{Descriptor::eAccelerationStructureKHR,1}};
        R::DescriptorPool descriptors(device,vk::DescriptorPoolCreateInfo(vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,1,sizes));
        auto sets=device.allocateDescriptorSets(vk::DescriptorSetAllocateInfo(*descriptors,*layout));
        auto set=*sets.front();
        vk::WriteDescriptorSetAccelerationStructureKHR as(*scene.handle);
        vk::WriteDescriptorSet write(set,1,0,1,Descriptor::eAccelerationStructureKHR);
        write.pNext=&as;
        device.updateDescriptorSets(write,{});
        for (unsigned i=0;i<9;++i) {
            vk::DescriptorBufferInfo data(*buffers[i].buffer,0,buffers[i].size);
            device.updateDescriptorSets(vk::WriteDescriptorSet(set,i+2,0,1,Descriptor::eStorageBuffer,nullptr,&data),{});
        }
        const unsigned rows=8*std::clamp(125000u/dims.x/dims.z,1u,32u);
        for (unsigned y=0;y<dims.y;y+=rows) {
            if (cancelled()) return Status::Cancelled;
            submit([&](const R::CommandBuffer &cmd) {
                Camera c=camera;
                c.modeLightsRowCube.z=y;
                cmd.bindPipeline(vk::PipelineBindPoint::eCompute,*pipeline);
                cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute,*pipelineLayout,0,set,{});
                cmd.pushConstants<Camera>(*pipelineLayout,vk::ShaderStageFlagBits::eCompute,0,c);
                cmd.dispatch((dims.x+7)/8,(std::min(rows,dims.y-y)+7)/8,1);
                cmd.pipelineBarrier(Stage::eComputeShader,Stage::eHost,{},
                    vk::MemoryBarrier(Access::eShaderWrite,Access::eHostRead),{},{});
            });
        }
        out.resize(count);
        std::memcpy(out.data(),buffers[6].memory.mapMemory(0,count*sizeof(Pixel)),count*sizeof(Pixel));
        buffers[6].memory.unmapMemory();
        return Status::Success;
    }
};
}
std::unique_ptr<Backend> makeVulkan(std::string &error) {
    try { return std::make_unique<Vulkan>(); }
    catch (const std::exception &e) { error=e.what(); return {}; }
}
}
