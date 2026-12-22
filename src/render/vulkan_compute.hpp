// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gpu_compositor.hpp"
#include "private_driver.hpp"
#include "vulkan_timeline.hpp"
#include "compute_spv.h"
#include "kernel_layout.hpp"
#include "kernel_variants.hpp"
#include "spatial_footprint.hpp"
#include "reamier/point_registry.hpp"
#ifdef REAMIER_OCIO_GPU
#include "view_shader.hpp"
#endif
extern "C" {
#include <framework/mlt_factory.h>
#include <framework/mlt_filter.h>
#include <framework/mlt_profile.h>
#include <framework/mlt_version.h>
}
#include <deque>
#include <cstring>
#include <array>
namespace reamier::detail {
class Compute {
#ifdef _WIN32
    LoaderLease loader;
    PrivateDriver privateDriver;
#endif
    VkInstance instance{},sharedInstance{};
    PFN_vkGetPhysicalDeviceMemoryProperties2 getHeaps=nullptr;
    VkPhysicalDevice physical{};
    VkDevice device{};
    VkQueue queue{};
    using QueueLock=void (*)(void*,uint32_t,uint32_t);
    QueueLock lock{},unlock{};
    void* context{};
    uint32_t family{};
    bool pending=false, first_wait=true;
    // Lavapipe may defer native compilation until a pipeline's first submission.
    // Keep the original bounded first-use timeout until that submission retires.
    bool cold_batch=false;
    std::uint64_t cold_signal=0;
    // Renderer keeps the MLT factory alive until all worker resources are gone.
    bool borrow(){
#if LIBMLT_VERSION_MINOR >= 43
        auto profile=mlt_profile_init(nullptr);
        if(!profile) return false;
        auto filter=mlt_factory_filter(profile,"placebo.render",nullptr);
        if(filter) mlt_filter_close(filter);
        mlt_profile_close(profile);
        auto props=static_cast<mlt_properties>(mlt_properties_get_data(mlt_global_properties(),"placebo.vulkan",nullptr));
        if(!props || mlt_properties_get_int(props,"queue_compute_count")<1) return false;
        auto get=[&](const char* key){return mlt_properties_get_data(props,key,nullptr);};
        if(!get("lock_ctx")||!get("lock_queue")||!get("unlock_queue")||!get("device")||!get("phys_dev")) return false;
        context=get("lock_ctx");
        lock=reinterpret_cast<QueueLock>(get("lock_queue"));
        unlock=reinterpret_cast<QueueLock>(get("unlock_queue"));
        family=mlt_properties_get_int(props,"queue_compute_index");
        sharedInstance=static_cast<VkInstance>(get("instance"));
        physical=static_cast<VkPhysicalDevice>(get("phys_dev"));
        device=static_cast<VkDevice>(get("device"));
        vkGetPhysicalDeviceProperties(physical,&caps);
        // Use MLT's queue accessor. The publisher adapts vkGetDeviceQueue2
        // when libplacebo has enabled internally synchronized queues.
        auto getInstanceProc=reinterpret_cast<PFN_vkGetInstanceProcAddr>(get("get_proc_addr"));
        auto lookup=getInstanceProc && sharedInstance ?
            reinterpret_cast<PFN_vkGetDeviceProcAddr>(getInstanceProc(sharedInstance,"vkGetDeviceProcAddr")) :
            nullptr;
        if(!lookup) lookup=vkGetDeviceProcAddr;
        auto queue2=caps.apiVersion>=VK_API_VERSION_1_1 ?
            reinterpret_cast<PFN_vkGetDeviceQueue2>(lookup(device,"vkGetDeviceQueue2")) : nullptr;
        if(queue2) {
            VkDeviceQueueInfo2 info{};
            info.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_INFO_2;
            info.queueFamilyIndex=family;
            queue2(device,&info,&queue);
        } else vkGetDeviceQueue(device,family,0,&queue);
        if(!queue) throw GpuError("No shared Vulkan compute queue");
        auto features=get("features");
#ifdef REAMIER_GPU_TEST_HOOKS
        if(omit_shared_features_once.exchange(false)) features=nullptr;
#endif
        const auto extensions=static_cast<const char* const*>(get("dev_extensions"));
        const bool khr=timeline_extension(extensions,mlt_properties_get_int(props,"nb_dev_extensions"));
        waitTimeline=timeline_wait(device,lookup,caps.apiVersion>=VK_API_VERSION_1_2,khr,
                                   timeline_feature(features));
        return true;
#else
        return false;
#endif
    }
    VkCommandPool pool{};
    VkCommandBuffer cmd{},spare{};
    bool bank=false;
    VkDescriptorPool descriptors{};
    VkDescriptorSetLayout layout{};
    static constexpr unsigned capacity=64;
    VkDescriptorSet sets[2*capacity]{};
    unsigned count=0;
    GpuInfo* stats=nullptr;
    VkPipelineLayout pipelineLayout{};
    VkPipeline pipeline{};
    KernelVariants variants;
    std::array<VkPipeline,sizeof(point_effects)/sizeof(point_effects[0])> catalog{};
    VkPipeline effectPipeline(int key) {
        auto& cached=catalog[catalog_slot(p.depth_code)];
        if(cached) return cached;
        VkSpecializationMapEntry slot{0,0,sizeof(key)};
        VkSpecializationInfo params{1,&slot,sizeof(key),&key};
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        cp.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;
        cp.stage.module=shader;
        cp.stage.pName="main";
        cp.stage.pSpecializationInfo=&params;
        cp.layout=pipelineLayout;
        VkPipeline handle{};
        auto result=vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&handle);
        if(result!=VK_SUCCESS) {
            if(handle) vkDestroyPipeline(device,handle,nullptr);
            check(result);
        }
        cached=handle;
        return cached;
    }
    VkPipeline viewPipeline{};
    std::string viewKey;
    bool hasCube=false;
    VkShaderModule shader{};
    VkFence fence{};
    VkSemaphore timeline{};
    PFN_vkWaitSemaphores waitTimeline=nullptr;
    uint64_t issued=0, completed=0, lastUse[2]{};
    VkResult waitForSignal(uint64_t value,uint64_t timeout) const noexcept {
        VkSemaphoreWaitInfo wait{};
        wait.sType=VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
        wait.semaphoreCount=1;
        wait.pSemaphores=&timeline;
        wait.pValues=&value;
        return waitTimeline(device,&wait,timeout);
    }
    void waitUntil(uint64_t value) {
        if(bank_ready(value,completed)) return;
        check(waitForSignal(value,compute_wait_ns(stats->software,needs_warmup(first_wait,completed,cold_signal))));
        first_wait=false;
        stats->timeline_completed=completed=value;
        pending=pending_signal(issued,completed)!=0;
    }
    VkPhysicalDeviceProperties caps{};
    struct Buffer {
        VkBuffer buffer{};
        VkDeviceMemory memory{};
        void* mapped{};
        VkDeviceSize size{},allocation{};
        int format=4;
        bool referenced=false;
        uint32_t heap=VK_MAX_MEMORY_HEAPS;
    };
    std::deque<Buffer> buffers;
    // One persistently mapped, append-only parameter page per command bank.
    // IDs follow the last staging slot (204); allocation counts against vk.limit.
    static constexpr unsigned paramBase=205;
    std::size_t paramUsed[2]{};
    std::size_t pageSize() const {
        unsigned id=paramBase+unsigned(bank);
        return id<buffers.size()?std::size_t(buffers[id].size/sizeof(float)):0;
    }
    static void check(VkResult result) {
        if(result!=VK_SUCCESS) throw GpuError("Vulkan failure "+std::to_string(result));
    }
    void release(Buffer& b) {
        if(b.mapped) vkUnmapMemory(device,b.memory);
        vkDestroyBuffer(device,b.buffer,nullptr);
        vkFreeMemory(device,b.memory,nullptr);
        b={};
    }
public:
    Constants p{};
    std::uint64_t limit=RendererLimits::max_working_buffer_bytes;
    std::shared_ptr<void> presentation;
    bool windowed=false,auto_budget=false;
    Compute()=default;
    Compute(const Compute&)=delete;
    ~Compute(){
        presentation.reset();
        if(device){
            // A render can fail between submissions. Wait for our last
            // accepted signal only, without holding the shared queue lock.
            if(timeline) {
                if(auto target=pending_signal(issued,completed)) waitForSignal(target,UINT64_MAX);
            } else if(pending) vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX);
            vkDestroySemaphore(device,timeline,nullptr);
            for(auto& b:buffers) release(b);
            vkDestroyFence(device,fence,nullptr);
            vkDestroyCommandPool(device,pool,nullptr);
            variants.close();
            for(auto handle:catalog) if(handle) vkDestroyPipeline(device,handle,nullptr);
            vkDestroyPipeline(device,pipeline,nullptr);
            vkDestroyPipeline(device,viewPipeline,nullptr);
            vkDestroyShaderModule(device,shader,nullptr);
            vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
            vkDestroyDescriptorPool(device,descriptors,nullptr);
            vkDestroyDescriptorSetLayout(device,layout,nullptr);
            if(!context) vkDestroyDevice(device,nullptr);
        }
        if(instance) vkDestroyInstance(instance,nullptr);
    }
    void initialize(GpuInfo& info,bool software,bool force,bool surface=false){
        windowed=surface;
        stats=&info;
        if(surface || force || !borrow()){
            VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
            VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
            auto enumerate=reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
                vkGetInstanceProcAddr(nullptr,"vkEnumerateInstanceVersion"));
            uint32_t version=VK_API_VERSION_1_0;
            if(enumerate && enumerate(&version)==VK_SUCCESS && version>=VK_API_VERSION_1_1)
                app.apiVersion=version>=VK_API_VERSION_1_2?VK_API_VERSION_1_2:VK_API_VERSION_1_1;
            ic.pApplicationInfo=&app;
            const char* enabled[]={"VK_KHR_surface",
#ifdef _WIN32
                "VK_KHR_win32_surface"
#else
                "VK_KHR_xlib_surface"
#endif
            };
            if(surface){ic.enabledExtensionCount=2;ic.ppEnabledExtensionNames=enabled;}
#ifdef _WIN32
            if(force) privateDriver.attach(ic);
#endif
            check(vkCreateInstance(&ic,nullptr,&instance));
            uint32_t count=0;
            check(vkEnumeratePhysicalDevices(instance,&count,nullptr));
            std::vector<VkPhysicalDevice> devices(count);
            check(vkEnumeratePhysicalDevices(instance,&count,devices.data()));
            int best=0;
            for(auto candidate:devices){
                VkPhysicalDeviceProperties props;
                vkGetPhysicalDeviceProperties(candidate,&props);
                int rank=props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?3:
                    props.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU?2:
                    props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU?1:0;
                if(rank<=best || (force && rank!=1)) continue;
                vkGetPhysicalDeviceQueueFamilyProperties(candidate,&count,nullptr);
                std::vector<VkQueueFamilyProperties> families(count);
                vkGetPhysicalDeviceQueueFamilyProperties(candidate,&count,families.data());
                for(uint32_t i=0;i<count;i++) if((families[i].queueFlags&VK_QUEUE_COMPUTE_BIT) && (!surface || (families[i].queueFlags&VK_QUEUE_GRAPHICS_BIT))){
                    physical=candidate; family=i; caps=props; best=rank; break;
                }
            }
            if(!physical) throw GpuError("No Vulkan compute queue");
            float priority=1;
            VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
            qc.queueFamilyIndex=family; qc.queueCount=1; qc.pQueuePriorities=&priority;
            VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
            dc.queueCreateInfoCount=1; dc.pQueueCreateInfos=&qc;
            VkPhysicalDeviceTimelineSemaphoreFeatures features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES};
            const bool api=app.apiVersion>=VK_API_VERSION_1_2 && caps.apiVersion>=VK_API_VERSION_1_2;
            if(api) {
                VkPhysicalDeviceFeatures2 available{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
                available.pNext=&features;
                vkGetPhysicalDeviceFeatures2(physical,&available);
            }
            if(timeline_enabled(api,false,features.timelineSemaphore==VK_TRUE)) dc.pNext=&features;
            const char* swap="VK_KHR_swapchain";
            if(surface){dc.enabledExtensionCount=1;dc.ppEnabledExtensionNames=&swap;}
            check(vkCreateDevice(physical,&dc,nullptr,&device));
            waitTimeline=timeline_wait(device,vkGetDeviceProcAddr,api,false,dc.pNext!=nullptr);
            vkGetDeviceQueue(device,family,0,&queue);
            if(!queue) throw GpuError("No Vulkan compute queue");
        }
        info.vendor=std::to_string(caps.vendorID);
        info.renderer=caps.deviceName;
        info.version=std::to_string(VK_VERSION_MAJOR(caps.apiVersion))+"."+std::to_string(VK_VERSION_MINOR(caps.apiVersion));
        info.software=caps.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU;
        if(!device_allowed(info.software,force,software)) throw GpuError("Software Vulkan disabled");
        if(!info.software && caps.deviceType!=VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU &&
           caps.deviceType!=VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) throw GpuError("Unknown Vulkan device");
        info.shared=context!=nullptr;
        auto owner=context?sharedInstance:instance;
        uint32_t extensionCount=0;
        if(owner && caps.apiVersion>=VK_API_VERSION_1_1 &&
           vkEnumerateDeviceExtensionProperties(physical,nullptr,&extensionCount,nullptr)==VK_SUCCESS){
            std::vector<VkExtensionProperties> extensions(extensionCount);
            if(vkEnumerateDeviceExtensionProperties(physical,nullptr,&extensionCount,extensions.data())==VK_SUCCESS)
                for(const auto& ext:extensions)
                    if(!std::strcmp(ext.extensionName,VK_EXT_MEMORY_BUDGET_EXTENSION_NAME))
                        getHeaps=reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties2>(
                            vkGetInstanceProcAddr(owner,"vkGetPhysicalDeviceMemoryProperties2"));
        }
        refreshBudget();
        VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pc.queueFamilyIndex=family; pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        check(vkCreateCommandPool(device,&pc,nullptr,&pool));
        VkCommandBufferAllocateInfo ac{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ac.commandPool=pool; ac.commandBufferCount=1;
        check(vkAllocateCommandBuffers(device,&ac,&cmd));
        check(vkAllocateCommandBuffers(device,&ac,&spare));
        VkDescriptorSetLayoutBinding bindings[4]{};
        for(uint32_t i=0;i<4;i++) bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo lc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        lc.bindingCount=4; lc.pBindings=bindings;
        check(vkCreateDescriptorSetLayout(device,&lc,nullptr,&layout));
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,8*capacity};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dp.maxSets=2*capacity; dp.poolSizeCount=1; dp.pPoolSizes=&size;
        check(vkCreateDescriptorPool(device,&dp,nullptr,&descriptors));
        VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        sa.descriptorPool=descriptors; sa.descriptorSetCount=1; sa.pSetLayouts=&layout;
        for(auto& set:sets) check(vkAllocateDescriptorSets(device,&sa,&set));
        VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(PushConstants)};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount=1; pl.pSetLayouts=&layout; pl.pushConstantRangeCount=1; pl.pPushConstantRanges=&range;
        check(vkCreatePipelineLayout(device,&pl,nullptr,&pipelineLayout));
        VkShaderModuleCreateInfo sc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sc.codeSize=sizeof(reamier_shader); sc.pCode=reamier_shader;
        check(vkCreateShaderModule(device,&sc,nullptr,&shader));
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        cp.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT; cp.stage.module=shader; cp.stage.pName="main";
        cp.layout=pipelineLayout;
        check(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&pipeline));
        variants.initialize(device,cp,caps);
        // The device may be shared. The semaphore and its counter never are.
        if(waitTimeline) timeline=create_timeline(device,vkCreateSemaphore);
        info.timeline=timeline!=VK_NULL_HANDLE;
        if(!timeline) {
            VkFenceCreateInfo fc{};
            fc.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            check(vkCreateFence(device,&fc,nullptr,&fence));
        }
        info.hardware=!info.software; info.available=true;
    }
    void abandon(){
        drain();
        if(count) check(vkResetCommandBuffer(cmd,0));
        count=0; cold_batch=false;
    }
    void retry(){
        abandon();
        reset();
        ++stats->retries;
    }
    void uploaded(){ ++stats->uploads; }
    void reused(){ ++stats->node_hits; }
    void releaseNodes(){
        flush();
        for(unsigned i=160;i<178 && i<buffers.size();++i) release(buffers[i]);
    }
    void refreshBudget() {
        if(stats->budget_known && !auto_budget) return;
        VkPhysicalDeviceMemoryProperties mem{};
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
        if(getHeaps){
            VkPhysicalDeviceMemoryProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
            properties.pNext=&budget;
            getHeaps(physical,&properties);
            mem=properties.memoryProperties;
        } else vkGetPhysicalDeviceMemoryProperties(physical,&mem);
        uint32_t best=VK_MAX_MEMORY_HEAPS;
        for(uint32_t i=0;i<mem.memoryHeapCount;++i)
            if((mem.memoryHeaps[i].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) &&
               (best==VK_MAX_MEMORY_HEAPS || mem.memoryHeaps[i].size>mem.memoryHeaps[best].size)) best=i;
        memory::Heap current;
        current.kind=caps.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? memory::Kind::discrete :
                     caps.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? memory::Kind::integrated :
                     caps.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU ? memory::Kind::software : memory::Kind::unknown;
        if(best!=VK_MAX_MEMORY_HEAPS){
            current.total=mem.memoryHeaps[best].size;
            current.budget=budget.heapBudget[best];
            current.usage=budget.heapUsage[best];
            for(const auto& b:buffers) if(b.heap==best) current.owned+=b.allocation;
            // Drivers may not account immediately for recent allocations. No
            // reclaim credit beyond the amount the driver actually reports.
            current.owned=std::min(current.owned,current.usage);
        }
        if(auto_budget) limit=memory::gpu(current);
        stats->heap=current;stats->limit=limit;stats->budget_known=true;
    }
    bool pressured() const {
        if(!getHeaps || !used()) return false;
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
        VkPhysicalDeviceMemoryProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
        properties.pNext=&budget;
        getHeaps(physical,&properties);
        const auto& mem=properties.memoryProperties;
        for(unsigned i=0;i<mem.memoryHeapCount;++i)
            if((mem.memoryHeaps[i].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) &&
               budget.heapBudget[i] && !allow_local(budget.heapUsage[i],budget.heapBudget[i],0)) return true;
        return false;
    }
    void dropInputs(){
        flush();
        for(unsigned id:{6u,203u}) if(id<buffers.size()) release(buffers[id]);
    }
    void beginFrame(){
        drain();
        if(count) check(vkResetCommandBuffer(cmd,0));
        count=0;
        stats->node_hits=stats->uploads=stats->spills=stats->retries=0;
        stats->peak_bytes=used();
        stats->fused=stats->specialized=0;
        stats->views=stats->tiles=stats->storage_mask=stats->submissions=stats->dispatches=0;
    }
    void nextTile(){ ++stats->tiles; }
    bool prepareView(const Scene& scene,int src,Working dst){
#ifdef REAMIER_OCIO_GPU
        if(src!=4 || dst.space!=1 || scene.ocio_config.empty()) return false;
        namespace ocio=OCIO_NAMESPACE;
        auto config=ocio::Config::CreateFromFile(scene.ocio_config.c_str());
        auto processor=config->getProcessor("ACEScg",scene.ocio_display.c_str(),scene.ocio_view.c_str(),
                                            ocio::TRANSFORM_DIR_FORWARD)->getDefaultGPUProcessor();
        const std::string key=processor->getCacheID();
        if(viewPipeline && key==viewKey) return true;
        auto desc=ocio::GpuShaderDesc::CreateShaderDesc();
        desc->setLanguage(ocio::GPU_LANGUAGE_GLSL_4_0);
        desc->setFunctionName("applyView");
        processor->extractGpuShaderInfo(desc);
        std::string source=desc->getShaderText();
        std::vector<float> packed;
        if(!shader_view(src==4,dst.space==1,desc->getNumUniforms(),false) ||
           !bind_textures(*desc,source,packed)) return false;
        auto* lut=packed.empty()?nullptr:packed.data();
        auto binary=compile_view(source.c_str());
        if(binary.empty()) return false;
        flush();
        viewKey.clear();
        if(lut){
            auto bytes=packed.size()*sizeof(float);
            allocate(202,bytes);
            std::memcpy(data(202),lut,bytes);
        } else if(buffers.size()>202) release(buffers[202]);
        hasCube=lut!=nullptr;
        VkShaderModuleCreateInfo sc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sc.codeSize=binary.size()*sizeof(unsigned); sc.pCode=binary.data();
        VkShaderModule module{};
        check(vkCreateShaderModule(device,&sc,nullptr,&module));
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        cp.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT; cp.stage.module=module; cp.stage.pName="main";
        cp.layout=pipelineLayout;
        VkPipeline next{};
        auto result=vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&next);
        vkDestroyShaderModule(device,module,nullptr);
        check(result);
        vkDestroyPipeline(device,viewPipeline,nullptr);
        viewPipeline=next;
        viewKey=key;
        return true;
#else
        (void)scene; (void)src; (void)dst;
        return false;
#endif
    }
    void reset(){
        for(auto& b:buffers) release(b);
        buffers.clear();
        viewKey.clear(); hasCube=false;
    }
    VkDeviceSize used() const {
        VkDeviceSize total=0;
        for(const auto& b:buffers) total+=b.allocation;
        return total;
    }
    void allocate(unsigned id,VkDeviceSize bytes,int format=4,bool host=true){
        if(!bytes||bytes>caps.limits.maxStorageBufferRange) throw GpuCapacity("Vulkan storage range exceeded");
        if(id>=buffers.size()) buffers.resize(id+1);
        auto& b=buffers[id];
        if(b.size==bytes && (b.mapped||!host)){ b.format=format; return; }
        if(!can_reserve(used()-b.allocation,bytes,limit))
            throw GpuCapacity("Vulkan working buffer budget exceeded");
        if(wait_resource(count!=0,pending,b.referenced)) flush();
        release(b);
        VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bc.size=bytes; bc.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        check(vkCreateBuffer(device,&bc,nullptr,&b.buffer));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device,b.buffer,&req);
        if(!can_reserve(used(),req.size,limit)) {
            release(b);
            throw GpuCapacity("Aligned Vulkan allocation exceeds budget");
        }
        VkPhysicalDeviceMemoryProperties mem;
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
        if(getHeaps){
            VkPhysicalDeviceMemoryProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
            properties.pNext=&budget;
            getHeaps(physical,&properties);
            mem=properties.memoryProperties;
        } else vkGetPhysicalDeviceMemoryProperties(physical,&mem);
        constexpr auto flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        // Prefer device memory for intermediates. Retry compatible host memory on OOM.
        // On discrete devices prefer a separate system heap under pressure.
        // On UMA there may be only one compatible heap, so retry it last.
        for(int tier=0;tier<3;++tier)
        for(uint32_t i=0;i<mem.memoryTypeCount;i++){
            const auto& type=mem.memoryTypes[i];
            const auto heap=type.heapIndex;
            if(!(req.memoryTypeBits&(1u<<i))) continue;
            const bool local=(mem.memoryHeaps[heap].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)!=0;
            const bool coherent=(type.propertyFlags&flags)==flags;
            if(getHeaps && budget.heapBudget[heap] &&
               !allow_local(budget.heapUsage[heap],budget.heapBudget[heap],req.size)) continue;
            const bool preferred=local && (type.propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            if(host && !coherent) continue;
            const int order=host?int(local):preferred?0:(!local && coherent)?1:2;
            if(tier!=order) continue;
            VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ma.allocationSize=req.size; ma.memoryTypeIndex=i;
            VkDeviceMemory memory{};
            auto result=vkAllocateMemory(device,&ma,nullptr,&memory);
            if(result==VK_ERROR_OUT_OF_DEVICE_MEMORY || result==VK_ERROR_OUT_OF_HOST_MEMORY) continue;
            check(result);
            b.memory=memory;
            check(vkBindBufferMemory(device,b.buffer,b.memory,0));
            if(host) check(vkMapMemory(device,b.memory,0,bytes,0,&b.mapped));
            b.size=bytes; b.allocation=req.size; b.format=format; b.heap=heap;
            if(!host && !local) ++stats->spills;
            stats->peak_bytes=std::max<std::uint64_t>(stats->peak_bytes,used());
            return;
        }
        throw GpuCapacity("No compatible Vulkan heap available");
    }
    void* data(unsigned id){
        if(wait_resource(count!=0,pending,buffers.at(id).referenced)) flush();
        if(!buffers.at(id).mapped) throw GpuError("Unmapped Vulkan transfer");
        return buffers[id].mapped;
    }
    VulkanPreview preview(unsigned id){return {device,buffers.at(id).buffer,instance,physical,queue,family,windowed?&presentation:nullptr};}
    void dispatch(unsigned a,unsigned b,unsigned mask,unsigned target,int depth){
        const int key=catalog_key(p.operation,p.depth_code);
        const bool cold=key && !catalog[catalog_slot(p.depth_code)];
        auto selected=key ? effectPipeline(key) : (p.operation==11 ? viewPipeline : pipeline);
        if(flush_batch(count,capacity,false)) submitBatch();
        // Target reallocation can flush and change the recording bank.
        allocate(target,VkDeviceSize(p.canvas[0])*VkDeviceSize(p.canvas[1])*pixel_bytes(depth),depth,target>=200);
        const bool streamed=uses_parameter_stream(p.operation);
        const std::size_t n=streamed?p.values.size():0;
        if(streamed && (!n || n!=std::size_t(p.parameter_span[1]) || mask ||
                            n>caps.limits.maxStorageBufferRange/sizeof(float)))
            throw GpuCapacity("Invalid effect parameter span");
        if(n && count && paramUsed[bank] && !fits_stream(paramUsed[bank],n,pageSize()))
            submitBatch();
        if(!count) {
            // The fence path drains the preceding submission before switching
            // banks. Timeline waits target only this bank's last successful use.
            if(timeline) waitUntil(lastUse[bank]);
            paramUsed[bank]=stream_start(lastUse[bank],completed,paramUsed[bank]);
        }
        if(n) {
            const unsigned id=paramBase+unsigned(bank);
            auto& used=paramUsed[bank];
            if(!used) {
                if(id<buffers.size()) buffers[id].referenced=false;
                if(n>pageSize()) {
                    const auto words=std::max(n,std::min<std::size_t>(1024,limit/sizeof(float)/32));
                    allocate(id,words*sizeof(float),4,true);
                }
            }
            if(!fits_stream(used,n,pageSize())) throw GpuCapacity("Parameter page exhausted");
            std::memcpy(static_cast<float*>(buffers[id].mapped)+used,p.values.data(),n*sizeof(float));
            p.parameter_span[0]=int(used);
            used+=n;
            mask=id; // Binding 2 is mutually exclusive with the mask operation.
        }
        stats->storage_mask|=1u<<depth;
        ++stats->dispatches;
        auto set=sets[unsigned(bank)*capacity+count];
        unsigned ids[]={a,(p.operation==11 && hasCube)?202u:b,mask,target};
        VkDescriptorBufferInfo bi[4]{};
        for(int i=0;i<4;i++){
            auto& buf=buffers.at(ids[i]?ids[i]:target);
            buf.referenced=true;
            p.formats[i]=buf.format;
            bi[i]={buf.buffer,0,buf.size};
        }
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet=set; write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.descriptorCount=4; write.pBufferInfo=bi;
        vkUpdateDescriptorSets(device,1,&write,0,nullptr);
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        if(!count) check(vkBeginCommandBuffer(cmd,&begin));
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
        if(p.operation==11) ++stats->views;

        const unsigned code=unsigned(p.operation);
        if(code==13 || code==14) ++stats->fused;
        if(code>15 && code!=unsigned(spatial_dispatch)) {
            unsigned stages=(code&15)==chain_source?0:1;
            for(unsigned j=1;j<=max_points;++j) stages+=bool((code>>(4*j))&15);
            stages+=bool(code&terminal_over);
            stats->fused+=stages-1;
            if(stages>1) selected=variants.select(code,pipeline);
            if(selected!=pipeline) ++stats->specialized;
        }
        cold_batch|=cold;
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,selected);
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,0,1,&set,0,nullptr);
        vkCmdPushConstants(cmd,pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(PushConstants),static_cast<const PushConstants*>(&p));
        vkCmdDispatch(cmd,(unsigned(p.canvas[0])+7)/8,(unsigned(p.canvas[1])+7)/8,1);
        ++count;
    }
    void drain(){
        if(!pending) return;
        if(timeline) { waitUntil(issued); return; }
        check(vkWaitForFences(device,1,&fence,VK_TRUE,compute_wait_ns(stats->software,first_wait)));
        first_wait=false;
        pending=false;
    }
    void flush(){
        if(flush_batch(count,capacity,true)) submitBatch();
        drain();
        for(auto& b:buffers) b.referenced=false;
    }
    // Record into the spare command buffer while the queue executes the
    // previous one. Works on a borrowed device without timeline features.
    void submitBatch(){
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,nullptr,0,nullptr);
        check(vkEndCommandBuffer(cmd));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount=1; submit.pCommandBuffers=&cmd;
        VkTimelineSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
        const uint64_t value=signal_after(issued,true);
        if(timeline) {
            if(value==issued) throw GpuError("Vulkan timeline exhausted");
            signal.signalSemaphoreValueCount=1;
            signal.pSignalSemaphoreValues=&value;
            submit.pNext=&signal;
            submit.signalSemaphoreCount=1;
            submit.pSignalSemaphores=&timeline;
        } else {
            drain();
            check(vkResetFences(device,1,&fence));
        }
        if(context) lock(context,family,0);
        auto submitted=vkQueueSubmit(queue,1,&submit,timeline?VK_NULL_HANDLE:fence);
        if(context) unlock(context,family,0);
        if(timeline) issued=signal_after(issued,submitted==VK_SUCCESS);
        check(submitted);
        if(cold_batch) {
            if(timeline) cold_signal=issued;
            else first_wait=true;
            cold_batch=false;
        }
        if(timeline) lastUse[bank]=issued;
        pending=true;
        count=0; ++stats->submissions;
        std::swap(cmd,spare);
        bank=next_bank(bank);
    }
};
}
