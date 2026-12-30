// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace reamier::perf {
using Clock=std::chrono::steady_clock;
using Nanoseconds=std::uint64_t;
inline Nanoseconds ns() noexcept {
    return static_cast<Nanoseconds>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        Clock::now().time_since_epoch()).count());
}
constexpr Nanoseconds elapsed(Nanoseconds begin,Nanoseconds end) noexcept {
    return end>=begin ? end-begin : 0;
}
enum class Stage : unsigned {
    worker, renderer_init, scene_prepare, source_open_mlt, source_seek_api, source_pull_mlt, decoded_copy,
    compose_cpu, compose_gpu_host, display_cpu, upload_cpu, gpu_wait_cpu, gpu_readback_copy,
    gpu_submit_api, direct_present_api, native_paint_api, checkpoint_io, original_demux,
    original_seek_preroll, original_decode, original_convert, effect_pipeline, count
};
inline constexpr std::array<const char*,unsigned(Stage::count)> stage_names{
    "worker", "renderer_init", "scene_prepare", "source_open_mlt", "source_seek_api", "source_pull_mlt", "decoded_copy",
    "compose_cpu", "compose_gpu_host", "display_transform_cpu", "upload_staging_cpu", "gpu_wait_cpu",
    "gpu_readback_copy", "gpu_submit_api", "direct_present_api", "native_paint_api", "checkpoint_io",
    "original_demux", "original_seek_preroll", "original_decode", "original_convert", "effect_pipeline"
};
struct StageValue { Nanoseconds wall_ns=0; std::uint64_t count=0; };
using Values=std::array<StageValue,stage_names.size()>;
struct Sample {
    // Request owner reads only after the existing asynchronous workers join.
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free,"Viewer tracing requires lock-free 64-bit counters");
    std::array<std::atomic<Nanoseconds>,stage_names.size()> wall{};
    std::array<std::atomic<std::uint64_t>,stage_names.size()> count{};
    Sample() noexcept {reset();}
    void reset() noexcept {
        for(auto& v:wall) v.store(0,std::memory_order_relaxed);
        for(auto& v:count) v.store(0,std::memory_order_relaxed);
    }
    void record(Stage stage,Nanoseconds duration) noexcept {
        const auto n=unsigned(stage);
        wall[n].fetch_add(duration,std::memory_order_relaxed);
        count[n].fetch_add(1,std::memory_order_relaxed);
    }
    Values read() const noexcept {
        Values out{};
        for(std::size_t n=0;n<out.size();++n)
            out[n]={wall[n].load(std::memory_order_relaxed),count[n].load(std::memory_order_relaxed)};
        return out;
    }
};
inline thread_local Sample* current=nullptr;
// Joined worker hand-offs must bind their originating request explicitly.
struct Binding {
    Sample* prior;
    explicit Binding(Sample* sample) noexcept:prior(current){current=sample;}
    ~Binding(){current=prior;}
    Binding(const Binding&)=delete;
    Binding& operator=(const Binding&)=delete;
};
struct Scope {
    Sample* sample;
    Stage stage;
    Nanoseconds start;
    explicit Scope(Stage s,Sample* p=current) noexcept:sample(p),stage(s),start(p?ns():0){}
    ~Scope(){if(sample) sample->record(stage,elapsed(start,ns()));}
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
};
enum class Event : unsigned { viewer_closed, hidden, closing, no_snapshot, invalid, busy, repeat, submitted, submit_failed, accepted, stale, failed, discarded_on_close };
inline constexpr std::array<const char*,13> event_names{"viewer_closed","hidden","closing","no_snapshot","invalid","busy","repeat","submitted","submit_failed","accepted","stale","failed","discarded_on_close"};
enum class Route : unsigned { unreported,cpu,vulkan_software,vulkan_hardware };
inline constexpr std::array<const char*,4> route_names{"unknown","cpu","vulkan_software","vulkan_hardware"};
struct Ticket { std::uint64_t capture=0,id=0; Nanoseconds tick=0; };
constexpr bool belongs(bool running,std::uint64_t capture,std::uint64_t expected,std::uint64_t id) noexcept {
    return running && capture==expected && id!=0;
}
constexpr Event completion(bool current_generation,bool success) noexcept {
    return !success ? Event::failed : current_generation ? Event::accepted : Event::stale;
}
struct Row {
    Ticket ticket{};
    Event event=Event::viewer_closed;
    Nanoseconds at=0,begin=0,submitted=0,finished=0;
    std::uint64_t generation=0;
    std::int64_t frame=0;
    int width=0,height=0,viewer_w=0,viewer_h=0;
    Route route=Route::unreported;
    bool playing=false,direct_api_ok=false,surface_attempt=false,frame_to_paint=false;
    bool newer_frame_requested=false,result_observed=false,resident_viewer_hit=false;
    Values phases{};
    // Native presentation can complete before a later UI observation
    // rejects the request. Preserve that interval independently of 'at'.
    Nanoseconds present_begin=0,present_end=0;
    std::int64_t sampled_frame=0;
    std::uint64_t sequence=0,decodes=0,composes=0;
    bool clocked=false;
    Nanoseconds transfer_ready=0,slot=0,queue_begin=0,refresh=0;
};
class Capture {
public:
    static constexpr std::size_t capacity=768;
    static constexpr Nanoseconds duration=8'000'000'000ULL;
    // Only the UI timer and explicit UI actions write this class.
    void start(Nanoseconds now=ns()) noexcept {++epoch_;origin_=now;size_=0;running_=true;full_=false;}
    void stop() noexcept {running_=false;}
    Ticket tick(Nanoseconds now) noexcept {
        if(running_ && elapsed(origin_,now)>=duration) stop();
        if(!running_) return {};
        return {epoch_,++last_id_,now};
    }
    Ticket tick() noexcept {return running_ ? tick(ns()) : Ticket{};}
    bool append(const Row& row) noexcept {
        if(!belongs(running_,row.ticket.capture,epoch_,row.ticket.id)) return false;
        rows_[size_++]=row;
        if(size_==capacity){full_=true;stop();}
        return true;
    }
    bool active() const noexcept {return running_;}
    bool full() const noexcept {return full_;}
    std::size_t size() const noexcept {return size_;}
    Nanoseconds origin() const noexcept {return origin_;}
    const Row& operator[](std::size_t n) const noexcept {return rows_[n];}
private:
    std::array<Row,capacity> rows_{};
    std::size_t size_=0;
    std::uint64_t epoch_=0,last_id_=0;
    Nanoseconds origin_=0;
    bool running_=false,full_=false;
};
}
