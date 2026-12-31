#pragma once

// SPDX-License-Identifier: GPL-3.0-or-later

#include "reamier/model.hpp"
#include "reamier/preview_ram_quota.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <stdexcept>
#include <string>
#include <vector>

namespace reamier {
namespace pipeline { class Activity; }
namespace gpu_memory { class Pool; }
namespace native_coverage {class Mailbox;}
// Borrowed VkDevice and tightly packed VkBuffer after completion. RGBA32F
// unless the native playback lease explicitly identifies packed RGBA8.
// Both formats retain display alpha with premultiplied RGB.
// Finish access during the callback. Do not reenter the renderer.
struct VulkanPreview { void* device; void* buffer;
    void* instance=nullptr; void* physical=nullptr; void* queue=nullptr;
    unsigned family=0;
    std::shared_ptr<void>* presentation=nullptr;
    bool packed_rgba8=false;
};
using PreviewSink=std::function<void(VulkanPreview texture,int width,int height)>;

namespace preview_ownership {
constexpr bool reusable(bool held) noexcept {return !held;}
constexpr bool consumable(bool held,bool consumer) noexcept {return held && consumer;}
}
// One reserved, GPU-complete private Viewer buffer. Move to the WSI worker
// without retaining a borrowed callback argument. The anchor owns the renderer
// device and prevents reuse until the final copy completes or the lease drops.
class CompletedPreview {
    friend class Renderer;
    std::shared_ptr<void> anchor_;
    void *device_{},*buffer_{},*instance_{},*physical_{},*queue_{};
    unsigned family_{};
    std::shared_ptr<void>* presentation_{};
    int width_{},height_{};
    bool history_hit_=false,ram_hit_=false,packed_rgba8_=false;
    std::function<void()> offer_after_present_;
    CompletedPreview(std::shared_ptr<void> anchor,VulkanPreview handles,int w,int h,bool history_hit=false,
                     bool ram_hit=false,std::function<void()> offer={}):
        anchor_(std::move(anchor)),device_(handles.device),buffer_(handles.buffer),
        instance_(handles.instance),physical_(handles.physical),queue_(handles.queue),
        family_(handles.family),presentation_(handles.presentation),width_(w),height_(h),history_hit_(history_hit),ram_hit_(ram_hit),
        packed_rgba8_(handles.packed_rgba8),offer_after_present_(std::move(offer)) {}
public:
    CompletedPreview()=default;
    CompletedPreview(CompletedPreview&&) noexcept=default;
    CompletedPreview& operator=(CompletedPreview&&) noexcept=default;
    CompletedPreview(const CompletedPreview&)=delete;
    CompletedPreview& operator=(const CompletedPreview&)=delete;
    explicit operator bool() const noexcept {return bool(anchor_);}
    bool replayed() const noexcept {return bool(anchor_) && history_hit_;}
    bool replayed_from_ram() const noexcept {return bool(anchor_) && ram_hit_;}
    // The caller must finish all native reads of the buffer before returning.
    // Unused, rejected and exceptional paths release the same one-slot lease.
    bool consume(const std::function<bool(VulkanPreview,int,int)>& present) && {
        auto owner=std::move(anchor_);
        const bool shown=preview_ownership::consumable(bool(owner),bool(present)) &&
            present({device_,buffer_,instance_,physical_,queue_,family_,presentation_,packed_rgba8_},width_,height_);
        // Only the completed WSI owner (after its final read and present
        // acceptance) may offer this immutable frame. The anchor still pins
        // the renderer while offering a job; the job itself never owns it.
        if(shown && offer_after_present_) {
            try {offer_after_present_();} catch(...) {} // optional history never invalidates output
        }
        return shown;
    }
};


Affine compose(const Affine&, const Affine&);
Affine inverse(const Affine&);
double parent_key_time(const Clip&, Time);
Affine transform_matrix(const Effect&);
Affine parent_matrix(const Scene&, const Clip&, Time,const ParameterEvaluator& evaluator={});
std::vector<Effect> evaluated(const Scene&, const std::vector<Effect>&, Time);
std::vector<Effect> inherited(const Scene&, const Clip&, Time);
std::vector<std::array<float,3>> preview_color_ramp(const Effect&,int space,const std::vector<float>& positions,bool display);

// Owned, tightly packed, premultiplied RGBA8. Fully transparent pixels are
// canonical (0,0,0,0). Color arithmetic is in the SDR encoded RGB domain.
struct Frame {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
    std::size_t stride() const noexcept { return static_cast<std::size_t>(width) * 4; }
};

// Viewer-only, borrowed for the duration of complete_preview. These are
// post-display bytes, never inputs to effects, inspection or export.
struct DisplayTransfer {
    const Frame* replay=nullptr;
    Frame* capture=nullptr;
    bool packed=false;
    bool require_copy=false;
    std::uint64_t reserve_bytes=0; // leave this much host RAM for the rest of the loop
};

// Either straight RGBA8 or linear premultiplied RGBA32F for EXR. This is a
// different type from the premultiplied composited Frame above.
struct DecodedFrame {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
    std::vector<float> linear_premultiplied;
    // Identity of an immutable, validated decoded sample. Never keyed by time alone.
    std::shared_ptr<const int> sample_token;
};

enum class RenderBackend { automatic, cpu, gpu };

struct RendererOptions {
    RenderBackend backend = RenderBackend::cpu;
    // Explicit GPU mode may opt into CPU devices. Auto retries on a
    // dedicated software instance before using the experimental CPU path.
    bool allow_software_vulkan = false;
    bool software_only = false;
    int tile_rows = 0; // Zero selects a bounded automatic strip height.
    std::uint64_t buffer_limit=1024ULL*1024*1024;
    std::uint64_t preview_bytes=preview_ram::estimate({}); // until the first host memory sample
    std::uint64_t disk_bytes=0;
    bool compress_preview=true;
    int preview_divisor=1;
    // Zero workers is the deterministic serial reference.
    unsigned workers=4;
    std::uint64_t parallel_bytes=256ULL<<20;
    std::string checkpoint_directory{};
    bool viewer_surface=false;
    bool viewer_ram_history=false;
    bool auto_preview_ram=true;
    std::shared_ptr<preview_ram::Quota> preview_quota;
    std::shared_ptr<gpu_memory::Pool> heap_quota;
    std::shared_ptr<native_coverage::Mailbox> viewer_coverage{};
    // Idle rendering can lower its private Vulkan thread's priority without
    // modifying the caller, audio callback, or foreground presentation.
    void (*worker_start)() noexcept=nullptr;
    // The idle-only Viewer cache never borrows from the Bridge or export.
    bool auto_viewer_disk=false;
    std::uint64_t viewer_auto_bytes=1ULL<<30; // independent Viewer disk default
    std::uint64_t viewer_disk_bytes=0; // dedicated manual cap, zero for legacy shared mode
    std::shared_ptr<pipeline::Activity> pipeline_activity{};
    std::string viewer_cache_parent{}; // empty selects the REAPER resource default
};

struct RendererDiagnostics {
    std::uint64_t raw_group_hits=0, raw_stage_hits=0, raw_tile_hits=0;
    std::uint64_t static_prefix_hits=0, gpu_static_prefix_hits=0;
    std::size_t cpu_tractor_builds = 0;
    std::uint64_t scheduled=0, joined=0, cancelled_jobs=0, parallel_peak=0;
    std::uint64_t feedback_jobs=0, checkpoint_writes=0, checkpoint_hits=0;
    bool gpu_timeline=false, gpu_shared_device=false;
    std::uint64_t gpu_decode_jobs=0;
    // Successful, validated, non-cached MLT source frame reads (CPU decoding
    // is also used by the Vulkan compositor). Generated frames are not reads.
    std::uint64_t cpu_decode_frames=0, original_decode_frames=0;
    // Async source activity can cross request boundaries. Keep its lifetime
    // counts separate from work attributed to a foreground draw.
    std::uint64_t source_worker_frames=0,source_ready_hits=0,source_joins=0,source_buffer_bytes=0;
    RenderBackend requested_backend = RenderBackend::cpu;
    std::string active_backend = "cpu";
    bool gpu_available = false;
    bool hardware_accelerated = false;
    bool software_vulkan = false;
    std::string vk_vendor, vk_renderer, vk_version;
    std::string fallback_reason;
    std::uint64_t ahead_hits=0;
    std::uint64_t preview_hits=0,preview_drops=0,preview_fallbacks=0,archive_hits=0,hot_bytes=0;
    std::uint64_t sample_hits=0, gpu_uploads=0, gpu_node_hits=0, gpu_peak_bytes=0, gpu_spills=0, gpu_retries=0;
    std::uint64_t gpu_dispatches=0, gpu_submissions=0, gpu_storage_mask=0, gpu_tiles=0, gpu_views=0;
    std::uint64_t gpu_fused=0, gpu_specialized=0;
    std::uint64_t gpu_frames = 0, cpu_frames = 0, gpu_attempts = 0;
    std::uint64_t direct_presentations = 0;
    std::uint64_t resident_viewer_hits=0,resident_viewer_copies=0,resident_viewer_bytes=0,resident_viewer_evictions=0;
    std::uint64_t viewer_ram_hits=0,viewer_ram_copies=0,viewer_ram_ready_bytes=0,viewer_ram_pending_bytes=0;
    std::uint64_t viewer_ram_host_peak=0,viewer_ram_gpu_retiring_bytes=0;
};

enum class RenderErrorCode {
    invalid_scene,
    media_not_ready,
    missing_media,
    media_changed,
    decode_failed,
    unsupported_effect,
    cancelled,
};

class RenderError : public std::runtime_error {
public:
    RenderError(RenderErrorCode code, std::string message);
    RenderErrorCode code() const noexcept { return code_; }
private:
    RenderErrorCode code_;
};

// Hard limits for the reference CPU path. Portrait canvases use the same pixel
// budget. Decoder-internal allocations and frames retained by callers are not
// included in the compositor's per-call working-buffer budget.
struct RendererLimits {
    static constexpr int max_canvas_dimension = 4096;
    static constexpr std::uint64_t max_canvas_pixels = 4096ULL * 2304;
    static constexpr int max_source_dimension = 16384;
    static constexpr std::uint64_t max_source_pixels = 64ULL * 1024 * 1024;
    static constexpr std::size_t max_cached_decoders = 16;
    static constexpr std::uint64_t max_cached_source_pixels = max_source_pixels;
    static constexpr std::uint64_t max_working_buffer_bytes = 1024ULL * 1024 * 1024;
};

struct DecoderCacheStats {
    std::size_t resident_decoders = 0;
    std::uint64_t resident_source_pixels = 0;
    std::uint64_t opened_decoders = 0;
    std::uint64_t evicted_decoders = 0;
};

// MLT performs silent source decoding. CPU and optional Vulkan compositors use
// the same encoded-RGB, premultiplied fit/effect/dissolve/source-over semantics.
// Calls on one renderer are serialized. Independent decoders own separate locks.
// The MLT factory and external filter calls have their own synchronization.
// A GPU failure disables that backend and recomputes the same scene and time
// on CPU. Media/effect errors still throw; no previously rendered frame is used.
class Renderer {
public:
    explicit Renderer(std::string mlt_repository_path = {}, RendererOptions options = {});
    explicit Renderer(RendererOptions options, std::string mlt_repository_path = {});
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    Renderer(Renderer&&) = delete;
    Renderer& operator=(Renderer&&) = delete;

    Frame render(const Scene& scene, Time absolute_project_time);
    // False requests the normal host frame path. No CPU image is allocated for presentation.
    bool present(const Scene&,Time,const PreviewSink&);
    bool preview_busy() const noexcept;
    // History scope zero disables residency. Viewer supplies a stable nonzero
    // scope only for independently verified, immutable display inputs.
    CompletedPreview complete_preview(const Scene&,Time,std::uint64_t history_scope=0,bool ram_if_shown=false,DisplayTransfer transfer={});
    // A preview may omit unavailable sources. The supplied scene is a private
    // per-frame copy. Export and callers of render() remain strict.
    Frame preview(Scene& scene, Time time, std::string& warning);
    // A speculative failure leaves next empty. The requested frame stays strict.
    Frame render_pair(const Scene&,Time,Time following,Frame& next);
    Frame render_frame(const Scene& scene, std::int64_t frame_index);
    void clear_cache();
    DecoderCacheStats decoder_cache_stats() const;
    RendererDiagnostics diagnostics() const;
    std::vector<std::string> openfx_filters() const;

private:
    class Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace reamier
