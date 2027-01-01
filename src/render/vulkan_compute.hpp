// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/viewer_perf.hpp"
#include "reamier/raw_policy.hpp"
#include "reamier/scrub_policy.hpp"
#include <map>
#include "reamier/vulkan_heap_quota.hpp"
#include <cassert>
#include "gpu_compositor.hpp"
#include "private_driver.hpp"
#include "vulkan_timeline.hpp"
#include "viewer_resident_policy.hpp"
#include "reamier/native_coverage.hpp"
#include "viewer_ram_policy.hpp"
#include "compute_spv.h"
#include "kernel_layout.hpp"
#include "effect_pipelines.hpp"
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
#include <atomic>
#include <deque>
#include <cstring>
#include <array>
namespace reamier::detail {
#if defined(REAMIER_GPU_TEST_HOOKS)
inline std::atomic<bool> hold_ram_fence_probe{false};
#endif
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
    EffectPipelines effects;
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
        {
            perf::Scope wait_cpu(perf::Stage::gpu_wait_cpu);
            check(waitForSignal(value,compute_wait_ns(stats->software,needs_warmup(first_wait,completed,cold_signal))));
        }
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
        gpu_memory::Lease heap_charge;
        preview_ram::Lease host_charge;
        Buffer()=default;
        Buffer(Buffer&& b) noexcept { *this=std::move(b); }
        Buffer& operator=(Buffer&& b) noexcept {
            if(this==&b)return *this;
            assert(!buffer && !memory);
            buffer=std::exchange(b.buffer,{});
            memory=std::exchange(b.memory,{});
            mapped=std::exchange(b.mapped,nullptr);
            size=std::exchange(b.size,0);allocation=std::exchange(b.allocation,0);
            format=std::exchange(b.format,4);referenced=std::exchange(b.referenced,false);
            heap_charge=std::move(b.heap_charge);host_charge=std::move(b.host_charge);
            return *this;
        }
    };
    std::deque<Buffer> buffers;
    // One transfer-only backing store for the working-space background.
    // It never aliases recursive scratch slots or display history.
    Buffer prefix{};
    // Only complete images from a drained submission are published. A
    // growing prefix has an ordered, gap-free set of valid interior rows.
    struct RawEntry {
        Buffer image;
        VkDeviceSize written{};
        std::uint64_t use{};
        bool ready=false;
    };
    std::map<std::string,RawEntry> raw;
    // Only recursive compositor slots 1..155 can borrow an immutable plane.
    // The map owns its storage, pinned by RawEntry::use for this whole frame.
    std::array<Buffer*,156> raw_inputs{};
    Buffer& input(unsigned id) {
        if(id<raw_inputs.size() && raw_inputs[id])return *raw_inputs[id];
        return buffers.at(id);
    }
    std::uint64_t raw_epoch=0,raw_limit=0,raw_bytes=0;
    bool raw_enabled=false;
    // Only the compositor owner may mutate these allocations. #84's short
    // presentation reservation prevents a competing queue user from replay
    // or eviction until the present worker's final transfer fence.
    struct HistoryEntry { Buffer data{}; Time time{}; int w=0,h=0; };
    std::array<HistoryEntry,viewer_resident::slots> history{};
    HistoryEntry staging_history{};
    std::uint64_t history_scope=0,history_bytes=0;
    unsigned history_count=0;
    std::uint64_t ram_limit=0,ram_ready_bytes=0,ram_copies=0,ram_peak=0;
    VkCommandPool ram_pool{};
    VkCommandBuffer ram_cmd{};
    VkFence ram_fence{};
    bool ram_disabled=false;
    std::shared_ptr<preview_ram::Quota> preview_quota;
    std::shared_ptr<gpu_memory::Pool> heap_quota;
    std::array<std::shared_ptr<gpu_memory::Heap>,gpu_memory::max_heaps> observed_heaps{};
    gpu_memory::Area heap_area(VkMemoryHeap heap) const noexcept {
        if(caps.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU)return gpu_memory::Area::software;
        if(caps.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU &&
           (heap.flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) && !(heap.flags&VK_MEMORY_HEAP_MULTI_INSTANCE_BIT))
            return gpu_memory::Area::dedicated;
        return gpu_memory::Area::system;
    }
    void bind_heap_identity(VkInstance owner) {
        if(!heap_quota || !owner || caps.apiVersion<VK_API_VERSION_1_1)return;
        auto props2=reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(
            vkGetInstanceProcAddr(owner,"vkGetPhysicalDeviceProperties2"));
        if(!props2)return;
        VkPhysicalDeviceIDProperties ident{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        props.pNext=&ident;props2(physical,&props);
        gpu_memory::Identity key;
        static_assert(VK_UUID_SIZE==16 && VK_LUID_SIZE==8 && VK_MAX_MEMORY_HEAPS==gpu_memory::max_heaps,"Vulkan heap identity layout");
        std::copy_n(ident.deviceUUID,VK_UUID_SIZE,key.device.begin());
        std::copy_n(ident.driverUUID,VK_UUID_SIZE,key.driver.begin());
        if(ident.deviceLUIDValid) {
            std::copy_n(ident.deviceLUID,VK_LUID_SIZE,key.luid.begin());
            key.node=ident.deviceNodeMask;
        }
        key.vendor=caps.vendorID;key.product=caps.deviceID;key.area=heap_area({0,VK_MEMORY_HEAP_DEVICE_LOCAL_BIT});
        VkPhysicalDeviceMemoryProperties mem{};vkGetPhysicalDeviceMemoryProperties(physical,&mem);
        gpu_memory::Layout layout;layout.count=mem.memoryHeapCount;
        if(layout.count>gpu_memory::max_heaps)return;
        for(unsigned i=0;i<layout.count;++i) {
            if(mem.memoryHeaps[i].flags&VK_MEMORY_HEAP_MULTI_INSTANCE_BIT)return;
            layout.sizes[i]=mem.memoryHeaps[i].size;layout.flags[i]=mem.memoryHeaps[i].flags;
        }
        observed_heaps=heap_quota->bind(key,layout);
    }
    struct Reservation {
        gpu_memory::Lease heap;
        preview_ram::Lease host;
    };
    bool reserve_allocation(Reservation& owned,const VkPhysicalDeviceMemoryProperties& mem,
          const VkPhysicalDeviceMemoryBudgetPropertiesEXT& budget,unsigned index,VkDeviceSize size,
          gpu_memory::Kind kind,bool already_host_charged=false) noexcept {
        if(!heap_quota)return true;
        const auto heap=mem.memoryHeaps[index];
        const auto area=heap_area(heap);
        if(const auto& shared=observed_heaps[index]) {
            const auto hard=gpu_memory::cap(heap.size,heap_quota->configured(),area);
            const auto optional=gpu_memory::optional_cap(hard,budget.heapBudget[index],budget.heapUsage[index],area);
            owned.heap=gpu_memory::Lease::take(shared,size,kind,hard,optional);
            if(!owned.heap)return false;
        } else if(kind==gpu_memory::Kind::optional) return false;
        if(area!=gpu_memory::Area::dedicated && !already_host_charged) {
            const auto tier=kind==gpu_memory::Kind::optional?preview_ram::Tier::history:preview_ram::Tier::gpu_working;
            owned.host=preview_ram::Lease::take(preview_quota,tier,size);
            if(!owned.host)return false;
        }
        return true;
    }
    static void adopt_allocation(Buffer& dst,Reservation&& token) noexcept {
        dst.heap_charge=std::move(token.heap);dst.host_charge=std::move(token.host);
    }
    struct RamEntry {Buffer data{};GpuRamOffer key{};preview_ram::Lease charge;};
    std::array<RamEntry,viewer_ram::slots> ram_ready{};
    unsigned ram_count=0;
    struct RamPending {
        RamEntry target{};
        VkBuffer source{};
        Buffer retiring_source{};
        bool stale=false;
    } ram_pending;
    std::uint64_t gpu_history_charge() const noexcept {
        return history_bytes+ram_pending.retiring_source.allocation;
    }
    bool fits_working(std::uint64_t used_now,std::uint64_t requested) const noexcept {
        const auto extra=gpu_history_charge();
        return can_reserve(used_now,extra,limit) && can_reserve(used_now+extra,requested,limit);
    }
    std::shared_ptr<native_coverage::Mailbox> coverage;
    std::uint64_t coverage_epoch=0;
    void stage_coverage() noexcept {
        if(!coverage || !coverage_epoch)return;
        static_assert(viewer_resident::slots==native_coverage::gpu_capacity);
        static_assert(viewer_ram::slots==native_coverage::ram_capacity);
        native_coverage::Inventory payload;
        payload.epoch=coverage_epoch;
        payload.state=native_coverage::State::ready;
        payload.ramEnabled=ram_limit && !ram_disabled;
        payload.ramPending=payload.ramEnabled && ram_pending.source && !ram_pending.stale;
        // Called only on real inventory mutations, maximum twelve entries.
        // Pending, retiring, scratch and rejected buffers are not listed.
        for(unsigned i=0;i<history_count;++i)payload.gpu.push(history[i].time);
        for(unsigned i=0;i<ram_count;++i)payload.ram.push(ram_ready[i].key.time);
        coverage->stage(payload);
    }
    void evict_ram() noexcept {
        if(!ram_count)return;
        auto& entry=ram_ready[--ram_count];
        stage_coverage(); // withdraw before returning the Vulkan allocation
        ram_ready_bytes-=entry.data.allocation;
        release(entry.data);entry={};
    }
    void drop_ram() noexcept {
        // An invalidated copy stays charged until it completes.
        if(ram_pending.source)ram_pending.stale=true;
        while(ram_count)evict_ram();
        stage_coverage();
    }
    void report_ram() noexcept {
        // Only published on synchronous owner calls, not from the background offer.
        stats->ram_copies=ram_copies;
        stats->ram_ready=ram_ready_bytes;
        stats->ram_pending=ram_pending.target.data.allocation;
        stats->ram_peak=ram_peak;
        stats->ram_retiring=ram_pending.retiring_source.allocation;
    }
    void poll_ram() noexcept {
        if(!ram_pending.source)return;
#if defined(REAMIER_GPU_TEST_HOOKS)
        if(hold_ram_fence_probe.load(std::memory_order_relaxed))return;
#endif
        const auto status=vkGetFenceStatus(device,ram_fence);
        if(status==VK_NOT_READY)return;
        if(status!=VK_SUCCESS) {
            // Don't reuse an allocation with unproven completion. The
            // ordinary device-error/teardown path still owns destruction.
            ram_disabled=true;
            ram_pending.stale=true;
            stage_coverage();
            return;
        }
        release(ram_pending.retiring_source);
        auto& candidate=ram_pending.target;
        if(viewer_ram::publish(!ram_pending.stale && history_scope==candidate.key.scope,true,
                               candidate.data.buffer!=VK_NULL_HANDLE) && ram_count<ram_ready.size()){
            std::move_backward(ram_ready.begin(),ram_ready.begin()+ram_count,ram_ready.begin()+ram_count+1);
            ram_ready_bytes+=candidate.data.allocation;
            ram_ready.front()=std::move(candidate);
            candidate.data={};
            ++ram_count;
            ++ram_copies;
        } else release(candidate.data);
        ram_pending={};
        stage_coverage();
    }
    void report_history() noexcept {
        stats->resident_bytes=gpu_history_charge()+staging_history.data.allocation;
    }
    void evict_history() noexcept {
        if(!history_count)return;
        auto& old=history[--history_count];
        stage_coverage(); // also withdraw when its owner moves to retirement
        // Quiescent: destructor follows the compute fence, or an owning
        // request has returned from the WSI final-read fence. There is no
        // reusable-but-retiring slot or separate async destruction queue.
        const auto charge=old.data.allocation;
        if(viewer_ram::retire_source(bool(ram_pending.source),old.data.buffer==ram_pending.source)) {
            // A background transfer has not retired its final use of this GPU
            // allocation. Move its owner, not its contents, and keep it charged.
            ram_pending.retiring_source=std::move(old.data);
        } else release(old.data);
        old={};
        history_bytes-=charge;
        ++stats->resident_evictions;
        report_history();
    }
    void drop_history() noexcept {while(history_count) evict_history();}
    std::uint64_t history_limit() const noexcept {return std::min<std::uint64_t>(viewer_resident::cap,limit/8);}
    void reserve_working_over_history(VkDeviceSize live,VkDeviceSize requested) noexcept {
        while(history_count && !fits_working(live,requested))evict_history();
    }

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
        if(b.memory)vkFreeMemory(device,b.memory,nullptr);
        b.memory={};b.buffer={};
        b={};
    }
public:
    Constants p{};
    std::uint64_t limit=RendererLimits::max_working_buffer_bytes;
    std::shared_ptr<void> presentation;
    bool windowed=false;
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
            // On teardown this worker may drain its own accepted background
            // copy; no capture, replay or presentation path waits on it.
            if(ram_pending.source) vkWaitForFences(device,1,&ram_fence,VK_TRUE,UINT64_MAX);
            release(ram_pending.target.data);
            release(ram_pending.retiring_source);
            ram_pending={};
            drop_ram();
            drop_history();
            if(ram_fence)vkDestroyFence(device,ram_fence,nullptr);
            if(ram_pool)vkDestroyCommandPool(device,ram_pool,nullptr);
            release(staging_history.data);
            release(prefix);drop_raw();
            for(auto& b:buffers) release(b);
            vkDestroyFence(device,fence,nullptr);
            vkDestroyCommandPool(device,pool,nullptr);
            variants.close();
            effects.close();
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
    void configure_ram(std::uint64_t requested,std::shared_ptr<preview_ram::Quota> owner,
                       std::shared_ptr<gpu_memory::Pool> heaps) noexcept {
        ram_limit=std::min(requested,viewer_ram::max_pool);
        preview_quota=std::move(owner);heap_quota=std::move(heaps);
    }
    void configure_coverage(std::shared_ptr<native_coverage::Mailbox> sink) noexcept {coverage=std::move(sink);}
    bool warm_all() noexcept {return effects.warm_all();}
    void initialize(GpuInfo& info,bool software,bool force,bool surface=false,
                    std::shared_ptr<pipeline::Activity> activity={},bool standalone=false){
        windowed=surface;
        stats=&info;
        if(standalone || surface || force || !borrow()){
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
        bind_heap_identity(owner);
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
        effects.initialize(device,cp,caps,std::move(activity));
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
        poll_ram();
        report_history();
        report_ram();
        reset();
        ++stats->retries;
    }
    void uploaded(){ ++stats->uploads; }
    void reused(){ ++stats->node_hits; }
    void releaseNodes(){
        flush();
        for(unsigned i=160;i<178 && i<buffers.size();++i) release(buffers[i]);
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
        release(prefix);drop_raw();
        for(auto& b:buffers) release(b);
        buffers.clear();
        viewKey.clear(); hasCube=false;
    }
    VkDeviceSize used() const {
        VkDeviceSize total=prefix.allocation+raw_bytes;
        for(const auto& b:buffers) total+=b.allocation;
        return total;
    }
    void allocate(unsigned id,VkDeviceSize bytes,int format=4,bool host=true){
        // Every dispatch allocates its destination, even when reusing a
        // scratch allocation. A slot can never write through a RAW binding.
        if(id<raw_inputs.size())raw_inputs[id]=nullptr;
        if(!bytes||bytes>caps.limits.maxStorageBufferRange) throw GpuCapacity("Vulkan storage range exceeded");
        if(id>=buffers.size()) buffers.resize(id+1);
        auto& b=buffers[id];
        if(b.size==bytes && (b.mapped||!host)){ b.format=format; return; }
        reserve_working_over_history(used()-b.allocation,bytes);
        if(!fits_working(used()-b.allocation,bytes))
            throw GpuCapacity("Vulkan working buffer budget exceeded");
        if(wait_resource(count!=0,pending,b.referenced)) flush();
        release(b);
        VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bc.size=bytes; bc.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if(!host || id==201)bc.usage|=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        check(vkCreateBuffer(device,&bc,nullptr,&b.buffer));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device,b.buffer,&req);
        reserve_working_over_history(used(),req.size);
        if(!fits_working(used(),req.size)) {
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
        // Slot 201 is the 8-bit output read by the video bridge. Retain
        // coherent uncached memory as a fallback on devices without both.
        const bool readback=host && id==201;
        for(int tier=0;tier<(readback?4:3);++tier)
        for(uint32_t i=0;i<mem.memoryTypeCount;i++){
            const auto& type=mem.memoryTypes[i];
            const auto heap=type.heapIndex;
            if(!(req.memoryTypeBits&(1u<<i))) continue;
            const bool local=(mem.memoryHeaps[heap].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)!=0;
            const bool coherent=(type.propertyFlags&flags)==flags;
            const bool preferred=local && (type.propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) &&
                (!getHeaps || allow_local(budget.heapUsage[heap],budget.heapBudget[heap],req.size));
            if(host && !coherent) continue;
            const bool cached=(type.propertyFlags&VK_MEMORY_PROPERTY_HOST_CACHED_BIT)!=0;
            const int order=host?host_heap_order(readback,local,cached):preferred?0:(!local && coherent)?1:2;
            if(tier!=order) continue;
            VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ma.allocationSize=req.size; ma.memoryTypeIndex=i;
            Reservation reservation;
            if(!reserve_allocation(reservation,mem,budget,heap,req.size,gpu_memory::Kind::working))continue;
            VkDeviceMemory memory{};
            auto result=vkAllocateMemory(device,&ma,nullptr,&memory);
            if((result==VK_ERROR_OUT_OF_DEVICE_MEMORY || result==VK_ERROR_OUT_OF_HOST_MEMORY) && history_count) {
                drop_history();
                result=vkAllocateMemory(device,&ma,nullptr,&memory);
            }
            if(result==VK_ERROR_OUT_OF_DEVICE_MEMORY || result==VK_ERROR_OUT_OF_HOST_MEMORY) continue;
            check(result);
            b.memory=memory;
            adopt_allocation(b,std::move(reservation));
            check(vkBindBufferMemory(device,b.buffer,b.memory,0));
            if(host) check(vkMapMemory(device,b.memory,0,bytes,0,&b.mapped));
            b.size=bytes; b.allocation=req.size; b.format=format;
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
    VulkanPreview preview(unsigned id){return view_of(buffers.at(id).buffer);}
    VulkanPreview view_of(VkBuffer buffer) {return {device,buffer,instance,physical,queue,family,windowed?&presentation:nullptr};}
    void select_history_scope(std::uint64_t scope,std::uint64_t epoch=0) noexcept {
        if(history_scope!=scope || coverage_epoch!=epoch) {
            drop_ram();drop_history();history_scope=scope;coverage_epoch=scope?epoch:0;
            stage_coverage();
        }
        const auto over=[&] {
            return preview_quota && (preview_quota->pressured() ||
                preview_quota->used(preview_ram::Tier::history)>preview_quota->limit(preview_ram::Tier::history));
        };
        if(over())drop_ram();
        // Only evict this context's own host-backed optional allocations.
        // Device-local entries don't compete with a CPU/UMA RAM ceiling.
        while(history_count && over()){
            auto last=history.begin()+history_count;
            auto victim=last;
            for(auto i=history.begin();i!=last;++i)if(i->data.host_charge)victim=i;
            if(victim==last)break;
            std::rotate(victim,victim+1,last);
            evict_history();
        }
        poll_ram();
        report_history();
        report_ram();
    }
    void shed_history_under_pressure() {
        const bool pressure=pressured();
        if(history_count && pressure) drop_history();
        // Resident hits bypass begin_raw(). Both paths run between drained
        // frames and must retire optional copies even on a display-only hit.
        if(!raw_policy::retain(!preview_quota || preview_quota->limit(preview_ram::Tier::history),pressure)) {
            drop_raw();
            drop_prefix();
        }
    }
    GpuReplay replay_history(std::uint64_t scope,Time time,int w,int h,std::uint64_t epoch) {
        select_history_scope(scope,epoch);
        shed_history_under_pressure();
        if(!windowed || !scope || staging_history.data.buffer) return {};
        for(unsigned i=0;i<history_count;++i) {
            const auto& entry=history[i];
            if(!viewer_resident::hit(history_scope==scope,entry.time==time,entry.w==w && entry.h==h,
                                    entry.data.buffer!=VK_NULL_HANDLE,true)) continue;
            std::rotate(history.begin(),history.begin()+i,history.begin()+i+1);
            auto view=view_of(history.front().data.buffer);
            view.packed_rgba8=history.front().data.format==1;
            return {view,false};
        }
        for(unsigned i=0;i<ram_count;++i) {
            const auto& entry=ram_ready[i];
            if(!viewer_resident::hit(entry.key.scope==scope,entry.key.time==time,entry.key.w==w && entry.key.h==h,
                                    entry.data.buffer!=VK_NULL_HANDLE,true)) continue;
            std::rotate(ram_ready.begin(),ram_ready.begin()+i,ram_ready.begin()+i+1);
            return {view_of(ram_ready.front().data.buffer),true};
        }
        return {};
    }
    void offer_ram(GpuRamOffer offer) noexcept {
        // Job admission happens on the compositor owner after the stopped
        // request's accepted WSI read has finished. Never wait here or arm
        // another accepted copy until its own fence positively signals.
        if(!ram_limit || ram_disabled || !windowed || context || pending || count ||
           (!getHeaps && !stats->software)) return;
        poll_ram();
        if(ram_disabled || ram_pending.source || !offer.scope || offer.scope!=history_scope)return;
        for(unsigned i=0;i<ram_count;++i) if(same_ram(offer,ram_ready[i].key))return;
        for(unsigned i=0;i<history_count;++i){
            const auto& source=history[i];
            if(source.data.format!=4 || source.time!=offer.time || source.w!=offer.w || source.h!=offer.h || !source.data.buffer)continue;
            if(!viewer_ram::admit(0,source.data.size,ram_limit,viewer_ram::max_frame,0,viewer_ram::slots,
                                  true,false,false))return;
            auto entry=allocate_ram(source.data.size);
            auto& buffer=entry.data;
            if(!buffer.buffer)return;
            if(!ensure_ram_queue() || vkResetCommandBuffer(ram_cmd,0)!=VK_SUCCESS ||
               vkResetFences(device,1,&ram_fence)!=VK_SUCCESS){release(buffer);ram_disabled=true;return;}
            VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            if(vkBeginCommandBuffer(ram_cmd,&begin)!=VK_SUCCESS){release(buffer);ram_disabled=true;return;}
            VkBufferMemoryBarrier ready{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
            ready.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            ready.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
            ready.srcQueueFamilyIndex=ready.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
            ready.buffer=source.data.buffer;ready.size=source.data.size;
            vkCmdPipelineBarrier(ram_cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0,0,nullptr,1,&ready,0,nullptr);
            VkBufferCopy region{0,0,source.data.size};
            vkCmdCopyBuffer(ram_cmd,source.data.buffer,buffer.buffer,1,&region);
            if(vkEndCommandBuffer(ram_cmd)!=VK_SUCCESS){release(buffer);ram_disabled=true;return;}
            VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            submit.commandBufferCount=1;submit.pCommandBuffers=&ram_cmd;
            if(vkQueueSubmit(queue,1,&submit,ram_fence)!=VK_SUCCESS){release(buffer);ram_disabled=true;return;}
            entry.key=offer;
            ram_peak=std::max(ram_peak,ram_ready_bytes+buffer.allocation);
            ram_pending.target=std::move(entry);
            ram_pending.source=source.data.buffer;
            stage_coverage();
            return;
        }
    }
private:
    enum class CopyKind { legacy,display,background };
    bool bind_copy(Buffer& copy,const VkMemoryRequirements& req,CopyKind kind,std::uint64_t reserve_bytes) {
        VkPhysicalDeviceMemoryProperties mem{};
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
        if(getHeaps) {
            VkPhysicalDeviceMemoryProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
            props.pNext=&budget;
            getHeaps(physical,&props);
            mem=props.memoryProperties;
        } else vkGetPhysicalDeviceMemoryProperties(physical,&mem);
        for(std::uint32_t type=0;type<mem.memoryTypeCount;++type) {
            const auto& mt=mem.memoryTypes[type];
            if(!(req.memoryTypeBits&(1U<<type)) || !(mt.propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ||
               (getHeaps && (!budget.heapBudget[mt.heapIndex] ||
                   !allow_local(budget.heapUsage[mt.heapIndex],budget.heapBudget[mt.heapIndex],req.size))))continue;
            VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocate.allocationSize=req.size;allocate.memoryTypeIndex=type;
            Reservation reservation;
            // A device-local buffer can still use system RAM on an integrated
            // GPU or software backend, even without shared heap tracking.
            if(kind!=CopyKind::legacy && heap_area(mem.memoryHeaps[mt.heapIndex])!=gpu_memory::Area::dedicated) {
                // One RAW surface shares CPU scratch. It may outlive a seek
                // but must not pin display RAM needed by the next selection.
                reservation.host=kind==CopyKind::background ?
                    preview_ram::Lease::take(preview_quota,preview_ram::Tier::scratch,req.size) :
                    preview_ram::Lease::duplicate(preview_quota,req.size,reserve_bytes);
                if(!reservation.host)continue;
            }
            if(!reserve_allocation(reservation,mem,budget,mt.heapIndex,req.size,
                                   gpu_memory::Kind::optional,bool(reservation.host)))continue;
            if(vkAllocateMemory(device,&allocate,nullptr,&copy.memory)==VK_SUCCESS) {
                adopt_allocation(copy,std::move(reservation));break;
            }
            copy.memory={};
        }
        return copy.memory && vkBindBufferMemory(device,copy.buffer,copy.memory,0)==VK_SUCCESS;
    }
public:
    // Called only between drained frames. Optional reuse may never crowd out
    // foreground scratch, or a requested RAM preview on a unified heap.
    void drop_prefix() {release(prefix);}
    bool has_prefix() const noexcept {return prefix.buffer!=VK_NULL_HANDLE;}
    bool prefix_allowed() const {
        return raw_policy::retain(!preview_quota || preview_quota->limit(preview_ram::Tier::history),pressured());
    }
    bool keep_prefix(VkDeviceSize bytes,int depth) const {
        return has_prefix() && prefix.size==bytes && prefix.format==depth && prefix_allowed();
    }
    bool make_prefix(VkDeviceSize bytes,int depth) {
        return allocate_copy(prefix,bytes,depth,history_limit(),false);
    }
    bool transfer_prefix(unsigned id,bool restore,VkDeviceSize full,VkDeviceSize tile,VkDeviceSize bytes) {
        return transfer_copy(prefix,id,restore,full,tile,bytes);
    }

    // An SDR source with the canvas dimensions can temporarily occupy
    // the final output slot. Read it once over the bus, before the shader
    // performs its four bilinear taps. No additional working plane.
    unsigned playback_input(unsigned source,bool direct,bool sdr,bool sameSize,VkDeviceSize bytes) {
        if(!scrub_policy::stage_pixels(direct,sdr,sameSize,count!=0))return source;
        allocate(188,bytes,1,false);
        auto& staging=buffers.at(source);
        if(!transfer_copy(staging,188,true,0,0,bytes))return source;
        // A subsequent layer must not rewrite this host slot before
        // the recorded transfer completes. data() checks this flag.
        staging.referenced=true;
        return 188;
    }

    // Only the final band is offered to the Viewer. The existing full-sized
    // display allocation is also the destination of the ordered band copies.
    void append_display(VkDeviceSize destination,VkDeviceSize source,VkDeviceSize bytes) {
        if(!transfer_copy(buffers.at(201),188,false,destination,source,bytes))
            throw GpuCapacity("Cannot assemble native Viewer strips");
    }
    // Releases happen between submissions, or for entries which have not
    // been touched since the previous frame drained. Never wait for an
    // optional allocation on the queue just to admit another candidate.
    void drop_raw() noexcept {
        raw_inputs.fill(nullptr);
        for(auto& item:raw)release(item.second.image);
        raw.clear();raw_bytes=0;
    }
    bool has_raw() const noexcept {return !raw.empty();}
    bool raw_active() const noexcept {return raw_enabled;}
    void begin_raw(bool enabled,std::uint64_t available) {
        raw_inputs.fill(nullptr);
        ++raw_epoch;
        raw_limit=std::min(limit/3,available);
        // A second 4K float surface won't fit the shared UMA allowance.
        // Evict a stale owner instead of retrying that reservation forever.
        if(caps.deviceType!=VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
            raw_limit=std::min(raw_limit,preview_ram::scratch_limit);
        raw_enabled=enabled && raw_limit && prefix_allowed();
        if(!raw_enabled || raw_bytes>raw_limit) {drop_raw();return;}
        for(auto it=raw.begin();it!=raw.end();) {
            if(!it->second.ready)it=erase_raw(it);else ++it;
        }
    }
    void finish_raw() noexcept {
        for(auto& item:raw) {
            auto& e=item.second;
            if(e.written==e.image.size)e.ready=true;
        }
    }
    void retry_raw_rows(VkDeviceSize rows,int width) noexcept {
        for(auto& item:raw) {
            auto& e=item.second;
            if(!e.ready)e.written=std::min(e.written,rows*width*pixel_bytes(e.image.format));
        }
    }
    bool raw_ready(const std::string& key,VkDeviceSize bytes,int format) const {
        if(!raw_enabled || key.empty())return false;
        auto it=raw.find(key);
        if(it==raw.end())return false;
        const auto& e=it->second;
        return raw_policy::reusable(true,it->first==key,e.image.size==bytes && e.image.format==format,
                                    e.ready,!preview_quota || preview_quota->limit(preview_ram::Tier::history));
    }
    bool bind_raw(const std::string& key,unsigned id,VkDeviceSize size,int format,bool interactive,bool full) {
        const bool writable=!id || id>=raw_inputs.size();
        if(!raw_policy::direct_input(interactive,raw_ready(key,size,format),full,
                                     size<=caps.limits.maxStorageBufferRange,writable))return false;
        auto& e=raw.at(key);
        e.use=raw_epoch;
        raw_inputs[id]=&e.image;
        return true;
    }
    bool restore_raw(const std::string& key,unsigned id,VkDeviceSize size,int format,
                     VkDeviceSize full,VkDeviceSize tile,VkDeviceSize bytes) {
        if(!raw_ready(key,size,format))return false;
        auto& e=raw.at(key);
        if(!transfer_copy(e.image,id,true,full,tile,bytes))return false;
        e.use=raw_epoch;
        return true;
    }
    void record_raw(const std::string& key,unsigned id,VkDeviceSize size,int format,
                    VkDeviceSize full,VkDeviceSize tile,VkDeviceSize bytes) {
        if(!raw_enabled || key.empty() || key.size()>(64u<<10) || size>raw_limit)return;
        auto it=raw.find(key);
        if(it==raw.end()) {
            if(full)return;
            try {it=raw.try_emplace(key).first;}
            catch(const std::bad_alloc&) {return;}
            it->second.use=raw_epoch;
            if(!allocate_copy(it->second.image,size,format,raw_limit,true)) {
                raw.erase(it);
                return;
            }
            raw_bytes+=it->second.image.allocation;
            stats->peak_bytes=std::max<std::uint64_t>(stats->peak_bytes,used());
        }
        auto& e=it->second;
        if(e.ready || e.written!=full || e.image.size!=size || e.image.format!=format)return;
        if(transfer_copy(e.image,id,false,full,tile,bytes))e.written+=bytes;
    }
private:
    std::map<std::string,RawEntry>::iterator erase_raw(std::map<std::string,RawEntry>::iterator it) {
        raw_bytes-=it->second.image.allocation;
        release(it->second.image);
        return raw.erase(it);
    }
    bool raw_room(VkDeviceSize bytes) {
        if(bytes>raw_limit)return false;
        while(raw.size()>64 || !raw_policy::admit(raw_bytes,bytes,raw_limit) || !fits_working(used(),bytes)) {
            auto victim=raw.end();
            for(auto it=raw.begin();it!=raw.end();++it)
                if(it->second.use!=raw_epoch && (victim==raw.end() || it->second.use<victim->second.use))victim=it;
            if(victim==raw.end())return false;
            erase_raw(victim);
        }
        return true;
    }
    bool allocate_copy(Buffer& destination,VkDeviceSize bytes,int depth,VkDeviceSize cap,bool graph) {
        if(!bytes || bytes>cap || (!graph && !fits_working(used(),bytes)) ||
           (!getHeaps && !stats->software) || !prefix_allowed())return false;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size=bytes;
        info.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if(graph)info.usage|=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        if(vkCreateBuffer(device,&info,nullptr,&destination.buffer)!=VK_SUCCESS)return false;
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device,destination.buffer,&req);
        if(req.size>cap || (graph?!raw_room(req.size):!fits_working(used(),req.size)) ||
           !bind_copy(destination,req,CopyKind::background,0)) {release(destination);return false;}
        destination.size=bytes;destination.allocation=req.size;destination.format=depth;
        stats->peak_bytes=std::max<std::uint64_t>(stats->peak_bytes,used());
        return true;
    }
    bool transfer_copy(Buffer& destination,unsigned id,bool restore,VkDeviceSize full,VkDeviceSize tile,VkDeviceSize bytes) {
        auto& scratch=restore?buffers.at(id):input(id);
        if(!count || !destination.buffer || scratch.format!=destination.format ||
           !can_reserve(full,bytes,destination.size) || !can_reserve(tile,bytes,scratch.size))return false;
        // A dispatch (clear or track blend) has opened this batch. Preserve
        // the exact stored bits, including half and float channels. The
        // scratch slot may be reused immediately by the next effect.
        scratch.referenced=true;
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
        VkBufferCopy region{restore?full:tile,restore?tile:full,bytes};
        vkCmdCopyBuffer(cmd,restore?destination.buffer:scratch.buffer,restore?scratch.buffer:destination.buffer,1,&region);
        barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             0,1,&barrier,0,nullptr,0,nullptr);
        return true;
    }
public:
    void stage_history(unsigned source,Time at,int w,int h,std::uint64_t reserve_bytes) {
        // Only windowed dedicated queues may replay. On hardware without a
        // reliable heap-budget query, leave existing memory policy untouched.
        if(!windowed || context || !history_scope || !count || staging_history.data.buffer ||
           (!getHeaps && !stats->software) || pressured()) return;
        const auto& src=buffers.at(source);
        const auto expected=(src.format==1?4ULL:16ULL)*std::uint64_t(w)*std::uint64_t(h);
        if(!src.buffer || src.size!=expected || (src.format!=4 && src.format!=1) ||
           !viewer_resident::room(0,0,0,expected,history_limit(),0) ||
           !can_reserve(used(),expected,limit)) return;
        Buffer copy{};
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size=expected;
        info.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if(vkCreateBuffer(device,&info,nullptr,&copy.buffer)!=VK_SUCCESS)return;
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device,copy.buffer,&req);
        if(!can_reserve(used(),req.size,limit) ||
           !viewer_resident::room(0,0,0,req.size,history_limit(),0)) {release(copy);return;}
        const auto make_room=[&] {
            while(history_count && (!viewer_resident::room(history_bytes,0,ram_pending.retiring_source.allocation,
                    req.size,history_limit(),history_count) || !fits_working(used(),req.size))) evict_history();
            return viewer_resident::room(history_bytes,staging_history.data.allocation,ram_pending.retiring_source.allocation,
                                      req.size,history_limit(),history_count) && fits_working(used(),req.size);
        };
        if(!heap_quota && !make_room()) {release(copy);return;}
        if(heap_quota && (!viewer_resident::room(0,0,ram_pending.retiring_source.allocation,
                req.size,history_limit(),0) || !can_reserve(used()+ram_pending.retiring_source.allocation,req.size,limit))) {
            release(copy);return;
        }
        if(!bind_copy(copy,req,src.format==1?CopyKind::display:CopyKind::legacy,reserve_bytes)) {release(copy);return;}
        if(heap_quota && !make_room()) {release(copy);return;}
        copy.allocation=req.size;copy.size=expected;copy.format=src.format;
        staging_history={std::move(copy),at,w,h};
        report_history();
        VkBufferMemoryBarrier ready{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        ready.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
        ready.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
        ready.srcQueueFamilyIndex=ready.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        ready.buffer=src.buffer;ready.size=expected;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,1,&ready,0,nullptr);
        VkBufferCopy region{0,0,expected};
        vkCmdCopyBuffer(cmd,src.buffer,staging_history.data.buffer,1,&region);
        // Same private queue. The existing submission fence completes this
        // before a later transfer reads it; the presenter declares transfer
        // writes as a source access alongside compute writes.
    }
    void finish_history(bool current) noexcept {
        if(!staging_history.data.buffer)return;
        // Called only after flush. An exception before that is handled by
        // destruction after the accepted compute fence/timeline value retires.
        if(current) {
            std::move_backward(history.begin(),history.begin()+history_count,history.begin()+history_count+1);
            history_bytes+=staging_history.data.allocation;
            history.front()=std::move(staging_history);
            ++history_count;++stats->resident_copies;
            stage_coverage();
        } else release(staging_history.data);
        staging_history={};
        report_history();
    }
private:
    static bool same_ram(GpuRamOffer a,GpuRamOffer b) noexcept {
        return a.scope==b.scope && a.time==b.time && a.w==b.w && a.h==b.h;
    }
    bool ensure_ram_queue() noexcept {
        if(ram_cmd && ram_fence)return true;
        VkCommandPoolCreateInfo pool_info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool_info.queueFamilyIndex=family;pool_info.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        if(vkCreateCommandPool(device,&pool_info,nullptr,&ram_pool)!=VK_SUCCESS)return false;
        VkCommandBufferAllocateInfo cmd_info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cmd_info.commandPool=ram_pool;cmd_info.commandBufferCount=1;
        if(vkAllocateCommandBuffers(device,&cmd_info,&ram_cmd)!=VK_SUCCESS)return false;
        VkFenceCreateInfo fence_info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        return vkCreateFence(device,&fence_info,nullptr,&ram_fence)==VK_SUCCESS;
    }
    RamEntry allocate_ram(VkDeviceSize bytes) noexcept {
        Buffer out{};
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size=bytes;bi.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if(vkCreateBuffer(device,&bi,nullptr,&out.buffer)!=VK_SUCCESS)return {};
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device,out.buffer,&req);
        const auto room=[&](std::uint64_t used,unsigned slots){
            return viewer_ram::admit(used,req.size,ram_limit,viewer_ram::max_frame,slots,
                                     viewer_ram::slots,true,false,false);
        };
        if(!room(0,0)){release(out);return {};}
        const auto make_room=[&] {
            while(ram_count && !room(ram_ready_bytes,ram_count))evict_ram();
            return room(ram_ready_bytes,ram_count);
        };
        if(!heap_quota && !make_room()){release(out);return {};}
        auto lease=preview_ram::Lease::take(preview_quota,preview_ram::Tier::history,req.size);
        if(preview_quota && !lease){release(out);return {};}
        VkPhysicalDeviceMemoryProperties mem{};
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
        if(getHeaps) {
            VkPhysicalDeviceMemoryProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
            props.pNext=&budget;getHeaps(physical,&props);mem=props.memoryProperties;
        } else vkGetPhysicalDeviceMemoryProperties(physical,&mem);
        constexpr auto required=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        for(std::uint32_t i=0;i<mem.memoryTypeCount;++i) {
            const auto& type=mem.memoryTypes[i];
            const auto heap=type.heapIndex;
            if(!(req.memoryTypeBits&(1U<<i)) || (type.propertyFlags&required)!=required)continue;
            // Never reserve BAR/VRAM and call it RAM. CPU Vulkan's local heap
            // is system RAM; a physical adapter needs a verified non-local heap.
            if(!stats->software && ((mem.memoryHeaps[heap].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) ||
                !getHeaps || !budget.heapBudget[heap]))continue;
            if(getHeaps && budget.heapBudget[heap] && !allow_local(budget.heapUsage[heap],budget.heapBudget[heap],req.size))
                continue;
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ai.allocationSize=req.size;ai.memoryTypeIndex=i;
            Reservation reservation;
            if(!reserve_allocation(reservation,mem,budget,heap,req.size,gpu_memory::Kind::optional,bool(lease)))continue;
            if(vkAllocateMemory(device,&ai,nullptr,&out.memory)==VK_SUCCESS) {
                adopt_allocation(out,std::move(reservation));break;
            }
            out.memory={};
        }
        if(!out.memory || vkBindBufferMemory(device,out.buffer,out.memory,0)!=VK_SUCCESS){release(out);return {};}
        if(heap_quota && !make_room()){release(out);return {};}
        out.size=bytes;out.allocation=req.size;
        return {std::move(out),{},std::move(lease)};
    }
public:
    void dispatch(unsigned a,unsigned b,unsigned mask,unsigned target,int depth){
        const int key=catalog_key(p.operation,p.depth_code);
        bool cold=false;
        auto selected=key ? effects.demand(p.depth_code,key,cold) : (p.operation==11 ? viewPipeline : pipeline);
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
            auto& buf=ids[i] && i!=3 ? input(ids[i]) : buffers.at(target);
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
        {
            perf::Scope wait_cpu(perf::Stage::gpu_wait_cpu);
            check(vkWaitForFences(device,1,&fence,VK_TRUE,compute_wait_ns(stats->software,first_wait)));
        }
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
        barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,nullptr,0,nullptr);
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
        auto submitted=[&]{
            perf::Scope submit_cpu(perf::Stage::gpu_submit_api);
            return vkQueueSubmit(queue,1,&submit,timeline?VK_NULL_HANDLE:fence);
        }();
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
