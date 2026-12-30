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
        // Only the publisher queues a snapshot. The idle worker or final
        // drain owns it after exchange, so no foreground disk writes.
        std::atomic<VkPipelineCache> pending{VK_NULL_HANDLE};
        bool first=true; // render owner only (even a warmed pipeline may JIT on submit)
    };
    std::array<Slot,std::size(point_effects)> slots{};
    VkDevice device{};
    VkComputePipelineCreateInfo base{};
    VkPhysicalDeviceProperties caps{};
    std::shared_ptr<pipeline::Activity> activity;
    std::atomic<bool> stopping{false};
    std::thread worker;
    std::mutex mutex;
    std::condition_variable wake;

    // A driver may return several MiB per specialization. Open only the
    // selected ID, without keeping every driver's cache resident. Speculative
    // and foreground calls never use the same mutable VkPipelineCache.
    VkPipelineCache open(int id,bool& restored) const noexcept {
        try {
            const auto data=PipelineFile(caps,id).read();
            VkPipelineCacheCreateInfo ci{};
            ci.sType=VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
            ci.initialDataSize=data.size();
            ci.pInitialData=data.empty()?nullptr:data.data();
            VkPipelineCache cache{};
            if(vkCreatePipelineCache(device,&ci,nullptr,&cache)==VK_SUCCESS) {
                restored=!data.empty();
                if(activity && restored)++activity->restored;
                return cache;
            }
        } catch(...) {} // Cache failures never prevent ordinary compilation.
        return VK_NULL_HANDLE;
    }
    bool save(int id,VkPipelineCache cache) const noexcept {
        try {return PipelineFile(caps,id).save(device,cache);}
        catch(...) {return false;}
    }
    void flush(bool all) noexcept {
        for(std::size_t i=0;i<slots.size();++i) {
            auto& pending=slots[i].pending;
            if(!pending.load())continue;
            if(auto cache=pending.exchange(VK_NULL_HANDLE)) {
                save(int(point_effects[i].id),cache);
                vkDestroyPipelineCache(device,cache,nullptr);
                if(!all)return;
            }
        }
    }
    VkResult create(int key,VkPipelineCache cache,VkPipeline& handle) const noexcept {
        VkSpecializationMapEntry entry{0,0,sizeof(key)};
        VkSpecializationInfo params{1,&entry,sizeof(key),&key};
        auto cp=base;
        cp.stage.pSpecializationInfo=&params;
        return vkCreateComputePipelines(device,cache,1,&cp,nullptr,&handle);
    }
    VkResult build(int id,int key,Slot& slot,bool background) noexcept {
        bool restored=false;
        auto cache=open(id,restored);
        // Disk I/O may outlive the permit or a concurrent foreground miss.
        // Leave an unfilled slot eligible for the next quiet interval.
        if(background && (stopping || !activity->allowed() || slot.handle.load())) {
            if(cache)vkDestroyPipelineCache(device,cache,nullptr);
            return VK_SUCCESS;
        }
        if(!background && activity) {
            ++activity->demanded;
            activity->started_ns.store(perf::ns());
            activity->effect.store(id);
        }
        VkPipeline handle{};
        VkResult result;
        {
            perf::Scope compile(perf::Stage::effect_pipeline,background?nullptr:perf::current);
            result=create(key,cache,handle);
        }
        if(!background && activity)activity->effect.store(0);
        // Never wait for a speculative job, including one for this very ID.
        // The compare/exchange winner owns the only published handle.
        VkPipeline expected{};
        const bool live=!stopping && (!background || activity->allowed());
        if(pipeline::publish(live,result==VK_SUCCESS && handle,slot.handle.load()!=VK_NULL_HANDLE) &&
           slot.handle.compare_exchange_strong(expected,handle)) {
            if(cache && activity && !restored) {
                slot.pending.store(cache);
                cache=VK_NULL_HANDLE;
            }
            if(background)++activity->prepared;
        } else if(handle)vkDestroyPipeline(device,handle,nullptr);
        if(cache)vkDestroyPipelineCache(device,cache,nullptr);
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
            flush(false);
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
        }
    }
public:
    void initialize(VkDevice d,const VkComputePipelineCreateInfo& info,
                    const VkPhysicalDeviceProperties& props,std::shared_ptr<pipeline::Activity> state) {
        device=d; base=info; caps=props; activity=std::move(state);
        if(!activity)return;
        try {worker=std::thread([this]{prepare();});}
        catch(const std::system_error&) {} // Foreground still works.
    }
    VkPipeline demand(int id,int key,bool& cold) {
        auto& slot=slots[catalog_slot(id)];
        cold=std::exchange(slot.first,false);
        auto handle=slot.handle.load();
        if(handle)return handle;
        auto result=build(id,key,slot,false);
        handle=slot.handle.load();
        if(!handle)throw GpuError("Vulkan effect pipeline failure "+std::to_string(result));
        return handle;
    }
    // Installer only. No queues, host callbacks or pool of resident handles.
    bool warm_all() noexcept {
        bool saved=false;
        for(const auto& fx:point_effects) {
            const int id=int(fx.id),key=catalog_key(spatial_dispatch,id);
            if(!fx.spatial || !key)continue;
            bool restored=false;
            auto cache=open(id,restored);
            if(!cache)continue;
            VkPipeline handle{};
            const bool success=create(key,cache,handle)==VK_SUCCESS && handle;
            if(handle)vkDestroyPipeline(device,handle,nullptr);
            // A timeout or an oversized entry cannot discard earlier work.
            if(success && (restored || save(id,cache)))saved=true;
            vkDestroyPipelineCache(device,cache,nullptr);
        }
        return saved;
    }
    void close() noexcept {
        if(worker.joinable()) {
            {std::lock_guard<std::mutex> guard(mutex);stopping=true;}
            wake.notify_one();
            worker.join();
        }
        flush(true);
        for(auto& slot:slots)
            if(auto handle=slot.handle.load())vkDestroyPipeline(device,handle,nullptr);
    }
};
}
