// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace reamier::host::coverage {
constexpr int max_width=8192;
constexpr auto scan_limit=16384;
inline constexpr bool visible(bool same_owner,bool ready,bool complete,bool on_grid) {
    return same_owner && ready && complete && on_grid;
}
inline constexpr std::pair<int,int> clip_pixels(int start,int end,int width) {
    return {std::clamp(start,0,width),std::clamp(end,0,width)};
}
inline std::optional<std::int64_t> grid_index(double seconds,double fps) {
    const auto grid=seconds*fps;
    if(!(fps>0) || !std::isfinite(grid) || std::abs(grid)>1e12) return {};
    const auto index=std::llround(grid);
    if(std::abs(grid-static_cast<double>(index))>1e-5) return {};
    return static_cast<std::int64_t>(index);
}
inline double sample_key(double seconds,double fps) {
    // Only requests the renderer itself already identifies as on-grid share a
    // key. If round-trip at extreme timestamps loses the tolerance, keep the
    // original exact key and omit that sample from the range display.
    const auto index=grid_index(seconds,fps);
    if(!index) return seconds;
    const auto exact=static_cast<double>(*index)/fps;
    return grid_index(exact,fps)==index ? exact : seconds;
}
inline std::optional<std::pair<int,int>> frame_pixels(double start,double end,
        double left,double right,int width) {
    if(width<1 || width>max_width || !(left<right) || !std::isfinite(right-left)
       || !std::isfinite(start) || !std::isfinite(end)) return {};
    start=std::max(start,left);
    end=std::min(end,right);
    if(!(start<end)) return {};
    auto a=static_cast<int>(std::floor(((start-left)/(right-left))*width));
    auto b=static_cast<int>(std::ceil(((end-left)/(right-left))*width));
    const auto clipped=clip_pixels(a,b,width);
    if(clipped.first>=clipped.second) return {};
    return clipped;
}
} // namespace reamier::host::coverage
