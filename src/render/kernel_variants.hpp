// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "checkpoints.hpp"
#include "reamier/pipeline_policy.hpp"
#include "compute_spv.h"
#include "fusion.hpp"
#include <vulkan/vulkan.h>
#include <condition_variable>
#include <cstdlib>
#include <thread>

namespace reamier::detail {
// Separate snapshots for fusion and spatial effects. Data is optional and
// specific to the device, driver, shader and process ABI.
class PipelineFile {
    static constexpr std::size_t limit=16u<<20;
    std::filesystem::path path;
    VkPhysicalDeviceProperties caps;
    HistoryKey seed;
    static std::filesystem::path directory() {
        if(auto dir=std::getenv("REAMIER_KERNEL_CACHE")) return std::filesystem::u8path(dir);
#ifdef _WIN32
        if(auto dir=_wgetenv(L"LOCALAPPDATA")) return std::filesystem::path(dir)/"ReaMier"/"kernels";
#else
        if(auto dir=std::getenv("XDG_CACHE_HOME"); dir && *dir=='/')
            return std::filesystem::path(dir)/"reamier"/"kernels";
        if(auto dir=std::getenv("HOME"); dir && *dir=='/')
            return std::filesystem::path(dir)/".cache"/"reamier"/"kernels";
#endif
        return {};
    }
public:
    explicit PipelineFile(const VkPhysicalDeviceProperties& info,int effect=0):caps(info) {
        auto dir=directory();
        if(!dir.is_absolute()) return;
        HistoryKey id;
        id.fields(std::string(kernel_hash),caps.vendorID,caps.deviceID,caps.driverVersion,sizeof(void*));
        id.bytes(caps.pipelineCacheUUID,VK_UUID_SIZE);
        // One large spatial snapshot can exceed the bound after only a
        // handful of effects. Keep the existing fusion key for ID zero.
        const int spatial=pipeline::cache_id(effect);
        if(spatial) {
            id.fields(spatial);
            seed=id; // also reject a valid file copied from another effect
        }
        path=dir/(id.str()+(spatial?".fxcache":".vkcache"));
    }
    std::vector<char> read() const {
        if(path.empty()) return {};
        std::ifstream in(path,std::ios::binary|std::ios::ate);
        const std::streamoff size=in.tellg();
        VkPipelineCacheHeaderVersionOne header{};
        if(size<std::streamoff(sizeof(header)+32) || size>std::streamoff(limit+32)) return {};
        in.seekg(0);
        std::string expected(32,' ');
        std::vector<char> data(static_cast<std::size_t>(size-32));
        if(!in.read(expected.data(),32) || !in.read(data.data(),size-32)) return {};
        auto key=seed; key.bytes(data.data(),data.size());
        std::memcpy(&header,data.data(),sizeof(header));
        const bool identity=header.vendorID==caps.vendorID && header.deviceID==caps.deviceID &&
            !std::memcmp(header.pipelineCacheUUID,caps.pipelineCacheUUID,VK_UUID_SIZE);
        const bool valid=header.headerSize==sizeof(header) && header.headerVersion==VK_PIPELINE_CACHE_HEADER_VERSION_ONE;
        if(!pipeline::reusable(identity,valid,key.str()==expected,data.size())) return {};
        return data;
    }
    bool save(VkDevice device,VkPipelineCache cache) const {
        if(path.empty() || !cache) return false;
        std::size_t n=0;
        if(vkGetPipelineCacheData(device,cache,&n,nullptr)!=VK_SUCCESS || !n || n>limit) return false;
        std::vector<char> data(n);
        if(vkGetPipelineCacheData(device,cache,&n,data.data())!=VK_SUCCESS) return false;
        auto checksum=seed; checksum.bytes(data.data(),n);
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(),ec);
        if(ec) return false;
        static std::atomic<unsigned> serial{0};
        auto temp=path;
        temp+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())
              +"."+std::to_string(++serial)+".tmp";
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        if(!out) return false;
        out.write(checksum.str().data(),32);
        out.write(data.data(),std::streamsize(n));
        out.close();
        if(out) std::filesystem::rename(temp,path,ec);
        if(out && !ec) return true;
        std::filesystem::remove(temp,ec);
        return false;
    }
};

// One producer (the render worker), one compiler, immutable keys, no eviction
// while a command buffer might still name a pipeline. Saturation uses generic.
class KernelVariants {
    struct Entry {
        unsigned code=0;
        VkPipeline pipeline{};
        std::atomic<bool> ready{false};
    };
    std::array<Entry,32> entries{};
    unsigned count=0;
    std::mutex mutex;
    std::condition_variable wake;
    bool stopping=false;
    std::thread worker;
    VkDevice device{};
    VkComputePipelineCreateInfo base{};
    VkPhysicalDeviceProperties caps{};
    void compile() noexcept {
        VkPipelineCache cache{};
        bool dirty=false;
        try {
            PipelineFile file(caps);
            auto data=file.read();
            VkPipelineCacheCreateInfo ci{};
            ci.sType=VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
            ci.initialDataSize=data.size();
            ci.pInitialData=data.empty()?nullptr:data.data();
            if(vkCreatePipelineCache(device,&ci,nullptr,&cache)!=VK_SUCCESS) cache=VK_NULL_HANDLE;
            for(unsigned i=0;;++i) {
                {
                    std::unique_lock<std::mutex> guard(mutex);
                    wake.wait(guard,[&]{return stopping || i<count;});
                    if(stopping) break;
                }
                auto& e=entries[i];
                VkSpecializationMapEntry spec{0,0,sizeof(e.code)};
                VkSpecializationInfo params{1,&spec,sizeof(e.code),&e.code};
                auto cp=base;
                cp.stage.pSpecializationInfo=&params;
                VkPipeline handle{};
                if(vkCreateComputePipelines(device,cache,1,&cp,nullptr,&handle)==VK_SUCCESS) {
                    e.pipeline=handle;
                    e.ready.store(true,std::memory_order_release);
                    dirty=true;
                } else if(handle) vkDestroyPipeline(device,handle,nullptr);
            }
            if(dirty) file.save(device,cache);
        } catch(...) {
            // Cache I/O and compilation are optional. No queue access here.
        }
        if(cache) vkDestroyPipelineCache(device,cache,nullptr);
    }
public:
    void initialize(VkDevice d,const VkComputePipelineCreateInfo& info,
                    const VkPhysicalDeviceProperties& props) {
        device=d; base=info; caps=props;
    }
    VkPipeline select(unsigned code,VkPipeline generic) {
        for(unsigned i=0;i<count;++i) {
            auto& e=entries[i];
            if(e.code==code)
                return specialized_key(code,e.code,e.ready.load(std::memory_order_acquire)) ?
                    e.pipeline : generic;
        }
        if(count<entries.size() && !stopping) {
            if(!worker.joinable()) {
                try { worker=std::thread([this]{compile();}); }
                catch(const std::system_error&) { stopping=true; return generic; }
            }
            {
                std::lock_guard<std::mutex> guard(mutex);
                entries[count++].code=code;
            }
            wake.notify_one();
        }
        return generic;
    }
    // Called only after the queue has retired and before shader/layout teardown.
    void close() {
        if(worker.joinable()) {
            { std::lock_guard<std::mutex> guard(mutex); stopping=true; }
            wake.notify_one();
            worker.join();
        }
        for(auto& entry:entries)
            if(entry.pipeline) vkDestroyPipeline(device,entry.pipeline,nullptr);
    }
};
}
