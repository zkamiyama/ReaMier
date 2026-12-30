// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace rv::disk {
constexpr std::uint64_t budget(bool automatic,std::uint64_t viewer) noexcept {
    return automatic?(1ULL<<30):viewer/2;
}
constexpr bool fits(std::uint64_t used,std::uint64_t bytes,std::uint64_t budget) noexcept {
    return bytes && used<=budget && bytes<=budget-used;
}
constexpr bool permit(bool idle,bool current,bool healthy,bool known) noexcept {
    return idle && current && healthy && known;
}
constexpr bool admit(bool current,bool sameKey,bool valid,bool complete) noexcept {
    return current && sameKey && valid && complete;
}
}
