// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>

namespace reamier::memory {
inline constexpr std::uint64_t MiB = 1ULL << 20;
inline constexpr std::uint64_t GiB = 1024 * MiB;
inline constexpr std::uint64_t unknown = std::numeric_limits<std::uint64_t>::max();
inline constexpr std::uint64_t gpu_ceiling = 8 * GiB;
inline constexpr std::uint64_t preview_ceiling = 8 * GiB;
inline constexpr std::uint64_t preview_reserve = 2 * GiB;
constexpr auto remaining(std::uint64_t capacity,std::uint64_t usage) noexcept {
    return capacity > usage ? capacity-usage : 0;
}
constexpr auto round_down(std::uint64_t capacity,std::uint64_t quantum) noexcept {
    return capacity/quantum*quantum;
}
struct Ram { std::uint64_t total=0,available=unknown; };
constexpr auto preview(Ram host) noexcept {
    const auto nominal=host.total ? std::min(preview_ceiling,host.total/8) : 512*MiB;
    const auto room=host.available==unknown ? GiB : remaining(host.available,preview_reserve)/3;
    return round_down(std::min(nominal,room),64*MiB);
}
enum class Kind { unknown, discrete, integrated, software };
struct Heap {
    Kind kind=Kind::unknown;
    std::uint64_t total=0,budget=0,usage=0,owned=0;
};
constexpr auto gpu(Heap heap) noexcept {
    const auto ceiling=heap.kind==Kind::discrete ? gpu_ceiling :
                       heap.kind==Kind::software ? 512*MiB : GiB;
    const auto size_limit=heap.total ? heap.total/(heap.kind==Kind::discrete ? 3 : 8) : GiB;
    if(!heap.budget) return round_down(std::min({ceiling,size_limit,GiB}),16*MiB);
    // The driver reports all of `this process`'s usage, including MLT and
    // other clients. Reclaim credit is only for our tracked bytes on this heap.
    const auto budget=heap.total ? std::min(heap.budget,heap.total) : heap.budget;
    if(heap.usage>budget || heap.owned>heap.usage) return std::uint64_t{0};
    const auto reserve=std::min(512*MiB,budget/8);
    const auto room=remaining(budget-reserve,heap.usage-heap.owned)/2;
    return round_down(std::min({ceiling,size_limit,room}),16*MiB);
}
inline const char* kind_name(Kind kind) noexcept {
    return kind==Kind::discrete?"dedicated":kind==Kind::integrated?"shared/UMA":
           kind==Kind::software?"software":"unknown";
}
}
