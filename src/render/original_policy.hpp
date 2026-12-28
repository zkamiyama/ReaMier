// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
namespace reamier::original {
constexpr bool split_hint(bool force,bool adaptive,bool seen,double seconds) noexcept {
    return force || (adaptive && seen && seconds<=.25);
}
constexpr unsigned worker_count(unsigned cores,std::uint64_t pixels,unsigned requested) noexcept {
    if(requested) return requested>4?4:requested;
    if(pixels<640*360 || cores<4) return 1;
    return cores>=8?4:cores/2;
}
constexpr std::uint64_t history_limit(bool reverse) noexcept {
    return (reverse?64ULL:12ULL)*1024*1024;
}
constexpr bool can_charge(std::uint64_t used,std::uint64_t extra,std::uint64_t cap) noexcept {
    return used<=cap && extra<=cap-used;
}
constexpr bool alpha_can_present(bool unsupported_layout,bool declares_plane,bool decoded_plane) {
    return !unsupported_layout && (!declares_plane || decoded_plane);
}
constexpr bool presentation_arrived(std::int64_t target,std::int64_t next) {return next<=target;}
constexpr bool in_decoded_interval(std::int64_t target,std::int64_t begin,std::int64_t exclusive_end) {
    return begin<=target && target<exclusive_end;
}
constexpr bool presentation_advances(std::int64_t current,std::int64_t next) {return current<next;}
}
