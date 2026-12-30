// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace reamier::scrub_policy {
constexpr bool eligible(bool stopped,bool direct,bool same_editor,bool safe,
                        bool continuous) noexcept {
    return stopped && direct && same_editor && safe && continuous;
}

// A stalled host cannot renew the drag worker. Check the age without
// forming an absolute expiry time that could wrap around.
constexpr bool live(bool current,bool dragging,bool changed,std::uint64_t now,
                    std::uint64_t heartbeat,std::uint64_t limit) noexcept {
    return current && dragging && changed && heartbeat<=now && now-heartbeat<limit;
}

constexpr bool can_show(bool current,bool dragging,bool same_input,bool ready) noexcept {
    return current && dragging && same_input && ready;
}

// Skip missed periods while keeping the original phase. Zero disables
// the clock if its next deadline cannot be represented.
constexpr std::uint64_t advance(std::uint64_t now,std::uint64_t due,
                                std::uint64_t period) noexcept {
    if(!period) return 0;
    if(now<due) return due;
    const auto wait=period-(now-due)%period;
    return wait>UINT64_MAX-now ? 0 : now+wait;
}
}
