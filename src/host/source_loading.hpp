// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/model.hpp"
#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace reamier::host::source_loading {
using Clock=std::chrono::steady_clock;
enum class Stage { audio_only, ready, queued, opening, failed };
struct Job {
    std::atomic<Stage> stage{Stage::queued};
    const Clock::time_point since=Clock::now();
};
struct Range { TimeRange timeline; std::shared_ptr<const Job> job; std::string owner{}; };
struct Readout { Stage stage; long long seconds; };
inline bool eligible(Time start,Time end,Time now) { return !(now<start) && now<end; }
inline std::optional<Readout> at(const std::vector<Range>& ranges,Time time,Clock::time_point now,
                                 std::string_view owner={}) {
    std::optional<Readout> best;
    for(const auto& range:ranges) {
        if(time<range.timeline.start) break;
        if(range.owner!=owner || !eligible(range.timeline.start,range.timeline.end,time)) continue;
        const auto stage=range.job->stage.load(std::memory_order_acquire);
        if(stage==Stage::audio_only) continue;
        if(!best || stage>best->stage) best=Readout{stage,
            std::chrono::duration_cast<std::chrono::seconds>(now-range.job->since).count()};
        if(stage==Stage::failed) break;
    }
    return best;
}
}
