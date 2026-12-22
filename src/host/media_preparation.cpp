
#include "media_preparation.hpp"
#include "command_log.hpp"
#include "media_log_policy.hpp"
#include "process.hpp"
#include "reamier/renderer.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace reamier::host {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using command_log::Level;
using Clock=std::chrono::steady_clock;

template<class... Args>
void media_event(Level level,std::string_view event,const char* format,Args... args) noexcept {
    char detail[192]{};
    std::snprintf(detail,sizeof(detail),format,args...);
    command_log::emit(level,"media",event,detail);
}

std::string rate_string(Rational rate) {
    return std::to_string(rate.numerator()) + "/" + std::to_string(rate.denominator());
}

Rational read_rational(const Json& value) {
    const auto text = value.get<std::string>();
    const auto slash = text.find('/');
    if (slash == std::string::npos || slash == 0 || text.find('/', slash + 1) != std::string::npos)
        throw std::runtime_error("Invalid rational in preparation manifest");
    std::size_t used_num = 0, used_den = 0;
    const auto numerator = std::stoll(text.substr(0, slash), &used_num);
    const auto denominator = std::stoll(text.substr(slash + 1), &used_den);
    if (used_num != slash || used_den != text.size() - slash - 1 || denominator <= 0)
        throw std::runtime_error("Invalid rational components in preparation manifest");
    return Rational(numerator, denominator);
}

bool sha256_string(const std::string& text) {
    return text.size() == 64 && std::all_of(text.begin(), text.end(), [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

struct RequestKey {
    std::string path;
    Rational fps;
    int stream;
    bool operator<(const RequestKey& other) const {
        if (path != other.path) return path < other.path;
        if (fps != other.fps) return fps < other.fps;
        return stream < other.stream;
    }
    std::string id() const { return "prepared:" + path + "\n" + rate_string(fps) + ":" + std::to_string(stream); }
};

struct SourceStamp {
    bool exists = false;
    std::uintmax_t size = 0;
    fs::file_time_type modified{};
    int error = 0;
    bool operator==(const SourceStamp& other) const {
        return exists == other.exists && size == other.size && modified == other.modified && error == other.error;
    }
    bool operator!=(const SourceStamp& other) const { return !(*this == other); }
};

SourceStamp source_stamp(const std::string& path) {
    SourceStamp result;
    const auto file = fs::u8path(path);
    std::error_code error;
    result.exists = fs::is_regular_file(file, error);
    if (error || !result.exists) { result.error = error.value(); return result; }
    result.size = fs::file_size(file, error);
    if (error) { result.error = error.value(); return result; }
    result.modified = fs::last_write_time(file, error);
    result.error = error.value();
    return result;
}

RequestKey make_key(const std::string& path, Rational fps, int stream) {
    if (path.empty() || fps <= Rational(0) || fps > Rational(240) || stream < 0)
        throw std::invalid_argument("Invalid preparation path, stored frame rate, or video ordinal");
    // Lexical normalization performs no media I/O on the host thread. The
    // normalizer resolves symlinks and hashes the original on its worker.
    return {fs::absolute(fs::u8path(path)).lexically_normal().u8string(), fps, stream};
}

PreparationResult pending(const RequestKey& key) {
    PreparationResult result;
    result.original_path = key.path;
    result.asset.id = key.id();
    result.asset.frame_rate = key.fps;
    result.asset.state = MediaState::preparing;
    return result;
}

PreparationResult load_manifest(const RequestKey& key, const std::string& process_output,
                                const std::string& cache_root) {
    const auto envelope = Json::parse(process_output);
    if (envelope.value("status", "") == "audio_only") {
        auto result = pending(key);
        result.asset.state = MediaState::unsupported;
        result.audio_only = true;
        return result;
    }
    const auto path = fs::weakly_canonical(fs::u8path(envelope.at("manifest_path").get<std::string>()));
    const auto root = fs::weakly_canonical(fs::u8path(cache_root));
    if (path.filename() != "manifest.json" || path.parent_path().parent_path() != root)
        throw std::runtime_error("Preparation returned a manifest outside its cache root");
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("Prepared manifest cannot be opened");
    const auto manifest = Json::parse(stream);
    if (manifest.at("schema_version") != 1 || manifest.at("status") != "ready")
        throw std::runtime_error("Preparation did not publish a supported ready manifest");
    const auto hash = manifest.at("output_sha256").get<std::string>();
    const auto source_hash = manifest.at("source_sha256").get<std::string>();
    const auto cache_key = manifest.at("cache_key").get<std::string>();
    if (!sha256_string(hash) || !sha256_string(source_hash) || !sha256_string(cache_key)
        || path.parent_path().filename().u8string() != cache_key)
        throw std::runtime_error("Preparation manifest has invalid content hashes");
    if (manifest.at("output_file") != "media.mkv" || manifest.at("normalized_stream_index") != 0
        || manifest.at("video_stream_ordinal") != key.stream || read_rational(manifest.at("fps")) != key.fps
        || read_rational(manifest.at("normalized_first_time_seconds")) != Rational(0))
        throw std::runtime_error("Preparation result disagrees with the requested media recipe");
    PreparationResult result = pending(key);
    result.manifest_path = path.u8string();
    result.original_content_hash = source_hash;
    result.asset.path = (path.parent_path() / "media.mkv").u8string();
    result.asset.content_hash = hash;
    result.asset.is_still_image = manifest.value("is_still_image", false);
    result.asset.hold_first_frame_before_start = manifest.value("hold_first_frame_before_start", false);
    result.asset.normalized_frame_count = manifest.at("normalized_frame_count").get<std::int64_t>();
    if (result.asset.normalized_frame_count <= 0)
        throw std::runtime_error("Prepared media must contain at least one stored frame");
    if (result.asset.is_still_image && (manifest.at("normalized_frame_count") != 1
            || manifest.at("original_timing").at("input_frame_count") != 1))
        throw std::runtime_error("Prepared still image must contain exactly one decoded frame");
    result.asset.video_stream_index = 0;
    result.asset.width = manifest.at("width").get<int>();
    result.asset.height = manifest.at("height").get<int>();
    if (result.asset.width <= 0 || result.asset.height <= 0 ||
        result.asset.width > RendererLimits::max_source_dimension || result.asset.height > RendererLimits::max_source_dimension
        || static_cast<std::uint64_t>(result.asset.width) * result.asset.height > RendererLimits::max_source_pixels
        || !fs::is_regular_file(fs::u8path(result.asset.path)))
        throw std::runtime_error("Prepared media file or dimensions are invalid");
    const auto& timing = manifest.at("original_timing");
    result.asset.normalization_start = read_rational(timing.at("normalization_start_seconds"));
    result.asset.logical_extent = TimeRange{read_rational(timing.at("logical_original_start_seconds")),
                                          read_rational(timing.at("logical_original_end_seconds"))};
    if (manifest.contains("hold_last_frame_until_seconds") && !manifest.at("hold_last_frame_until_seconds").is_null()) {
        result.asset.hold_last_frame_until = read_rational(manifest.at("hold_last_frame_until_seconds"));
        if (*result.asset.hold_last_frame_until <= result.asset.logical_extent->end
                || *result.asset.hold_last_frame_until != read_rational(timing.at("source_end_seconds")))
            throw std::runtime_error("Prepared last-frame hold must end after the logical video end");
    }
    result.original_common_epoch = read_rational(timing.at("container_epoch_seconds"));
    result.original_first_presentation = read_rational(timing.at("first_presentation_seconds"));
    result.original_first_pts = timing.at("first_pts").get<std::int64_t>();
    result.original_time_base = read_rational(timing.at("time_base"));
    if (result.asset.logical_extent->empty()
        || result.asset.logical_extent->start != result.asset.normalization_start
        || result.asset.logical_extent->duration() != read_rational(timing.at("logical_duration_seconds"))
        || result.original_first_presentation - result.original_common_epoch != result.asset.normalization_start
        || Rational(result.original_first_pts) * result.original_time_base != result.original_first_presentation)
        throw std::runtime_error("Prepared media timing metadata is inconsistent");
    result.asset.verified_mtime = fs::last_write_time(fs::u8path(result.asset.path)).time_since_epoch().count();
    result.asset.state = MediaState::ready;
    return result;
}

} // namespace

class MediaPreparation::Impl {
public:
    Impl(std::string script, std::string cache_root, std::string python,
         std::string ffmpeg, std::string ffprobe, std::chrono::seconds timeout, std::string backend_unavailable_reason)
        : script_(std::move(script)), cache_root_(fs::absolute(fs::u8path(cache_root)).lexically_normal().u8string()),
          python_(std::move(python)), ffmpeg_(std::move(ffmpeg)), ffprobe_(std::move(ffprobe)),
          backend_unavailable_reason_(std::move(backend_unavailable_reason)), timeout_(timeout),
          worker_([this] { run(); }) {}

    ~Impl() {
        {
            std::lock_guard<std::mutex> guard(mutex_);
            stopping_ = true;
            cancel_.store(true, std::memory_order_release);
        }
        wake_.notify_all();
        worker_.join();
    }

    PreparationResult request(const RequestKey& key, bool retry) {
        std::lock_guard<std::mutex> guard(mutex_);
        auto existing = results_.find(key);
        if (existing != results_.end() && (!retry || existing->second.asset.state == MediaState::preparing)) {
            if(existing->second.asset.state==MediaState::ready) {
                auto trace=traces_.find(key);
                if(trace!=traces_.end() && !trace->second.reported_reuse) {
                    trace->second.reported_reuse=true;
                    media_event(Level::trace,"result-reused","job=%llu in-memory-ready",trace->second.id);
                }
            }
            return existing->second;
        }
        auto result = pending(key);
        const auto id=++next_id_;
        traces_[key]={id,false};
        if (!backend_unavailable_reason_.empty()) {
            result.asset.state = MediaState::failed;
            result.error = backend_unavailable_reason_;
            results_[key] = result;
            generation_.fetch_add(1, std::memory_order_release);
            media_event(Level::error,"preparation-unavailable","job=%llu decoder-runtime-unavailable stream=%d",id,key.stream);
            return result;
        }
        results_[key] = result;
        jobs_.push_back({key,id,Clock::now()});
        media_event(Level::info,"preparation-queued","job=%llu trigger=%s queue=%zu stream=%d fps-num=%lld fps-den=%lld",
                    id,retry?"refresh":"source-request",jobs_.size(),key.stream,
                    static_cast<long long>(key.fps.numerator()),static_cast<long long>(key.fps.denominator()));
        wake_.notify_one();
        return result;
    }

    std::optional<PreparationResult> query(const RequestKey& key) const {
        std::lock_guard<std::mutex> guard(mutex_);
        const auto found = results_.find(key);
        if (found == results_.end()) return std::nullopt;
        return found->second;
    }

    void retain(const std::set<std::string>& live) {
        std::lock_guard<std::mutex> guard(mutex_);
        for (auto it = results_.begin(); it != results_.end();) {
            if (live.count(it->second.asset.id)) { ++it; continue; }
            stamps_.erase(it->first);
            traces_.erase(it->first);
            it = results_.erase(it);
        }
        const auto before=jobs_.size();
        jobs_.erase(std::remove_if(jobs_.begin(), jobs_.end(),
            [&](const auto& job) { return !live.count(job.key.id()); }), jobs_.end());
        if(before!=jobs_.size()) media_event(Level::trace,"queued-sources-detached","removed=%zu",before-jobs_.size());
        idle_.notify_all();
    }

    void wait_until_idle() {
        std::unique_lock<std::mutex> lock(mutex_);
        idle_.wait(lock, [&] { return jobs_.empty() && !active_; });
    }

    void run() {
        for (;;) {
            QueuedJob job;
            bool have_job = false;
            struct Watch { RequestKey key; SourceStamp original; std::string cache; std::optional<std::int64_t> mtime; };
            std::vector<Watch> watches;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait_for(lock, std::chrono::milliseconds(500), [&] { return stopping_ || !jobs_.empty(); });
                if (stopping_) return;
                if (!jobs_.empty()) {
                    job = std::move(jobs_.front()); jobs_.pop_front(); active_ = true; have_job = true;
                } else {
                    for (const auto& stamp : stamps_) {
                        const auto result = results_.find(stamp.first);
                        if (result != results_.end() && result->second.asset.state != MediaState::preparing)
                            watches.push_back({stamp.first, stamp.second, result->second.asset.path,
                                               result->second.asset.verified_mtime});
                    }
                }
            }
            if (!have_job) {
                for (const auto& watch : watches) {
                    if (cancel_.load(std::memory_order_acquire)) return;
                    const auto now = source_stamp(watch.key.path); // No host-thread filesystem I/O.
                    if (now == watch.original) {
                        if (!watch.mtime) continue;
                        const auto cache = source_stamp(watch.cache);
                        if (cache.exists && !cache.error && cache.modified.time_since_epoch().count() == *watch.mtime)
                            continue;
                    }
                    std::lock_guard<std::mutex> lock(mutex_);
                    const auto state = results_.find(watch.key);
                    const auto old_stamp = stamps_.find(watch.key);
                    if (state == results_.end() || old_stamp == stamps_.end()
                        || state->second.asset.state == MediaState::preparing || old_stamp->second != watch.original) continue;
                    state->second = pending(watch.key); // Immediately discard the old ready derivative.
                    old_stamp->second = now;
                    const auto id=++next_id_;
                    traces_[watch.key]={id,false};
                    jobs_.push_back({watch.key,id,Clock::now()});
                    media_event(Level::info,"preparation-requeued","job=%llu trigger=%s",
                                id,now!=watch.original?"source-changed":"derivative-changed-or-removed");
                    generation_.fetch_add(1, std::memory_order_release);
                }
                continue;
            }
            const auto& key=job.key;
            const auto started=Clock::now();
            const auto queue_ms=std::chrono::duration_cast<std::chrono::milliseconds>(started-job.enqueued).count();
            auto result = pending(key);
            const auto before = source_stamp(key.path);
            media_event(Level::info,"normalizer-launch-attempt","job=%llu wait-ms=%lld stream=%d source-regular=%d",
                        job.id,static_cast<long long>(queue_ms),key.stream,int(before.exists && !before.error));
            int exit_code=-1;
            bool validating=false;
            std::string_view failure;
            try {
                const auto process = run_process({
                    python_, "-X", "utf8", "-I", script_, key.path, cache_root_,
                    "--fps", rate_string(key.fps), "--video-stream", std::to_string(key.stream),
                    "--ffmpeg", ffmpeg_, "--ffprobe", ffprobe_, "--repair-cache", "--json",
                }, timeout_, &cancel_);
                exit_code=process.exit_code;
                if(exit_code!=0) failure=media_log::exit_reason(exit_code,cancel_.load(std::memory_order_acquire),
                    before.exists,before.error,process.output,ffmpeg_,ffprobe_);
                if (process.exit_code == 124)
                    throw std::runtime_error("Video preparation timed out. Check the source drive and retry with Refresh video.");
                if (process.exit_code != 0)
                    throw std::runtime_error("Media preparation exited " + std::to_string(process.exit_code) + ": " + process.output);
                validating=true;
                result = load_manifest(key, process.output, cache_root_);
            } catch (const std::exception& error) {
                if(failure.empty()) failure=media_log::exception_reason(validating,error.what(),python_);
                result.asset.state = MediaState::failed;
                result.error = error.what();
                if (result.error == "Cannot start " + python_)
                    result.error += ". Install Python 3.10+ or set REAMIER_PYTHON to its executable and restart REAPER.";
            } catch (...) {
                result.asset.state = MediaState::failed;
                result.error = "Unknown media preparation failure";
                if(failure.empty()) failure="unknown-preparation-failure";
            }
            const auto after = source_stamp(key.path);
            if (before != after) {
                result.asset = pending(key).asset;
                result.error = "Original media changed during preparation; retry to confirm its new contents";
                result.asset.state = MediaState::failed;
                failure="source-changed-during-preparation";
            }
            {
                std::lock_guard<std::mutex> guard(mutex_);
                const auto spent=static_cast<long long>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started).count());
                // A project may have closed while the subprocess was running.
                if (results_.count(key)) {
                    if(!failure.empty())
                        media_event(failure=="shutdown-cancelled"?Level::trace:Level::error,"preparation-failed",
                            "job=%llu exit=%d elapsed-ms=%lld reason=%.*s",job.id,exit_code,spent,int(failure.size()),failure.data());
                    else if(result.audio_only)
                        media_event(Level::info,"source-audio-only","job=%llu elapsed-ms=%lld",job.id,spent);
                    else
                        media_event(Level::info,"derivative-verified",
                            "job=%llu elapsed-ms=%lld frames=%lld dimensions=%dx%d",
                            job.id,spent,static_cast<long long>(result.asset.normalized_frame_count),result.asset.width,result.asset.height);
                    results_[key] = std::move(result);
                    stamps_[key] = before; // Requeue a source that changed during the conversion.
                } else media_event(Level::trace,"completion-detached","job=%llu exit=%d elapsed-ms=%lld",
                                   job.id,exit_code,spent);
                active_ = false;
                generation_.fetch_add(1, std::memory_order_release);
            }
            idle_.notify_all();
        }
    }

    std::atomic<std::uint64_t> generation_{0};
private:
    std::string script_, cache_root_, python_, ffmpeg_, ffprobe_, backend_unavailable_reason_;
    std::chrono::seconds timeout_;
    mutable std::mutex mutex_;
    std::condition_variable wake_, idle_;
    std::map<RequestKey, PreparationResult> results_;
    std::map<RequestKey, SourceStamp> stamps_;
    struct Trace { unsigned long long id; bool reported_reuse; };
    struct QueuedJob { RequestKey key; unsigned long long id; Clock::time_point enqueued; };
    std::map<RequestKey, Trace> traces_; // Same lifetime as results_, never exposed.
    std::deque<QueuedJob> jobs_;
    unsigned long long next_id_ = 0;
    std::atomic<bool> cancel_{false};
    bool active_ = false;
    bool stopping_ = false;
    std::thread worker_;
};

MediaPreparation::MediaPreparation(std::string script, std::string cache_root, std::string python,
                                   std::string ffmpeg, std::string ffprobe, std::chrono::seconds timeout,
                                   std::string backend_unavailable_reason)
    : impl_(std::make_unique<Impl>(std::move(script), std::move(cache_root), std::move(python),
                                   std::move(ffmpeg), std::move(ffprobe), timeout, std::move(backend_unavailable_reason))) {}
MediaPreparation::~MediaPreparation() = default;
PreparationResult MediaPreparation::request(const std::string& path, Rational fps, int ordinal) {
    return impl_->request(make_key(path, fps, ordinal), false);
}
std::optional<PreparationResult> MediaPreparation::query(const std::string& path, Rational fps, int ordinal) const {
    return impl_->query(make_key(path, fps, ordinal));
}
PreparationResult MediaPreparation::retry(const std::string& path, Rational fps, int ordinal) {
    return impl_->request(make_key(path, fps, ordinal), true);
}
std::uint64_t MediaPreparation::generation() const noexcept { return impl_->generation_.load(std::memory_order_acquire); }
void MediaPreparation::retain(const std::set<std::string>& live) { impl_->retain(live); }
void MediaPreparation::wait_until_idle() { impl_->wait_until_idle(); }

} // namespace reamier::host
