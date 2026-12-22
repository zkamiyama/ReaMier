// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
namespace reamier::detail::viewer_resident {
constexpr unsigned slots=4;
constexpr std::uint64_t cap=128ULL<<20;
constexpr bool room(std::uint64_t used,std::uint64_t pending,std::uint64_t retiring,
                    std::uint64_t allocation,std::uint64_t budget,
                    std::size_t live,std::size_t max_slots=slots) noexcept {
    return live<max_slots && allocation && used<=budget && pending<=budget-used &&
        retiring<=budget-used-pending && allocation<=budget-used-pending-retiring;
}
constexpr bool hit(bool scope,bool time,bool format,bool complete,bool current) noexcept {
    return scope && time && format && complete && current;
}
}
