// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace reamier::scrub_policy {
constexpr bool eligible(bool stopped,bool direct,bool same_editor,bool safe,
                        bool continuous) noexcept {
    return stopped && direct && same_editor && safe && continuous;
}

constexpr bool reuse(bool same_source,bool same_drag,bool active) noexcept {
    return same_source && same_drag && active;
}

// An odd anchor stamp denotes a panel update in progress.
constexpr bool stable(std::uint64_t before,std::uint64_t after) noexcept {
    return before==after && (before&1)==0;
}

constexpr bool sample_cursor(bool capture,bool held,bool fresh,bool stable,bool available) noexcept {
    return capture && held && fresh && stable && available;
}

// Rebase on the last panel sample. A modifier change, or hitting either
// endpoint, must not accumulate error between successive pointer events.
constexpr double adjust(double value,int anchor,int x,double step,double low,double high,
                        bool ctrl,bool shift) noexcept {
    const double delta=(double(x)-anchor)*(step*(ctrl ? .1 : shift ? 10 : 1));
    const double candidate=value+delta;
    return candidate<low ? low : candidate>high ? high : candidate;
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

constexpr bool mailbox(bool interactive,bool supported) noexcept {
    return interactive && supported;
}

// Align to a recent refresh only when the prediction is trustworthy.
// A missing or expired sample must not delay the first rendered frame.
constexpr std::uint64_t phase(std::uint64_t now,std::uint64_t vblank,
                              std::uint64_t period) noexcept {
    if(!vblank || vblank>now || period<8'333'333 || period>25'000'000 ||
       now-vblank>2*period) return now;
    const auto next=advance(now,vblank,period);
    return next ? next : now;
}
}
