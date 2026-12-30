#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/renderer.hpp"
#include <functional>
#include <optional>

namespace reamier::detail {

struct GpuError : std::runtime_error { using std::runtime_error::runtime_error; };

struct GpuCapacity : GpuError { using GpuError::GpuError; };
struct GpuInfo {
    std::uint64_t uploads=0, node_hits=0, peak_bytes=0, spills=0, retries=0;
    std::uint64_t dispatches=0, submissions=0, storage_mask=0, tiles=0, views=0;
    std::uint64_t fused=0, specialized=0;
    bool timeline = false;
    std::uint64_t timeline_completed=0; // last successful wait, across frames
    std::uint64_t decode_jobs=0,static_prefix_hits=0;
    std::uint64_t raw_group_hits=0,raw_stage_hits=0,raw_tile_hits=0;
    std::uint64_t resident_copies=0,resident_bytes=0,resident_evictions=0;
    std::uint64_t ram_copies=0,ram_ready=0,ram_pending=0,ram_peak=0,ram_retiring=0;
    bool shared = false, available = false, hardware = false, software = false;
    std::string vendor, renderer, version, error;
};

// Renderer-owned callbacks may opt into parallel decoding. Third-party callers
// default to serial callbacks. Only the queue owner touches the Vulkan device.
struct GpuWork {
    unsigned workers=0;
    std::uint64_t budget=0;
    std::vector<float>* capture=nullptr;
    std::uint64_t history_scope=0;
    DisplayTransfer display{};
};
// nullptr means a transparent source-time gap. Source timing is resolved once
// in Renderer, shared by both composition backends.
using Bridge = std::function<void(std::vector<float>&,Time,const Effect*,int,Working,const Clip*)>;
using DecodeClip = std::function<std::shared_ptr<const DecodedFrame>(const Clip&, Time)>;

#if defined(REAMIER_GPU_TEST_HOOKS)
// Compiled only in test builds. Forces a recoverable failure after actual
// shader passes so Renderer fallback is checked against a partially drawn frame.
void inject_gpu_failure_for_testing(int passes_before_failure);
// Delay observation only; the real GPU copy and queue fence still execute.
void hold_ram_fence_observation_for_testing(bool hold) noexcept;
#endif

struct GpuRamOffer { std::uint64_t scope=0; Time time{}; int w=0,h=0; };
struct GpuReplay { VulkanPreview view{}; bool ram=false; };

// Standalone installer path. Never borrows a host or MLT device.
bool warm_effect_cache() noexcept;

struct GpuConfig {
    bool allow_software=false,force_software=false,surface=false;
    int rows=0;
    std::uint64_t working_limit=RendererLimits::max_working_buffer_bytes, ram_limit=0;
    std::shared_ptr<preview_ram::Quota> preview_quota;
    std::shared_ptr<gpu_memory::Pool> heap_quota;
    std::shared_ptr<native_coverage::Mailbox> coverage{};
    void (*worker_start)() noexcept=nullptr;
    std::shared_ptr<pipeline::Activity> pipeline_activity{};
};

class GpuCompositor {
public:
    explicit GpuCompositor(GpuConfig);
    ~GpuCompositor();
    GpuCompositor(const GpuCompositor&) = delete;
    GpuCompositor& operator=(const GpuCompositor&) = delete;
    const GpuInfo& info() const noexcept;
    void clear_static_prefix() noexcept;
    GpuReplay replay(std::uint64_t scope,Time,int w,int h,std::uint64_t coverage=0);
    void offer_ram(GpuRamOffer);
    Frame render(const Scene& scene, Time time, const DecodeClip& decode,const Bridge& bridge={},const PreviewSink& sink={},Time following={},Frame* next=nullptr,GpuWork work={});
private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace reamier::detail
