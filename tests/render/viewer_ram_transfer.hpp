// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include "reamier/vulkan_heap_quota.hpp"
#include "../../src/render/windows_loader.hpp"
#include "../../src/render/gpu_compositor.hpp"
#include <vulkan/vulkan.h>
#include <chrono>
#include <cstring>
#include <iostream>
#include <thread>

namespace viewer_ram_test {
using namespace reamier;
#ifdef _WIN32
using namespace reamier::detail; // use the already-owned private loader
#endif
inline void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
inline void checked(VkResult status){require(status==VK_SUCCESS,"Test Vulkan readback failed");}

// Test only. The real RAM replay neither maps nor reads pixels on the CPU.
inline std::vector<std::uint8_t> read_fp32(VulkanPreview v,int w,int h) {
    struct Readback {
        VkDevice d{};
        VkQueue queue{};
        VkBuffer b{};
        VkDeviceMemory m{};
        VkCommandPool p{};
        VkFence f{};
        bool inflight=false,mapped=false;
        ~Readback(){
            if(inflight)vkWaitForFences(d,1,&f,VK_TRUE,UINT64_MAX);
            if(mapped)vkUnmapMemory(d,m);
            if(f)vkDestroyFence(d,f,nullptr);
            if(p)vkDestroyCommandPool(d,p,nullptr);
            if(b)vkDestroyBuffer(d,b,nullptr);
            if(m)vkFreeMemory(d,m,nullptr);
        }
    } r{VkDevice(v.device),VkQueue(v.queue)};
    const auto size=16ULL*std::uint64_t(w)*h;
    VkBufferCreateInfo buf{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    buf.size=size;buf.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    checked(vkCreateBuffer(r.d,&buf,nullptr,&r.b));
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(r.d,r.b,&req);
    VkPhysicalDeviceMemoryProperties mem{};
    vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice(v.physical),&mem);
    constexpr auto flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    std::uint32_t slot=0;
    for(;slot<mem.memoryTypeCount;++slot)
        if((req.memoryTypeBits&(1u<<slot)) && (mem.memoryTypes[slot].propertyFlags&flags)==flags)break;
    require(slot<mem.memoryTypeCount,"No coherent test readback memory");
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize=req.size;allocation.memoryTypeIndex=slot;
    checked(vkAllocateMemory(r.d,&allocation,nullptr,&r.m));
    checked(vkBindBufferMemory(r.d,r.b,r.m,0));
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.queueFamilyIndex=v.family;
    checked(vkCreateCommandPool(r.d,&pool,nullptr,&r.p));
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool=r.p;ai.commandBufferCount=1;
    VkCommandBuffer cmd{};
    checked(vkAllocateCommandBuffers(r.d,&ai,&cmd));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    checked(vkBeginCommandBuffer(cmd,&begin));
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
    VkBufferCopy copy{0,0,size};
    vkCmdCopyBuffer(cmd,VkBuffer(v.buffer),r.b,1,&copy);
    barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                         0,1,&barrier,0,nullptr,0,nullptr);
    checked(vkEndCommandBuffer(cmd));
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    checked(vkCreateFence(r.d,&fence,nullptr,&r.f));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
    checked(vkQueueSubmit(r.queue,1,&submit,r.f));
    r.inflight=true;
    checked(vkWaitForFences(r.d,1,&r.f,VK_TRUE,UINT64_MAX));
    r.inflight=false;
    void* pixels=nullptr;
    checked(vkMapMemory(r.d,r.m,0,size,0,&pixels));r.mapped=true;
    std::vector<std::uint8_t> out(size);
    std::memcpy(out.data(),pixels,size);
    return out;
}

using RawWitness=void(*)(const std::vector<std::uint8_t>&,int,int);
inline void verify(bool shared=false,RawWitness witness=nullptr){
    RendererOptions options;
    options.backend=RenderBackend::gpu;options.software_only=options.allow_software_vulkan=true;options.viewer_surface=true;options.viewer_ram_history=true;
    if(shared) {
        options.heap_quota=std::make_shared<gpu_memory::Pool>();
        options.preview_quota=std::make_shared<preview_ram::Quota>();
        options.preview_quota->configure(16*preview_ram::MiB,false);
    }
    const auto charged=[&](const RendererDiagnostics& d) {
        const auto expected=d.resident_viewer_bytes+d.viewer_ram_pending_bytes+d.viewer_ram_ready_bytes;
        return !shared || (options.heap_quota->stats().optional==expected &&
                           options.preview_quota->used(preview_ram::Tier::history)==expected);
    };
    Renderer renderer(options);
    Scene scene;scene.width=64;scene.height=64;scene.frame_rate=24;
    scene.snapshot=std::make_shared<int>(1);
    VideoTrack track;track.id="video";
    for(int i=0;i<7;++i){
        Clip clip;
        clip.id=clip.take_id=clip.participant_id="solid-"+std::to_string(i);
        clip.kind=LayerKind::solid;clip.source_id="generated";clip.rgb=0x5e891a+i*15;
        clip.range={Time(i,24),Time(i+1,24)};
        track.clips.push_back(clip);
    }
    scene.tracks={track};
    auto first=renderer.complete_preview(scene,Time(0),1,true);
    if(!first || first.replayed()) throw std::runtime_error("Initial native picture unavailable: "+renderer.diagnostics().fallback_reason);
    std::vector<std::uint8_t> original;
    require(std::move(first).consume([&](VulkanPreview v,int w,int h){
        original=read_fp32(v,w,h);
        if(original.size()!=64*64*16)return false;
        float center[4]{};
        std::memcpy(center,original.data()+16*(32*64+32),sizeof(center));
        return center[0]>.3f && center[1]>.45f && center[2]>.05f && center[3]==1.f;
    }),"Initial native picture could not be read");
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while(renderer.diagnostics().viewer_ram_copies==0){
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
        auto probe=renderer.complete_preview(scene,Time(0),1,true);
        require(probe.replayed() && !probe.replayed_from_ram(),"Unexpected initial-tier replay");
        require(std::move(probe).consume([](auto,int,int){return true;}),"Stopped request was rejected");
        require(std::chrono::steady_clock::now()<deadline,"No fence-certified RAM copy");
    }
    for(int i=1;i<6;++i){
        auto miss=renderer.complete_preview(scene,Time(i,24),1,false);
        require(bool(miss) && !miss.replayed() && std::move(miss).consume([](auto,int,int){return true;}),
                "Foreground native miss did not stay available");
    }
    const auto before=renderer.diagnostics();
    auto replay=renderer.complete_preview(scene,Time(0),1,false);
    const auto after=renderer.diagnostics();
    require(replay.replayed_from_ram() && after.viewer_ram_hits==before.viewer_ram_hits+1 &&
        after.cpu_decode_frames==before.cpu_decode_frames && after.gpu_decode_jobs==before.gpu_decode_jobs &&
        after.gpu_dispatches==before.gpu_dispatches && after.gpu_submissions==before.gpu_submissions &&
        after.direct_presentations==before.direct_presentations && after.viewer_ram_copies==1,
        "GPU-evicted frame decoded or composited instead of replaying RAM");
    std::vector<std::uint8_t> witnessed;
    require(std::move(replay).consume([&](VulkanPreview v,int w,int h){
        auto data=read_fp32(v,w,h);
        const bool exact=data==original;
        if(witness && exact)witnessed=std::move(data);
        return exact;
    }),"RAM changed the exact pre-WSI RGBA32F buffer bytes");
    // Called only after the known RAM replay has released its presentation
    // lease; this optional fixture never runs in the installed Viewer.
    if(witness)witness(witnessed,scene.width,scene.height);
    scene.snapshot=std::make_shared<int>(2);
    auto stale=renderer.complete_preview(scene,Time(0),1,false);
    require(bool(stale) && !stale.replayed() && renderer.diagnostics().viewer_ram_ready_bytes==0,
        "Changed snapshot reused a stale RAM buffer");
    require(after.viewer_ram_host_peak>0 && after.viewer_ram_host_peak<=(64ULL<<20),
        "RAM host peak was not bounded");

#if defined(REAMIER_GPU_TEST_HOOKS)
    // Delayed observation models a transfer that has not retired. The real
    // software-Vulkan fence is merely not read; we still exercise ownership
    // while submitting intervening draws, then check stale disposal.
    reamier::detail::hold_ram_fence_observation_for_testing(true);
    struct Restore {~Restore(){reamier::detail::hold_ram_fence_observation_for_testing(false);}} restore;
    stale={};
    auto held=renderer.complete_preview(scene,Time(0),1,true);
    require(held.replayed() && !held.replayed_from_ram(),"Cooling control did not start resident");
    require(std::move(held).consume([](auto,int,int){return true;}),"Cooling control rejected");
    auto t=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while(renderer.diagnostics().viewer_ram_pending_bytes==0){
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
        auto poll=renderer.complete_preview(scene,Time(0),1,true);
        if(renderer.diagnostics().viewer_ram_pending_bytes) break;
        require(std::move(poll).consume([](auto,int,int){return true;}) &&
                std::chrono::steady_clock::now()<t,"No pending Vulkan RAM probe");
    }
    require(renderer.diagnostics().viewer_ram_ready_bytes==0,"Pending buffer was published");
    for(int i=1;i<6;++i){
        auto current=renderer.complete_preview(scene,Time(i,24),1,false);
        require(bool(current) && std::move(current).consume([](auto,int,int){return true;}),
                "Pending history prevented foreground preview");
    }
    const auto retiring=renderer.diagnostics();
    require(retiring.viewer_ram_gpu_retiring_bytes>=original.size() && retiring.viewer_ram_pending_bytes>=original.size() &&
        !retiring.viewer_ram_ready_bytes && charged(retiring),"Eviction lost the in-flight source or exposed pending RAM");
    auto old=renderer.complete_preview(scene,Time(0),1,false);
    require(bool(old) && !old.replayed(),"Incomplete RAM survived the real resident eviction");
    old={};
    scene.snapshot=std::make_shared<int>(3);
    auto invalid=renderer.complete_preview(scene,Time(0),1,false);
    require(bool(invalid) && !invalid.replayed() && renderer.diagnostics().viewer_ram_pending_bytes &&
        !renderer.diagnostics().viewer_ram_ready_bytes && charged(renderer.diagnostics()),"Stale transfer was freed early or replayed");
    invalid={};
    reamier::detail::hold_ram_fence_observation_for_testing(false);
    auto cleaned=renderer.complete_preview(scene,Time(0),1,false);
    const auto ended=renderer.diagnostics();
    require(bool(cleaned) && !cleaned.replayed_from_ram() && !ended.viewer_ram_gpu_retiring_bytes &&
        !ended.viewer_ram_pending_bytes && !ended.viewer_ram_ready_bytes && ended.viewer_ram_copies==1 && charged(ended),
        "Invalidated complete RAM did not retire without publishing");
#endif
    if(shared) std::cout<<"Shared heap/host quota: pending target and retiring source charged until its fence; no stale publication\n";
    std::cout<<"Viewer RAM transfer: exact "<<original.size()
             <<" display-referred FP32 bytes after GPU eviction; no new decode/dispatch; stale rejection passed\n";
}
}
