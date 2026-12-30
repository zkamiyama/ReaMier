// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "kernel_variants.hpp"
#include "spatial_footprint.hpp"
#include "reamier/pipeline_activity.hpp"
#include "reamier/viewer_perf.hpp"

namespace reamier::detail {
// One render owner and at most one low-priority compiler. Only the owner
// submits commands. Handles never move or retire until the device drains.
class EffectPipelines {
    struct Slot {
        std::atomic<VkPipeline> handle{VK_NULL_HANDLE};
        bool first=true; // render owner only (even a warmed pipeline may JIT on submit)
    };
    std::array<Slot,std::size(point_effects)> slots{};
    VkDevice device{};
    VkComputePipelineCreateInfo base{};
    VkPhysicalDeviceProperties caps{};
    VkPipelineCache cache{};
    std::shared_ptr<pipeline::Activity> activity;
    std::atomic<bool> stopping{false};
    std::atomic<unsigned> changes{0};
    std::thread worker;
    std::mutex mutex;
    std::condition_variable wake;
    unsigned saved=0;
    bool opened=false;

    void open() noexcept {
        opened=true;
        try {
            const auto data=PipelineFile(caps,true).read();
            VkPipelineCacheCreateInfo ci{};
            ci.sType=VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
            ci.initialDataSize=data.size();
            ci.pInitialData=data.empty()?nullptr:data.data();
            // No EXTERNALLY_SYNCHRONIZED flag. Vulkan internally synchronizes
            // cache access between simultaneous pipeline creation calls.
            if(vkCreatePipelineCache(device,&ci,nullptr,&cache)==VK_SUCCESS) {
                if(activity && !data.empty()) ++activity->restored;
            } else cache=VK_NULL_HANDLE;
        } catch(...) {} // Cache failures never prevent ordinary compilation.
    }
    bool save() noexcept {
        const unsigned n=changes.load();
        if(!cache || !n || saved==n)return saved!=0;
        try {
            if(!PipelineFile(caps,true).save(device,cache))return false;
            saved=n;
            return true;
        } catch(...) {return false;}
    }
    VkResult create(int key,VkPipeline& handle) const noexcept {
        VkSpecializationMapEntry entry{0,0,sizeof(key)};
        VkSpecializationInfo params{1,&entry,sizeof(key),&key};
        auto cp=base;
        cp.stage.pSpecializationInfo=&params;
        return vkCreateComputePipelines(device,cache,1,&cp,nullptr,&handle);
    }
    VkResult build(int id,int key,Slot& slot,bool background) noexcept {
        if(!background && activity) {
            ++activity->demanded;
            activity->started_ns.store(perf::ns());
            activity->effect.store(id);
        }
        VkPipeline handle{};
        const auto result=create(key,handle);
        if(!background && activity)activity->effect.store(0);
        // Never wait for a speculative job, including one for this very ID.
        // The compare/exchange winner owns the only published handle.
        VkPipeline expected{};
        const bool live=!stopping && (!background || activity->allowed());
        if(pipeline::publish(live,result==VK_SUCCESS && handle,slot.handle.load()!=VK_NULL_HANDLE) &&
           slot.handle.compare_exchange_strong(expected,handle)) {
            ++changes;
            if(background)++activity->prepared;
        } else if(handle)vkDestroyPipeline(device,handle,nullptr);
        return result;
    }
    void prepare() noexcept {
        if(activity->lower_priority)activity->lower_priority();
        std::size_t i=0;
        while(i<slots.size()) {
            {
                std::unique_lock<std::mutex> lock(mutex);
                if(wake.wait_for(lock,std::chrono::milliseconds(200),[&]{return stopping.load();}))return;
            }
            if(!activity->allowed())continue;
            try {if(activity->spare && !activity->spare())continue;}
            catch(...) {continue;}
            while(i<slots.size()) {
                const auto& fx=point_effects[i];
                const auto id=int(fx.id),key=catalog_key(spatial_dispatch,id);
                if(!fx.spatial || !key || slots[catalog_slot(id)].handle.load()){++i;continue;}
                if(stopping || !activity->allowed())break;
                auto& slot=slots[catalog_slot(id)];
                auto result=build(id,key,slot,true);
                // Retry interrupted work on a future permit, not driver errors.
                if(result!=VK_SUCCESS || slot.handle.load())++i;
                break;
            }
            if(!stopping && activity->allowed() && (i==slots.size() || changes.load()-saved>=16))save();
        }
    }
public:
    void initialize(VkDevice d,const VkComputePipelineCreateInfo& info,
                    const VkPhysicalDeviceProperties& props,std::shared_ptr<pipeline::Activity> state) {
        device=d; base=info; caps=props; activity=std::move(state);
        if(!activity)return;
        open();
        try {worker=std::thread([this]{prepare();});}
        catch(const std::system_error&) {} // Foreground still works.
    }
    VkPipeline demand(int id,int key,bool& cold) {
        auto& slot=slots[catalog_slot(id)];
        cold=std::exchange(slot.first,false);
        auto handle=slot.handle.load();
        if(handle)return handle;
        if(!opened)open();
        perf::Scope compile(perf::Stage::effect_pipeline);
        auto result=build(id,key,slot,false);
        handle=slot.handle.load();
        if(!handle)throw GpuError("Vulkan effect pipeline failure "+std::to_string(result));
        return handle;
    }
    // Installer only. No queues, host callbacks or pool of resident handles.
    bool warm_all() noexcept {
        open();
        if(!cache)return false;
        for(const auto& fx:point_effects) {
            const int key=catalog_key(spatial_dispatch,int(fx.id));
            if(!fx.spatial || !key)continue;
            VkPipeline handle{};
            const bool success=create(key,handle)==VK_SUCCESS && handle;
            if(handle)vkDestroyPipeline(device,handle,nullptr);
            // Preserve a usable prefix if the installer reaches its deadline
            // or the complete driver snapshot outgrows the on-disk limit.
            if(success) {
                const auto count=++changes;
                if(count==1 || count%16==0)save();
            }
        }
        return save() || saved!=0;
    }
    void close() noexcept {
        if(worker.joinable()) {
            {std::lock_guard<std::mutex> guard(mutex);stopping=true;}
            wake.notify_one();
            worker.join();
        }
        // Export and frame-cache workers can read a Viewer snapshot but
        // must not replace it with an older, sparsely populated copy.
        if(activity)save();
        for(auto& slot:slots)
            if(auto handle=slot.handle.load())vkDestroyPipeline(device,handle,nullptr);
        if(cache)vkDestroyPipelineCache(device,cache,nullptr);
    }
};
}
