#pragma once

#include "reamier/model.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <set>

namespace reamier::host {

struct PreparationResult {
    MediaAsset asset;
    bool audio_only = false;
    std::string original_path;
    std::string original_content_hash;
    std::string manifest_path;
    std::string error;
    Time original_common_epoch;
    Time original_first_presentation;
    std::int64_t original_first_pts = 0;
    Rational original_time_base{1};
};

struct PreparationActivity {
    std::size_t queued=0;
    std::optional<std::chrono::seconds> running;
};

// Nonblocking, single-worker Video preparation. The worker never calls REAPER.
// Sound keeps original_path. Prepared files and these derived states are not RPP
// authority. A repeated request returns the existing state; failures do not
// retry automatically without an observed source change. An idle worker polls
// source size/mtime every 500 ms, invalidates changed results, then prepares them.
// Explicit retry also detects same-size/same-mtime content edits by rehashing.
class MediaPreparation {
public:
    MediaPreparation(std::string script, std::string cache_root,
                     std::string python = "python3", std::string ffmpeg = "ffmpeg",
                     std::string ffprobe = "ffprobe",
                     std::chrono::seconds timeout = std::chrono::seconds(3600),
                     std::string backend_unavailable_reason = {});
    ~MediaPreparation();
    MediaPreparation(const MediaPreparation&) = delete;
    MediaPreparation& operator=(const MediaPreparation&) = delete;

    PreparationResult request(const std::string& original_path, Rational stored_fps,
                              int video_ordinal = 0);
    std::optional<PreparationResult> query(const std::string& original_path, Rational stored_fps,
                                         int video_ordinal = 0) const;
    PreparationResult retry(const std::string& original_path, Rational stored_fps,
                            int video_ordinal = 0);
    std::uint64_t generation() const noexcept; // Invalidation or completion.
    PreparationActivity activity(const std::set<std::string>& project_sources) const;

    // Only for explicit blocking preparation/actions/tests. Normal host capture
    // uses request/query and observes generation; it does not wait on the worker.
    // Drop queued jobs and file watches no longer referenced by any open project.
    void retain(const std::set<std::string>& live);
    void wait_until_idle();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace reamier::host
