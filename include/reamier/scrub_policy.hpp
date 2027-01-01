// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace reamier::scrub_policy {
// A playing tab may own a preview only when the host has granted
// foreground playback. Background work remains suspended independently.
constexpr bool allow_playback_input(bool playing,bool safe,bool foreground,bool healthy) noexcept {
    return playing && safe && foreground && healthy;
}
constexpr bool hold_source(bool editing,bool playing) noexcept {
    return editing && !playing;
}
// recording means the Vulkan command batch is open.
constexpr bool stage_pixels(bool direct,bool sdr,bool same_size,bool recording) noexcept {
    return direct && sdr && same_size && recording;
}
constexpr bool direct_display(bool playback,bool packed,bool full,bool retained,bool capture) noexcept {
    return playback && packed && full && !retained && !capture;
}
// Both errors are absolute magnitudes in microseconds. The transport
// checks the deadline independently before allowing this recovery.
constexpr bool clock_sample(bool adjacentOk,bool realtime,bool forward,
                            std::uint64_t deltaUs,std::uint64_t phaseUs) noexcept {
    return adjacentOk || (realtime && forward && deltaUs<=60'000 && phaseUs<=40'000);
}
// Preserve the established high-rate tolerances for isolated advances.
constexpr bool recover_clock(bool live,bool starting,bool looping,bool recovered,
                             double speed,bool forward,
                             std::uint64_t deltaUs,std::uint64_t phaseUs,bool highRate=false) noexcept {
    return live && !starting && !looping && !recovered && speed==1 && forward &&
           deltaUs<=(highRate?60'000u:50'000u) && phaseUs<=(highRate?40'000u:30'000u);
}
// The caller consumes a pending opposite-sign recovery at most once.
// Bound the residual across both observations without adding to blockUs.
constexpr bool settled_pair(bool eligible,bool forward,std::uint64_t deltaUs,
                            std::uint64_t phaseUs,std::uint64_t combinedUs,
                            std::uint64_t blockUs,std::uint64_t halfUs) noexcept {
    return eligible && forward && blockUs && blockUs<=50'000 &&
           deltaUs<=60'000 && phaseUs<=40'000 &&
           (phaseUs<=blockUs || phaseUs-blockUs<=halfUs) &&
           combinedUs<=25'000 && combinedUs<=blockUs;
}
constexpr std::uint64_t phase_threshold(std::uint64_t halfUs,std::uint64_t blockUs) noexcept {
    return blockUs<=50'000 && blockUs>halfUs ? blockUs : halfUs;
}
constexpr bool allow_present(std::uint64_t observedRevision,std::uint64_t plannedRevision) noexcept {
    return observedRevision==plannedRevision;
}
// Two earlier out-of-band advances must corroborate this observation.
constexpr bool confirm_phase(bool forward,bool sameDirection,std::uint64_t consecutive,
                             std::uint64_t errorUs,std::uint64_t halfFrameUs) noexcept {
    return forward && sameDirection && consecutive>=2 && errorUs>halfFrameUs;
}
// Leave at least 4 ms above the slowest recent render, subject to the
// original look-ahead ceiling. Never subtract the guard from a small cap.
constexpr std::uint64_t render_lead(std::uint64_t ceilingNs,std::uint64_t recentPeakNs,bool warm) noexcept {
    if(!warm || ceilingNs<=16'000'000 || recentPeakNs>=ceilingNs-4'000'000)return ceilingNs;
    return recentPeakNs<=12'000'000 ? 16'000'000 : recentPeakNs+4'000'000;
}
constexpr bool one_to_one(bool live,std::uint64_t period,std::uint64_t refresh) noexcept {
    return live && period>=8'000'000 && period<=25'000'000 &&
           (period>refresh?period-refresh:refresh-period)<=period/400;
}
constexpr bool play_route(bool normal,bool interactive,bool supported,bool safe) noexcept {
    return (normal || interactive) && supported && safe;
}
constexpr bool transient_frame(bool editing,bool navigation) noexcept {
    return editing && !navigation;
}
constexpr bool valid_preview(bool active,bool in_playback,bool playing,bool current) noexcept {
    return active && in_playback==playing && current;
}
constexpr bool may_retain_scene(bool same_source,bool same_time,bool editing) noexcept {
    return same_source && same_time && editing;
}
constexpr bool allow_guide(bool active,bool locked,bool playing,bool armed,bool blocked) noexcept {
    return active && !locked && (!playing || armed) && !blocked;
}
constexpr bool mapped_view(bool transformed,bool interactive,bool exact_extent,bool ready) noexcept {
    return transformed || (interactive && exact_extent && ready);
}

// Do not charge the first input an extra refresh. Even a busy first
// attempt must honor the clock before retrying.
constexpr bool wait_for_sample(bool initial,std::uint64_t now,std::uint64_t due) noexcept {
    return !initial && now<due;
}
constexpr int wheel_steps(int delta) noexcept {return delta/120;}
constexpr std::uint64_t wheel_delay(bool adjusted,bool coalesced,bool unchanged,std::uint64_t period) noexcept {
    return !adjusted && coalesced && unchanged ? period/3 : 0;
}
// Adjacent wheel ticks share a stopped image. The shorter heartbeat
// deadline still applies separately, including during a pause.
constexpr bool wheel_active(bool current,std::uint64_t age) noexcept {
    return current && age<500'000'000;
}

constexpr bool interactive(bool stopped,bool direct,bool safe,bool scalar,bool guide,bool navigation) noexcept {
    return stopped && direct && safe && (scalar || guide || navigation);
}
constexpr bool reuse_image(bool same_snapshot,bool same_time,bool changes_scene) noexcept {
    return same_snapshot && same_time && !changes_scene;
}
constexpr bool accept_release(bool queued,bool new_press) noexcept {
    return queued && !new_press;
}
constexpr bool defer_update(bool same_gesture,bool in_flight,bool changed) noexcept {
    return same_gesture && in_flight && changed;
}
// 0 discards the pointer, 1 is a private preview, 2 is a single UI commit.
constexpr unsigned guide_action(bool valid,bool held,bool inside,bool cancelled) noexcept {
    return !valid || !inside || cancelled ? 0u : held ? 1u : 2u;
}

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

// QPC may report the previous or the upcoming vblank. Start rendering
// one sixth of a period ahead. Reduce the origin before shifting it so
// both ends of a 64-bit clock are safe, even near the initial epoch.
constexpr std::uint64_t phase(std::uint64_t now,std::uint64_t vblank,
                              std::uint64_t period) noexcept {
    if(!vblank || period<8'333'333 || period>25'000'000) return now;
    const auto distance=now>=vblank ? now-vblank : vblank-now;
    if(distance>2*period) return now;
    const auto origin=(vblank%period+(period-period/6))%period;
    const auto next=advance(now,origin,period);
    return next ? next : now;
}
}
