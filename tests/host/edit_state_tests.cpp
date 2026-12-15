// SPDX-License-Identifier: Unlicense
#include "edit_state.hpp"

#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

using namespace reamier;
using namespace reamier::host;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class Function>
void rejects(Function function, const char* message) {
    try { function(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error(message);
}

Clip make_clip(std::string id, Time start, Time end, std::int64_t order = 0) {
    Clip clip;
    clip.id = std::move(id);
    clip.take_id = "take-" + clip.id;
    clip.source_id = "source-" + clip.id;
    clip.participant_id = clip.id;
    clip.range = {start, end};
    clip.mapping = {start, Time{0}, Rational{1}};
    clip.stack_order = order;
    return clip;
}
VideoTrack one_clip() {
    VideoTrack track;
    track.id = "video";
    auto clip = make_clip("a", Time{0}, Time{20});
    clip.fade_in = TimeRange{Time{0}, Time{10}};
    clip.fade_out = TimeRange{Time{10}, Time{20}};
    track.clips.push_back(std::move(clip));
    return track;
}

VideoTrack native_split(const VideoTrack& original, Time at) {
    VideoTrack result = original;
    auto right = result.clips.front();
    result.clips.front().range.end = at;
    result.clips.front().fade_in = TimeRange{original.clips.front().range.start, at};
    result.clips.front().fade_out = TimeRange{at - Time{1, 200}, at};
    right.id += "-right";
    right.take_id += "-right";
    right.range.start = at;
    right.mapping.source_origin = original.clips.front().mapping.source_time(at);
    right.mapping.timeline_origin = at;
    right.fade_in = TimeRange{at, at + Time{1, 200}};
    right.stack_order = 1;
    result.clips.push_back(std::move(right));
    return result;
}
std::map<std::string, std::string> inherited_split_state(const ReconciledEditState& state) {
    auto result = state.item_state;
    result["a-right"] = result.at("a");
    return result;
}

void move_clip(Clip& clip, Time delta) {
    clip.range.start = clip.range.start + delta;
    clip.range.end = clip.range.end + delta;
    clip.mapping.timeline_origin = clip.mapping.timeline_origin + delta;
    if (clip.fade_in) {
        clip.fade_in->start = clip.fade_in->start + delta;
        clip.fade_in->end = clip.fade_in->end + delta;
    }
    if (clip.fade_out) {
        clip.fade_out->start = clip.fade_out->start + delta;
        clip.fade_out->end = clip.fade_out->end + delta;
    }
}

double opacity_at(const VideoTrack& track, Time time) {
    for (const auto& clip : track.clips)
        if (clip.range.contains(time)) return clip_opacity_at(clip, time);
    return 0;
}

PremultipliedRgba pixel_at(const VideoTrack& track, Time time) {
    auto sample = [&](const Clip& clip) {
        return with_opacity(clip.source_id == "source-a" ? premultiply(1, 0, 0, 1) : premultiply(0, 0, 1, 1),
                            clip_opacity_at(clip, time));
    };
    PremultipliedRgba result;
    for (const auto& layer : layers_at(track, time)) {
        const auto value = layer.outgoing && layer.incoming
            ? cross_dissolve(sample(*layer.outgoing), sample(*layer.incoming), layer.dissolve->progress(time))
            : sample(layer.outgoing ? *layer.outgoing : *layer.incoming);
        result = source_over(value, result);
    }
    return result;
}

void split_phase_and_roundtrip() {
    auto original = one_clip();
    const auto initial = reconcile_edits(original, {}, {});
    const auto native = native_split(original, Time{5});
    auto split = native;
    const auto saved = reconcile_edits(split, inherited_split_state(initial), initial.track_state);
    check(saved.new_split_children.size() == 1 &&
          saved.new_split_children[0].parent_item_id == "a" &&
          saved.new_split_children[0].parent_take_id == "take-a" &&
          saved.new_split_children[0].child_item_id == "a-right" &&
          saved.new_split_children[0].child_take_id == "take-a-right" &&
          saved.new_split_children[0].envelope_time_delta == Time{5},
          "pure split did not expose precise, owner-scoped inheritance evidence");
    check(split.clips[0].participant_id == split.clips[1].participant_id,
          "a pure split lost participant continuity");
    check(split.clips[0].stack_order == split.clips[1].stack_order,
          "a pure split changed the stacking order");
    for (int frame = 0; frame < 500; ++frame) {
        const auto time = frame_time(frame, Rational{25});
        check(std::abs(opacity_at(original, time) - opacity_at(split, time)) < 1e-12,
              "native split/clamped/de-click handles changed the visual phase");
    }
    check(clip_opacity_at(split.clips[1], Time{6}) == 0.6,
          "right child restarted the inherited fade");
    auto reloaded = native; // Fresh host capture observes native handles again.
    const auto again = reconcile_edits(reloaded, saved.item_state, saved.track_state);
    check(again.item_state == saved.item_state && again.track_state == saved.track_state,
          "unchanged capture changed canonical persisted metadata");
    check(again.new_split_children.empty(),
          "an existing child could inherit deleted FX again on a later capture");
    check(reloaded.clips[1].fade_in == split.clips[1].fade_in,
          "save/reload lost a fade extending outside a child");

    auto shaped = one_clip();
    shaped.clips.front().in_curve = {.8, -.2};
    const auto before = reconcile_edits(shaped, {}, {});
    auto handles = native_split(shaped, Time{5});
    handles.clips[1].in_curve = {-.9, .5};
    auto observed = handles;
    const auto after = reconcile_edits(handles, inherited_split_state(before), before.track_state);
    reconcile_edits(observed, after.item_state, after.track_state);
    check(clip_opacity_at(observed.clips[1], 6) == clip_opacity_at(shaped.clips[0], 6),
          "Split declick curve overrode visual shape after reload");

    auto looped = one_clip();
    looped.clips[0].mapping = {Time{0}, Time{5}, Rational{-2}, TimeRange{Time{3}, Time{7}}};
    const auto loop_state = reconcile_edits(looped, {}, {});
    auto loop_split = native_split(looped, Time{5});
    const auto reversed = reconcile_edits(loop_split, inherited_split_state(loop_state), loop_state.track_state);
    check(loop_split.clips[0].participant_id == loop_split.clips[1].participant_id,
          "equivalent reverse loop mappings failed split detection");
    check(reversed.new_split_children.size() == 1 && reversed.new_split_children[0].envelope_time_delta == Time{10},
          "source reverse incorrectly reversed the Take envelope time coordinate");
}

void duplicate_and_piece_move() {
    auto original = one_clip();
    const auto initial = reconcile_edits(original, {}, {});
    auto duplicated = original;
    auto copy = original.clips.front();
    copy.id = "copy";
    copy.take_id = "copy-take";
    move_clip(copy, Time{30});
    duplicated.clips.push_back(copy);
    auto input = initial.item_state;
    input[copy.id] = input.at("a");
    const auto copied = reconcile_edits(duplicated, input, initial.track_state);
    check(copied.new_split_children.empty(), "an ordinary duplicate was accepted as native split inheritance");
    check(duplicated.clips[0].participant_id != duplicated.clips[1].participant_id,
          "ordinary duplicate retained the original participant");
    check(duplicated.clips[1].fade_in == std::optional<TimeRange>{{Time{30}, Time{40}}},
          "duplicate did not translate the visual fade with the item");
    check(duplicated.clips[1].stack_order > duplicated.clips[0].stack_order,
          "new duplicate did not get a deterministic front order");

    auto native = native_split(original, Time{5});
    auto split = native;
    const auto state = reconcile_edits(split, inherited_split_state(initial), initial.track_state);
    move_clip(native.clips[1], Time{25});
    const auto moved = reconcile_edits(native, state.item_state, state.track_state);
    check(native.clips[0].participant_id != native.clips[1].participant_id,
          "a disconnected moved piece retained participant identity");
    check(native.clips[1].fade_in == std::optional<TimeRange>{{Time{25}, Time{35}}},
          "moving a partial fade did not translate its original phase");
    check(moved.item_state.at("a-right").find("part/") != std::string::npos,
          "detached identity was not persisted");

    auto across = original;
    across.id = "other-video";
    across.clips[0].id = "cross-track-copy";
    across.clips[0].take_id = "cross-track-copy-take";
    move_clip(across.clips[0], Time{4});
    reconcile_edits(across, {{across.clips[0].id, initial.item_state.at("a")}}, initial.track_state);
    check(across.clips[0].participant_id != original.clips[0].participant_id,
          "intertrack copy retained a foreign participant");
    check(across.clips[0].fade_in == std::optional<TimeRange>{{Time{4}, Time{14}}},
          "intertrack copy lost its visual fade");
}

void rounded_native_split_mapping() {
    auto original = one_clip();
    original.clips[0].mapping.rate = Rational::from_seconds(1.0 / 3.0);
    const auto initial = reconcile_edits(original, {}, {});
    auto observed = native_split(original, Time{1, 2});
    observed.clips[0].range.end = Time{1, 2} + Time{1, 1000000000};
    observed.clips[1].mapping.source_origin = Time::from_seconds(1.0 / 6.0);
    auto split = observed;
    const auto state = reconcile_edits(split, inherited_split_state(initial), initial.track_state);
    check(split.clips[0].participant_id == split.clips[1].participant_id &&
          split.clips[0].range.end == split.clips[1].range.start,
          "bounded native rounding rejected or disconnected a genuine split");
    check(split.clips[1].mapping.source_time(Time{1, 2}) == original.clips[0].mapping.source_time(Time{1, 2}),
          "accepted split did not preserve the prior exact source mapping");
    auto reloaded = observed;
    const auto again = reconcile_edits(reloaded, state.item_state, state.track_state);
    check(again.item_state == state.item_state && again.track_state == state.track_state,
          "native recapture discarded canonical split time corrections");

    auto slipped = observed;
    slipped.clips[1].mapping.source_origin = slipped.clips[1].mapping.source_origin + Time{1, 1000};
    reconcile_edits(slipped, inherited_split_state(initial), initial.track_state);
    check(slipped.clips[0].participant_id != slipped.clips[1].participant_id,
          "a material source slip was hidden by native rounding tolerance");
}

void trim_and_handle_edits() {
    auto original = one_clip();
    const auto initial = reconcile_edits(original, {}, {});
    auto trimmed = original;
    trimmed.clips[0].range.start = Time{2};
    trimmed.clips[0].mapping.timeline_origin = Time{2};
    trimmed.clips[0].mapping.source_origin = Time{2};
    trimmed.clips[0].fade_in = TimeRange{Time{2}, Time{12}};
    reconcile_edits(trimmed, initial.item_state, initial.track_state);
    check(trimmed.clips[0].fade_in == std::optional<TimeRange>{{Time{2}, Time{12}}},
          "ordinary trim did not follow the native edge-relative fade");

    const auto observed = native_split(original, Time{5});
    auto split = observed;
    const auto state = reconcile_edits(split, inherited_split_state(initial), initial.track_state);
    auto group_moved = observed;
    for (auto& clip : group_moved.clips) move_clip(clip, Time{3});
    reconcile_edits(group_moved, state.item_state, state.track_state);
    check(group_moved.clips[0].participant_id == group_moved.clips[1].participant_id &&
          group_moved.clips[1].fade_in == std::optional<TimeRange>{{Time{3}, Time{13}}},
          "moving an entire split group detached it or restarted its phase");
    auto partial_trim = observed;
    partial_trim.clips[1].range.start = Time{6};
    partial_trim.clips[1].mapping.timeline_origin = Time{6};
    partial_trim.clips[1].mapping.source_origin = Time{6};
    partial_trim.clips[1].fade_in = TimeRange{Time{6}, Time{6} + Time{1, 200}};
    reconcile_edits(partial_trim, state.item_state, state.track_state);
    check(partial_trim.clips[1].fade_in == std::optional<TimeRange>{{Time{0}, Time{10}}},
          "trimming a partial split phase restarted the fade");
    check(partial_trim.clips[0].participant_id != partial_trim.clips[1].participant_id,
          "trim gap left a noncontiguous participant");

    auto clamped_trim = observed;
    clamped_trim.clips[1].range.end = Time{5} + Time{1, 1000};
    clamped_trim.clips[1].fade_in = clamped_trim.clips[1].range;
    clamped_trim.clips[1].fade_out = clamped_trim.clips[1].range;
    reconcile_edits(clamped_trim, state.item_state, state.track_state);
    check(clamped_trim.clips[1].fade_in == std::optional<TimeRange>{{Time{0}, Time{10}}},
          "native fade clamping during trim replaced a partial split phase");

    auto handle = observed;
    handle.clips[1].fade_in = TimeRange{Time{5}, Time{7}};
    reconcile_edits(handle, state.item_state, state.track_state);
    check(handle.clips[1].fade_in == std::optional<TimeRange>{{Time{5}, Time{7}}},
          "explicit fade handle edit did not replace a persisted partial phase");
}

void transition_lifetime() {
    VideoTrack initial;
    initial.id = "video";
    initial.clips = {make_clip("a", Time{0}, Time{10}), make_clip("b", Time{8}, Time{18}, 1)};
    const auto state = reconcile_edits(initial, {}, {});
    check(initial.dissolves.size() == 1, "ordinary overlap did not create a dissolve");
    const auto transition = initial.dissolves.front();

    auto with_third = initial;
    with_third.dissolves.clear(); // The host reconstructs each immutable snapshot.
    with_third.clips.push_back(make_clip("third", Time{17, 2}, Time{19, 2}, 2));
    const auto third_state = reconcile_edits(with_third, state.item_state, state.track_state);
    check(with_third.dissolves.size() == 1 && with_third.dissolves.front().id == transition.id &&
          with_third.dissolves.front().phase_range == transition.phase_range,
          "a third overlapping item discarded the persisted transition");
    check(layers_at(with_third, Time{9}).size() == 2,
          "the third item was accidentally merged into a two-participant transition");

    auto all_moved = with_third;
    for (auto& clip : all_moved.clips) move_clip(clip, Time{3});
    all_moved.dissolves.clear();
    reconcile_edits(all_moved, third_state.item_state, third_state.track_state);
    check(all_moved.dissolves.size() == 1 &&
          all_moved.dissolves.front().phase_range == TimeRange{Time{11}, Time{13}},
          "moving an entire overlap group did not translate transition phase");

    auto after_delete = initial;
    after_delete.clips.erase(after_delete.clips.begin());
    after_delete.dissolves.clear();
    reconcile_edits(after_delete, state.item_state, state.track_state);
    check(after_delete.dissolves.empty(), "deleting a participant left a dangling transition");
}

void copy_split_transition_group() {
    VideoTrack original;
    original.id = "video";
    original.clips = {make_clip("a", Time{0}, Time{10}), make_clip("b", Time{8}, Time{18}, 1)};
    const auto initial = reconcile_edits(original, {}, {});
    const auto observed = native_split(original, Time{9});
    auto split = observed;
    const auto state = reconcile_edits(split, inherited_split_state(initial), initial.track_state);
    for (const bool whole_track : {false, true}) {
        VideoTrack copied = whole_track ? VideoTrack{} : observed;
        copied.id = whole_track ? "copied-track" : "video";
        auto metadata = whole_track ? std::map<std::string, std::string>{} : state.item_state;
        for (auto clip : observed.clips) {
            const auto original_id = clip.id;
            clip.id = "copy-" + clip.id;
            clip.take_id = "copy-" + clip.take_id;
            move_clip(clip, Time{30});
            metadata[clip.id] = state.item_state.at(original_id);
            copied.clips.push_back(std::move(clip));
        }
        reconcile_edits(copied, metadata, state.track_state);
        check(copied.dissolves.size() == (whole_track ? 1u : 2u),
              "copied split participants lost their transition");
        for (int frame = 0; frame < 450; ++frame) {
            const auto time = frame_time(frame, Rational{25});
            const auto before = pixel_at(split, time);
            const auto after = pixel_at(copied, time + Time{30});
            check(std::abs(before.r - after.r) < 1e-12 && std::abs(before.b - after.b) < 1e-12 &&
                  std::abs(before.a - after.a) < 1e-12,
                  "copying a split transition group restarted the dissolve phase");
        }
    }
}

void invalid_state_is_transactional() {
    auto track = one_clip();
    const auto original = track;
    rejects([&] { reconcile_edits(track, {{"a", "not-json"}}, {}); }, "malformed visual state was accepted");
    check(track.clips[0].participant_id == original.clips[0].participant_id &&
          track.clips[0].fade_in == original.clips[0].fade_in,
          "failed visual-state parse changed the live snapshot");
    rejects([&] { reconcile_edits(track, {}, "{\"version\":2}"); }, "future transition state was accepted");
    check(track.dissolves.empty(), "failed transition-state parse changed the live snapshot");
}

} // namespace

int main() {
    try {
        split_phase_and_roundtrip();
        duplicate_and_piece_move();
        rounded_native_split_mapping();
        trim_and_handle_edits();
        transition_lifetime();
        copy_split_transition_group();
        invalid_state_is_transactional();
        std::cout << "edit-state invariants passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
