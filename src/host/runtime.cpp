#include "runtime.hpp"
#include "preview_playback.hpp"
#include "viewer_disk_policy.hpp"
#include "static_spans.hpp"
#include "reamier/original_media.hpp"
#include "command_log.hpp"
#include "reamier/point_registry.hpp"
#include "../render/spatial_footprint.hpp"
#include "../render/checkpoints.hpp"
#include "preview_archive.hpp"
#include "system_memory.hpp"
#include "edit_policy.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <stdexcept>

#ifdef __linux__
#include <sched.h>
#endif
#include <fstream>
namespace {
class PreviewPriority {
#ifdef _WIN32
    int priority=THREAD_PRIORITY_ERROR_RETURN;
#elif defined(__linux__)
    bool changed=false;
#endif
public:
    explicit PreviewPriority(bool active){
        if(!active) return;
#ifdef _WIN32
        priority=GetThreadPriority(GetCurrentThread());
        if(priority!=THREAD_PRIORITY_ERROR_RETURN && priority>THREAD_PRIORITY_BELOW_NORMAL)
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(__linux__)
        sched_param p{};
        changed=sched_getscheduler(0)==SCHED_OTHER && sched_setscheduler(0,SCHED_BATCH,&p)==0;
#endif
    }
    ~PreviewPriority(){
#ifdef _WIN32
        if(priority!=THREAD_PRIORITY_ERROR_RETURN) SetThreadPriority(GetCurrentThread(),priority);
#elif defined(__linux__)
        sched_param p{};
        if(changed) sched_setscheduler(0,SCHED_OTHER,&p);
#endif
    }
};
std::uint64_t available_memory(){
#ifdef _WIN32
    MEMORYSTATUSEX info{};
    info.dwLength=sizeof(info);
    if(GlobalMemoryStatusEx(&info)) return info.ullAvailPhys;
#elif defined(__linux__)
    std::ifstream mem("/proc/meminfo");
    std::string key,unit;
    std::uint64_t kb;
    while(mem>>key>>kb>>unit) if(key=="MemAvailable:") return kb*1024;
#endif
    return UINT64_MAX;
}
}

namespace reamier::host {
namespace {
using command_log::Level;
template<class... Args>
void render_event(Level level,std::string_view event,const char* format,Args... args) noexcept {
    char detail[176]{};
    std::snprintf(detail,sizeof(detail),format,args...);
    command_log::emit(level,"render",event,detail);
}
const char* requested_backend(RenderBackend value) noexcept {
    switch(value) {
    case RenderBackend::automatic: return "auto";
    case RenderBackend::gpu: return "vulkan";
    case RenderBackend::cpu: return "cpu";
    }
    return "unknown";
}
const char* render_error(RenderErrorCode code) noexcept {
    switch(code) {
    case RenderErrorCode::invalid_scene: return "invalid-scene";
    case RenderErrorCode::media_not_ready: return "media-not-ready";
    case RenderErrorCode::missing_media: return "media-missing";
    case RenderErrorCode::media_changed: return "media-changed";
    case RenderErrorCode::decode_failed: return "source-decode-failed";
    case RenderErrorCode::unsupported_effect: return "unsupported-effect";
    case RenderErrorCode::cancelled: return "superseded";
    }
    return "render-failed";
}
enum class BackendNotice { none, cpu, gpu_software, gpu_hardware, other };
BackendNotice render_backend(std::string_view active) noexcept {
    if(active=="cpu") return BackendNotice::cpu;
    if(active=="vulkan-software") return BackendNotice::gpu_software;
    if(active=="vulkan-hardware") return BackendNotice::gpu_hardware;
    return BackendNotice::other;
}
const char* backend_name(BackendNotice value) noexcept {
    switch(value) {
    case BackendNotice::cpu: return "cpu";
    case BackendNotice::gpu_software: return "vulkan-software";
    case BackendNotice::gpu_hardware: return "vulkan-hardware";
    default: return "unknown";
    }
}
} // namespace

std::optional<double> SampledParameter::sample(double frame) const {
    if (!values || values->empty() || !std::isfinite(frame)) return std::nullopt;
    const double local = frame - static_cast<double>(first_frame);
    if (local < 0 || local > static_cast<double>(values->size() - 1)) return std::nullopt;
    const auto i = static_cast<std::size_t>(local);
    const double a = (*values)[i];
    if (i + 1 == values->size() || local == i) return a;
    return a + ((*values)[i + 1] - a) * (local - i);
}

// Run once after edit reconciliation. Keep participants and dissolve phases
// intact while a source is offline. Both compositors use the enabled member
// at full strength when the other side of a dissolve is absent.
void PreparedProject::isolate_unavailable_media() {
    for (auto& track : scene.tracks) {
        if (!visible_track(scene,track)) continue;
        for (auto& clip : track.clips) {
            if (!clip.enabled || clip.kind != LayerKind::media) continue;
            const auto& asset = find_media(scene, clip.source_id);
            const auto loading=source_loading_jobs.find(asset.id);
            if(loading!=source_loading_jobs.end())viewer_sources.push_back({clip.range,loading->second,clip.owner});
            if (asset.state == MediaState::ready) continue;
            clip.enabled = false;
            if (asset.state == MediaState::preparing) pending = true;
            else if (export_error.empty()) {
                const auto detail = media_errors.find(asset.id);
                export_error = detail == media_errors.end() ? "Unavailable video: " + asset.id : detail->second;
            }
        }
    }
    std::stable_sort(viewer_sources.begin(),viewer_sources.end(),[](const auto& a,const auto& b) {
        return a.timeline.start<b.timeline.start;
    });
    source_loading_jobs.clear();
}

void RenderWorker::invalidate_preview(){
    ++epoch_;
    pending_.reset();
    // Only the worker populates hot_, and it drains retired_ before
    // starting work for a new epoch. No pixel destruction on a live seek.
    if(!hot_.empty())hot_.swap(retired_);
    window_={};
    bytes_=0;
    active_=nullptr;
    refresh_=false;
    wake_.notify_one(); // release an idle archive on its owner, outside the host callback
}
std::uint64_t RenderWorker::preview_size(){
    std::lock_guard<std::mutex> lock(mutex_);
    return bytes_;
}
bool RenderWorker::try_snapshot(void* id,std::shared_ptr<const PreparedProject>& out){
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock)return false;
    const auto it=projects_.find(id);
    out=it==projects_.end()?nullptr:it->second;
    return true;
}
bool RenderWorker::clock_current(const PreparedProject& project) const {
    return !window_.generation || (project.playback && project.playback->current(window_.generation));
}
std::shared_ptr<const Frame> RenderWorker::preview_now(void* id,
        const std::shared_ptr<const PreparedProject>& snapshot,double time,double fps,std::uint64_t generation){
    if(!snapshot || !std::isfinite(time))return {};
    const bool playing=generation!=0;
    std::unique_lock<std::mutex> lock(mutex_,std::defer_lock);
    if(playing){
        if(!lock.try_lock() || !snapshot->playback || !snapshot->playback->current(generation))return {};
    } else lock.lock();
    auto it=projects_.find(id);
    if(stopping_ || it==projects_.end() || it->second!=snapshot)return {};
    auto window=window_;
    const auto& quota=options_.preview_quota;
    const auto limit=cache_share(quota?quota->limit(preview_ram::Tier::history):options_.preview_bytes);
    const auto& scene=snapshot->scene;
    // Absorb consecutive requests at high frame rates within the existing
    // hot cache. With no history, use only the next delivery slot.
    const auto pixels=scene.width>0 && scene.height>0 ? std::uint64_t(scene.width)*scene.height : 0;
    const auto capacity=bridge_preview::slots(fps>=50,pixels,limit);
    const auto running=[&](double t){return running_==epoch_ && running_time_==t;};
    const auto ready=[&](double t){return running(t) || hot_.count(t);};
    const bool reset=window.observe(time,fps,generation,capacity,ready);
    if(active_!=snapshot.get() || reset){
        if(pending_)++preview_drops_;
        invalidate_preview();
        active_=snapshot.get();
        window={};
        window.observe(time,fps,generation,capacity,ready);
    }
    window_=window;
    requested_=playing?window_.key(time):time;
    const auto exact=hot_.find(requested_);
    const bool hit=exact!=hot_.end();
    auto candidate=exact;
    if(!hit && !playing){
        auto upper=hot_.upper_bound(time);
        if(upper!=hot_.begin() && time-std::prev(upper)->first<=0.5)candidate=std::prev(upper);
    }
    std::shared_ptr<const Frame> image;
    if(bridge_preview::deliver(playing,hit,candidate!=hot_.end()))
        image=candidate->second.frame;
    if(hit){
        ++preview_hits_;
        exact->second.touch=++tick_;
    } else ++preview_fallbacks_;
    const auto missing=window_.missing(ready);
    const auto choice=bridge_preview::plan(playing,window_.count!=0,hit,!scene.capture,
                                           missing==window_.count);
    const auto target=choice==2?window_.next[missing]:requested_;
    const bool enqueue=choice && !running(target);
    if(pending_ && (!enqueue || pending_->time!=target)){
        ++preview_drops_;
        pending_.reset();
    }
    if(enqueue && !pending_){
        pending_=PreviewRequest{id,snapshot,target,choice==2};
        wake_.notify_one();
    }
    if(!clock_current(*snapshot))return {};
    return image; // Bridge handoff
}
void RenderWorker::finish_preview(const Job& job,std::shared_ptr<const Frame> frame,const std::string& warning,
                                  preview_ram::Lease prepaid){
    // Carry the prepaid decoded allocation through every early exit in
    // destruction order (payload first, charge second).
    struct Candidate {
        preview_ram::Lease prepaid;
        std::shared_ptr<const Frame> frame;
    } incoming{std::move(prepaid),std::move(frame)};
    auto& candidate=incoming.frame;
    std::lock_guard<std::mutex> lock(mutex_);
    running_=0;
    if(stopping_ || job.epoch!=epoch_ || job.configuration_generation!=configuration_generation_ ||
       !clock_current(*job.project))return;
    if(job.forecast)window_.completed(job.forecast_start);
    const bool current=publish_preview(active_==job.project.get(),
        job.configuration_generation==configuration_generation_,requested_==job.time);
    if(current && !warning.empty()) errors_[job.id]=warning.substr(0,4096);
    // A frame completed just behind playback can feed the fallback cache.
    // Never evict the exact frame or send a host refresh for a fallback.
    const bool recent=!window_.generation && requested_>job.time &&
        requested_-job.time<=0.5 && !hot_.count(requested_);
    const bool future=window_.contains(job.time);
    if(!candidate || !keep_preview(active_==job.project.get(),current || future,true,recent)) return;
    const auto cost=candidate->rgba.size();
    // The unchanged no-quota mode keeps its old retention behavior. With a
    // shared owner, active delivery may use a different, bounded allowance.
    const auto quota=job.options.preview_quota;
    auto limit=std::max<std::uint64_t>(cost,cache_share(job.options.preview_bytes));
    if(quota){
        const auto bytes=candidate->rgba.capacity();
        const auto cache=cache_share(quota->limit(preview_ram::Tier::history));
        const auto acquire=[&](preview_ram::Tier tier){
            if(incoming.prepaid)return incoming.prepaid.move_to(tier);
            incoming.prepaid=preview_ram::Lease::take(quota,tier,bytes);
            return bool(incoming.prepaid);
        };
        const bool history=bytes<=cache && acquire(preview_ram::Tier::history);
        const bool next=future && job.time==window_.next[0];
        if(!history && ((!current && !next) || !acquire(preview_ram::Tier::delivery))) return;
        limit=history?cache:cost;
        candidate=preview_ram::pin(std::move(candidate),std::move(incoming.prepaid));
    }
    while(!hot_.empty() && !preview_admission(bytes_,cost,limit)){
        // A just-delivered image can be newer by LRU than the next
        // prediction. Preserve that prediction when space is tight.
        auto victim=std::min_element(hot_.begin(),hot_.end(),[&](const auto& a,const auto& b){
            return bridge_preview::evict_before(window_.contains(a.first),window_.contains(b.first),
                                               a.second.touch,b.second.touch);
        });
        bytes_-=victim->second.frame->rgba.size();
        evicted_.emplace_back(victim->first,std::move(victim->second.frame));
        hot_.erase(victim);
    }
    if(hot_.emplace(job.time,Entry{std::move(candidate),++tick_}).second) bytes_+=cost;
    if(current) refresh_=true;
    if(job.forecast && !pending_ && jobs_.empty() && window_.count && cost<=limit/window_.count){
        const auto i=window_.missing([&](double t){return hot_.count(t);});
        if(i<window_.count)pending_=PreviewRequest{job.id,job.project,window_.next[i],true};
    }
}

RenderWorker::RenderWorker(RendererOptions options,std::function<void()> hook) : options_(options), before_preview_(std::move(hook)), thread_([this] { run(); }) {
    diagnostics_.requested_backend = options.backend;
    diagnostics_.fallback_reason = "Renderer has not rendered a frame yet";
}
RenderWorker::~RenderWorker() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    thread_.join();
}
void RenderWorker::publish(void* project, std::shared_ptr<const PreparedProject> state) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto old = projects_.find(project);
    const auto last = errors_.find(project);
    if (old != projects_.end() && last != errors_.end() && state->export_error.empty() &&
        last->second == old->second->export_error) errors_.erase(last);
    if(old!=projects_.end() && old->second.get()==active_ && old->second!=state) invalidate_preview();
    projects_[project] = std::move(state);
}
void RenderWorker::forget(void* project) {
    // Project close runs on the host UI. Drop our delivery reference
    // before returning, outside the lock. A client retaining the frame
    // still owns its charge. Live seeks use the worker retirement path.
    decltype(hot_) closing;
    std::lock_guard<std::mutex> lock(mutex_);
    auto old=projects_.find(project);
    if(old!=projects_.end() && old->second.get()==active_){
        closing.swap(hot_);
        invalidate_preview();
    }
    projects_.erase(project);
    errors_.erase(project);
}
std::shared_ptr<const PreparedProject> RenderWorker::snapshot(void* project) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = projects_.find(project);
    return it == projects_.end() ? nullptr : it->second;
}
Frame RenderWorker::render(void* project, double time, double fps) {
    return render(snapshot(project), time, fps);
}
Frame RenderWorker::render(std::shared_ptr<const PreparedProject> project, double time, double fps,
                           bool offline, std::string* warning) {
    if (!std::isfinite(time) || !std::isfinite(fps) || fps <= 0)
        throw std::invalid_argument("Invalid host video timestamp or frame rate");
    if (!project) throw std::runtime_error("Project snapshot is not ready");
    auto job = std::make_unique<Job>();
    job->time = time;
    if (offline && !project->ready()) {
        if (!project->error.empty()) throw std::runtime_error(project->error);
        throw std::runtime_error(project->export_error.empty() ? "Video preparation is still in progress" : project->export_error);
    }
    job->offline=offline;
    job->preview = !offline && warning;
    auto result = job->result.get_future();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_)
            throw std::runtime_error("Project snapshot is not ready");
        job->project = std::move(project);
        job->options = options_;
        job->configuration_generation = configuration_generation_;
        Job* owner=nullptr;
        if(offline && !job->project->scene.capture) {
            auto same=[&](const Job& other) {
                return share_export(other.offline,job->project==other.project,
                    job->configuration_generation==other.configuration_generation,job->time==other.time);
            };
            if(exporting_ && same(*exporting_)) owner=exporting_;
            else for(auto& queued:jobs_) if(same(*queued)) { owner=queued.get(); break; }
        }
        if(owner) {
            owner->followers.emplace_back(std::move(job->result));
            ++export_joins_;
        } else jobs_.push_back(std::move(job));
    }
    wake_.notify_one();
    auto completed = result.get();
    if (warning) *warning = std::move(completed.second);
    return std::move(completed.first);
}
void RenderWorker::error(void* project, const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex_);
    errors_[project] = message.substr(0, 4096);
}
std::string RenderWorker::last_error(void* project) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = errors_.find(project);
    return it == errors_.end() ? std::string{} : it->second;
}
void RenderWorker::clear_error(void* project) {
    std::lock_guard<std::mutex> lock(mutex_);
    errors_.erase(project);
}
void RenderWorker::reset_renderer() {
    std::lock_guard<std::mutex> lock(mutex_);
    invalidate_preview();
    ++configuration_generation_;
}
void RenderWorker::configure(RendererOptions options) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (options_.backend == options.backend && options_.allow_software_vulkan == options.allow_software_vulkan &&
        options_.software_only==options.software_only && options_.tile_rows==options.tile_rows && options_.buffer_limit==options.buffer_limit && options_.preview_bytes==options.preview_bytes &&
        options_.preview_quota==options.preview_quota && options_.heap_quota==options.heap_quota && options_.auto_preview_ram==options.auto_preview_ram &&
        rv::disk::same(options_,options) &&
        options_.compress_preview==options.compress_preview &&
        options_.preview_divisor==options.preview_divisor && options_.workers==options.workers &&
        options_.parallel_bytes==options.parallel_bytes && options_.checkpoint_directory==options.checkpoint_directory) return;
    options_ = options;
    invalidate_preview();
    ++configuration_generation_;
}
RendererOptions RenderWorker::configuration() {
    std::lock_guard<std::mutex> lock(mutex_);
    return options_;
}
RendererDiagnostics RenderWorker::diagnostics() {
    std::lock_guard<std::mutex> lock(mutex_);
    auto result=diagnostics_;
    result.cancelled_jobs=cancelled_jobs_;
    result.joined+=export_joins_;
    result.preview_hits=preview_hits_;
    result.preview_drops=preview_drops_;
    result.preview_fallbacks=preview_fallbacks_;
    result.archive_hits=archive_hits_;
    result.hot_bytes=bytes_;
    return result;
}
// Prediction is only safe for immutable snapshots with point-in-time effects.
// Each clip resolves its own source time (including reverse and remapped time).
static bool predictable(const Scene& scene) {
    if(scene.placebo_finish || !scene.ocio_config.empty()) return false;
    auto known=[](const auto& effects){
        for(const auto& fx:effects) {
            auto spec=point_effect(fx.service);
            if(fx.enabled && spec && reamier::detail::temporal_effect(spec->id)) return false;
            if(fx.enabled && !spec && fx.service!="reamier.brightness" && fx.service!="reamier.opacity" &&
               fx.service!="reamier.transform" && fx.service!="reamier.time_remap") return false;
        }
        return true;
    };
    for(const auto& track:scene.tracks){
        if(!known(track.effects)) return false;
        for(const auto& clip:track.clips) if(!known(clip.effects)) return false;
    }
    return true;
}
static bool current_sources(const Scene& scene) {
    for(const auto& asset:scene.media){
        if(!asset.verified_mtime || !asset.exr_path.empty()) return false;
        std::error_code ec;
        auto stamp=std::filesystem::last_write_time(std::filesystem::u8path(asset.path),ec);
        if(ec || stamp.time_since_epoch().count()!=*asset.verified_mtime) return false;
        if(asset.verified_size && (std::filesystem::file_size(std::filesystem::u8path(asset.path),ec)!=*asset.verified_size || ec)) return false;
        if(asset.direct_original && original::file_identity(asset.path)!=asset.original_file_identity) return false;
    }
    return true;
}
void RenderWorker::run() {
    PreviewArchive archive;
    spans::Context static_spans;
    bool pressure=false;
    std::unique_ptr<Job> ahead;
    std::optional<Frame> predicted;
    std::shared_ptr<const PreparedProject> owner;
    Time predicted_time;
    std::uint64_t settings=0,hits=0;
    std::unique_ptr<Renderer> renderer;
    std::uint64_t renderer_generation = 0;
    BackendNotice last_backend=BackendNotice::none;
    bool last_fallback=false, last_omission=false, decode_seen=false, archive_seen=false, ahead_seen=false;
    std::string_view last_failure;
    for (;;) {
        std::unique_ptr<Job> job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            const auto stale=[&]{return archive.epoch() && archive.epoch()!=epoch_;};
            if(!ahead) wake_.wait(lock, [&] { return stopping_ || pending_ || !jobs_.empty() || stale() || !retired_.empty(); });
            if (stopping_ && jobs_.empty()) return;
            if(!retired_.empty()){
                decltype(retired_) discard;
                discard.swap(retired_);
                lock.unlock();
                continue;
            }
            if(stale()) {
                // A closed project or a smaller budget may never submit
                // another preview. Drop its RAM and spool without holding
                // the mutex used by the REAPER video callback.
                lock.unlock();
                archive.reset(0,0,0,false);
                evicted_.clear();
                continue;
            }
            // If the matching request arrived before we woke up, keep the
            // prediction and let the queued job consume it after validation.
            const Job* front=jobs_.empty()?nullptr:jobs_.front().get();
            if(!front && pending_){
                ahead.reset();
                auto request=std::move(*pending_);
                pending_.reset();
                if(!clock_current(*request.project))continue;
                if(request.forecast){
                    // A pending request may have been chosen while a slower
                    // render was in progress. Rebase it on the latest cost.
                    const auto ready=[&](double t){return hot_.count(t);};
                    window_.retarget(window_.count,ready);
                    const auto i=window_.missing(ready);
                    if(i==window_.count)continue;
                    request.time=window_.next[i];
                }
                try {
                    job=std::make_unique<Job>();
                    job->id=request.id;
                    job->project=std::move(request.project);
                    job->time=request.time;
                    job->epoch=epoch_;
                    job->preview=true;
                    job->forecast=request.forecast;
                    job->forecast_start=window_.steps;
                    job->options=options_;
                    job->configuration_generation=configuration_generation_;
                } catch(const std::bad_alloc&) {
                    ++preview_drops_;
                    continue;
                }
                running_=job->epoch;
                running_time_=job->time;
            } else if(ahead && take_prediction(front!=nullptr,front && front->offline,
                    front && front->project==ahead->project,front && front->time==ahead->time,
                    front && front->configuration_generation==ahead->configuration_generation))
                job=std::move(ahead);
            else {
                job=std::move(jobs_.front());
                jobs_.pop_front();
                if(job->offline) exporting_=job.get();
                ahead.reset();
            }
        }
        const auto started=std::chrono::steady_clock::now();
        try {
            PreviewPriority priority(job->epoch!=0);
            if(job->epoch){
                const auto quota=job->options.preview_quota;
                if(quota)sample_preview_ram(quota);
                const auto keep=quota?quota->limit(preview_ram::Tier::history):
                    trim_bytes(job->options.preview_bytes,available_memory(),pressure?3ULL<<30:2ULL<<30);
                const bool low=quota?quota->pressured():keep<job->options.preview_bytes;
                if(quota || low)job->options.preview_bytes=low?0:keep;
                if(archive.epoch()!=job->epoch || pressure!=low)
                    archive.reset(job->epoch,cache_share(job->options.preview_bytes),
                                  disk_shares(job->options.disk_bytes,!job->options.checkpoint_directory.empty()).bridge,
                                  job->options.compress_preview,quota);
                if(pressure!=low) render_event(Level::trace,"preview-cache-policy","%s",
                    low?"history-disabled-memory-pressure":"history-resumed");
                pressure=low;
                preview_ram::Lease decoded;
                if(auto cached=archive.load(job->epoch,job->time,&decoded)){
                    if(!archive_seen) {
                        archive_seen=true;
                        render_event(Level::trace,"frame-reused","preview-archive");
                    }
                    {std::lock_guard<std::mutex> guard(mutex_); ++archive_hits_;}
                    finish_preview(*job,std::move(cached),{},std::move(decoded));
                    evicted_.clear();
                    continue;
                }
                if(before_preview_) before_preview_();
            }
            const auto& prepared = *job->project;
            if (!prepared.error.empty()) throw std::runtime_error(prepared.error);
            Scene scene = prepared.scene;
            scene.snapshot=job->project;
            scene.preview_history=job->preview;
            scene.speculative=job->speculative || job->forecast;
            scene.available_bytes=trim_bytes(UINT64_MAX,available_memory(),2ULL<<30);
            if(job->epoch || job->speculative) {
                bool admitted=false;
                if(job->epoch) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    admitted=job->epoch==epoch_ && requested_==job->time;
                }
                scene.cancelled=[this,task=job.get(),admitted] {
                    std::lock_guard<std::mutex> lock(mutex_);
                    const bool same=task->configuration_generation==configuration_generation_ && !stopping_;
                    if(task->epoch) {
                        const bool recent=!window_.generation && requested_>task->time && requested_-task->time<=0.5 &&
                                          !hot_.count(requested_);
                        const bool valid=same && task->epoch==epoch_ && clock_current(*task->project);
                        return stop_work(false,keep_preview(valid,requested_==task->time ||
                            window_.contains(task->time),admitted,recent),!jobs_.empty());
                    }
                    const auto* front=jobs_.empty()?nullptr:jobs_.front().get();
                    const bool match=front && front->offline && front->project==task->project &&
                                     front->time==task->time;
                    return stop_work(false,same,pending_ || (front && !match));
                };
            }
            if(scene.automation_key.empty() && prepared.automation.empty()) scene.automation_key="static";
            scene.float_baked=job->preview ? prepared.preview_float : prepared.export_float;
            scene.baked=job->preview ? prepared.preview_bake : prepared.export_bake;
            if (job->preview && !prepared.proxies.empty())
                for (auto& track : scene.tracks) for (auto& clip : track.clips)
                    if (clip.kind==LayerKind::media)
                        clip.source_id=prepared.video_source(clip.id,clip.source_id,job->preview);
            // Unknown effects and original-pixel fits keep their full coordinate system.
            int divisor=1;
            if(job->epoch && job->options.preview_divisor>1 && predictable(scene)){
                bool scalable=true;
                for(const auto& tr:scene.tracks) for(const auto& c:tr.clips)
                    if(c.fit==FitMode::original || !c.parent.empty() || !c.parent_keys.empty()) scalable=false;
                if(scalable) divisor=job->options.preview_divisor;
            }
            scene.width=preview_edge(scene.width,divisor,job->epoch!=0);
            scene.height=preview_edge(scene.height,divisor,job->epoch!=0);
            const auto fps = scene.frame_rate.to_double();
            const double grid = job->time * fps;
            if (std::abs(grid) > 1e12)
                throw std::runtime_error("Host video timestamp is outside the supported frame range");
            const auto index = static_cast<std::int64_t>(std::llround(grid));
            const bool on_grid = std::abs(grid - static_cast<double>(index)) <= 1e-5;
            const auto render_time = on_grid ? frame_time(index, scene.frame_rate) : Time::from_seconds(job->time);
            scene.animation = [&](const std::string& id, const std::string& param, Time time) -> std::optional<double> {
                for (const auto& curve : prepared.automation)
                    if (curve.effect_id == id && curve.parameter_id == param)
                    {
                        auto value=curve.sample(time.to_double()*fps);
                        if(value && (param=="translate_x" || param=="translate_y")) *value/=divisor;
                        return value;
                    }
                return std::nullopt;
            };
            auto apply = [&](std::vector<Effect>& effects) {
                for (auto& effect : effects) {
                    for (const auto& curve : prepared.automation) {
                        if (curve.effect_id != effect.id) continue;
                        if (const auto value = curve.sample(on_grid ? static_cast<double>(index) : grid))
                            effect.parameters[curve.parameter_id] = *value;
                    }
                }
            };
            for (auto& track : scene.tracks) {
                apply(track.effects);
                for (auto& clip : track.clips) if (clip.owner.empty() && clip.range.contains(render_time))
                    apply(clip.effects);
            }
            if(divisor>1){
                auto scale=[&](auto& effects){
                    for(auto& fx:effects) if(fx.service=="reamier.transform")
                        for(auto& kv:fx.parameters) if(kv.first=="translate_x" || kv.first=="translate_y") kv.second/=divisor;
                };
                for(auto& tr:scene.tracks){
                    scale(tr.effects);
                    for(auto& c:tr.clips) scale(c.effects);
                }
            }
            if (!renderer || renderer_generation != job->configuration_generation) {
                renderer.reset();
                renderer = std::make_unique<Renderer>(job->options);
                renderer_generation = job->configuration_generation;
                last_backend=BackendNotice::none;
                last_fallback=last_omission=decode_seen=archive_seen=ahead_seen=false;
                last_failure={};
                render_event(Level::trace,"worker-renderer-ready","configuration=%llu requested=%s",
                    static_cast<unsigned long long>(renderer_generation),requested_backend(job->options.backend));
            }
            scene.static_prefix.reset();scene.raw_graph.reset();
            if(on_grid && index>=0) {
                auto plan=static_spans.plan(job->project,index,scene.width,scene.height,
                                            job->preview,job->configuration_generation);
                if(plan.reopen) {
                    renderer=std::make_unique<Renderer>(job->options);
                    predicted.reset();owner.reset();
                }
                scene.static_prefix=std::move(plan.raw);
                scene.raw_graph=std::move(plan.graph);
            }
            std::string warning;
            bool eligible=!scene.capture && job->offline && on_grid && permit_ahead(job->offline,on_grid,
                                      predictable(scene),current_sources(scene));
            bool hit=hit_ahead(eligible && predicted.has_value(),owner==job->project,
                               render_time==predicted_time,settings==job->configuration_generation);
            Frame frame;
            if(hit){
                frame=std::move(*predicted); ++hits;
                if(!ahead_seen) { ahead_seen=true; render_event(Level::trace,"frame-reused","export-ahead"); }
            }
            predicted.reset();
            owner.reset();
            bool paired=false;
            if(!hit && eligible && !job->speculative && prepared.automation.empty() &&
               (!scene.static_prefix || index+1<scene.static_prefix->after) &&
               job->options.backend!=RenderBackend::cpu){
                Frame following;
                auto nextTime=frame_time(index+1,scene.frame_rate);
                frame=renderer->render_pair(scene,render_time,nextTime,following);
                if(!following.rgba.empty()){
                    paired=true;
                    predicted=std::move(following);
                    owner=job->project;
                    predicted_time=nextTime;
                    settings=job->configuration_generation;
                }
            } else if(!hit) frame=job->preview ? renderer->preview(scene,render_time,warning)
                                        : renderer->render(scene,render_time);
            if((scene.static_prefix || (scene.raw_graph && !scene.raw_graph->media.empty())) && !static_spans.valid(prepared)) {
                predicted.reset();owner.reset();renderer.reset();
                throw RenderError(RenderErrorCode::cancelled,"Static source changed during render");
            }
            if(job->speculative){
                if(eligible){
                    predicted=std::move(frame);
                    owner=job->project;
                    predicted_time=render_time;
                    settings=job->configuration_generation;
                }
                continue;
            }
            if(!paired && eligible && frame.rgba.size()<=(64ULL<<20)){
                auto next=std::make_unique<Job>();
                next->time=frame_time(index+1,scene.frame_rate).to_double();
                next->project=job->project;
                next->configuration_generation=job->configuration_generation;
                next->options=job->options;
                next->offline=next->speculative=true;
                next->preview=false;
                ahead=std::move(next);
            }
            {
                auto report=renderer->diagnostics();
                std::lock_guard<std::mutex> lock(mutex_);
                if (may_report(bool(renderer), job->configuration_generation, configuration_generation_)) {
                    const auto backend=render_backend(report.active_backend);
                    const bool fallback=!report.fallback_reason.empty();
                    if(last_backend!=backend || last_fallback!=fallback) {
                        const auto elapsed=static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now()-started).count());
                        render_event(fallback ? Level::warning : Level::info,"worker-frame",
                            "requested=%s active=%s cpu-frames=%llu gpu-frames=%llu dimensions=%dx%d elapsed-ms=%lld fallback=%d",
                            requested_backend(job->options.backend),backend_name(backend),
                            static_cast<unsigned long long>(report.cpu_frames),static_cast<unsigned long long>(report.gpu_frames),
                            frame.width,frame.height,elapsed,int(fallback));
                        last_backend=backend;
                        last_fallback=fallback;
                    }
                    if(!decode_seen && (report.cpu_decode_frames || report.original_decode_frames || report.gpu_decode_jobs)) {
                        decode_seen=true;
                        render_event(Level::info,"worker-source-read","mlt-decoded-frames=%llu original-decoded-frames=%llu gpu-decode-jobs=%llu",
                          static_cast<unsigned long long>(report.cpu_decode_frames),
                          static_cast<unsigned long long>(report.original_decode_frames),
                          static_cast<unsigned long long>(report.gpu_decode_jobs));
                    }
                    const bool omitted=!warning.empty(); // Only Renderer::preview sets this on source omission.
                    if(omitted && !last_omission)
                        render_event(Level::warning,"preview-source-omitted","renderer-rejected-source");
                    last_omission=omitted;
                    last_failure={};
                    diagnostics_ = std::move(report);
                }
                diagnostics_.ahead_hits=hits;
                exporting_=nullptr;
            }
            if(job->epoch){
                finish_preview(*job,std::make_shared<const Frame>(std::move(frame)),warning);
                if(!pressure) for(const auto& e:evicted_){
                    {
                        std::lock_guard<std::mutex> guard(mutex_);
                        if(stopping_ || pending_ || !jobs_.empty() || epoch_!=job->epoch) break;
                    }
                    try { archive.store(e.first,*e.second); }
                    catch(const std::bad_alloc&){break;}
                }
                evicted_.clear();
                continue;
            }
            // Detach first. Never copy large frames under the queue lock.
            for(auto& follower:job->followers) {
                try { follower.set_value({frame,warning}); }
                catch(...) { follower.set_exception(std::current_exception()); }
            }
            job->result.set_value({std::move(frame), std::move(warning)});
        } catch (...) {
            // Repeated playback failures must not swamp commands or FFmpeg
            // diagnostics. Re-emit when the failure changes or rendering recovers.
            if(!job->speculative) {
                std::string_view reason="render-failed";
                try { throw; }
                catch(const RenderError& e) { reason=render_error(e.code()); }
                catch(const std::exception&) {}
                catch(...) {}
                if(reason!="superseded" && reason!=last_failure) {
                    last_failure=reason;
                    render_event(Level::error,"worker-frame-failed","mode=%s reason=%.*s",
                      job->preview?"preview":"render",int(reason.size()),reason.data());
                }
            }
            if(job->epoch){
                try { throw; }
                catch(const RenderError& e){
                    if(e.code()==RenderErrorCode::cancelled) {
                        { std::lock_guard<std::mutex> lock(mutex_); ++cancelled_jobs_; }
                        finish_preview(*job,{},{});
                    } else finish_preview(*job,{},e.what());
                }
                catch(const std::exception& e){finish_preview(*job,{},e.what());}
                catch(...){finish_preview(*job,{},"Preview failed");}
                continue;
            }
            if(job->speculative) { predicted.reset(); owner.reset(); continue; }
            if (renderer) {
                auto report=renderer->diagnostics();
                std::lock_guard<std::mutex> lock(mutex_);
                if (may_report(bool(renderer), job->configuration_generation, configuration_generation_))
                    diagnostics_ = std::move(report);
                diagnostics_.ahead_hits=hits;
            }
            { std::lock_guard<std::mutex> lock(mutex_); exporting_=nullptr; }
            for(auto& follower:job->followers) follower.set_exception(std::current_exception());
            job->result.set_exception(std::current_exception());
        }
    }
}
} // namespace reamier::host
