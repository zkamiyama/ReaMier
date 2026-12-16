// SPDX-License-Identifier: Unlicense
#pragma once
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <string>

namespace reamier::host {
inline bool transition_enabled(bool automatic, bool enabled, bool allow_auto) {
    return enabled && (!automatic || allow_auto);
}

inline bool cache_hit(const std::string& saved, const std::string& current) {
    // Automation Items have no stable signature and always bypass this cache.
    return !current.empty() && saved == current;
}

inline bool may_report(bool has_renderer, std::uint64_t captured, std::uint64_t current) {
    return has_renderer && captured == current;
}

template<class Tab, class IsOpen>
Tab live_root(Tab tab, bool editing, Tab saved_root, IsOpen open) {
    const auto target = editing ? saved_root : tab;
    return target && open(target) ? target : Tab{};
}

inline std::pair<std::int64_t,std::int64_t> automation_window(double start, double end, double fps) {
    const double first = std::floor(start * fps), last = std::ceil(end * fps);
    if (!std::isfinite(fps) || fps <= 0 || !std::isfinite(first) || !std::isfinite(last) ||
        start > end || first < -1e12 || last > 1e12 || last-first > 2000000)
        throw std::invalid_argument("Invalid automation interval or more than two million frames");
    return {static_cast<std::int64_t>(first),static_cast<std::int64_t>(last)};
}
}
