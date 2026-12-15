// SPDX-License-Identifier: Unlicense
#include "edit_state.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

namespace reamier::host {
namespace {

using Json = nlohmann::json;

void require(bool condition, const char* message) {
    if (!condition) throw std::invalid_argument(message);
}

std::int64_t integer(const Json& value) {
    require(value.is_number_integer(), "edit-state integer is invalid");
    if (value.is_number_unsigned())
        require(value.get<std::uint64_t>() <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()),
                "edit-state integer overflows");
    return value.get<std::int64_t>();
}

Json time_json(Time time) { return Json::array({time.numerator(), time.denominator()}); }
Time read_time(const Json& value) {
    require(value.is_array() && value.size() == 2, "edit-state time is invalid");
    return {integer(value[0]), integer(value[1])};
}
Json range_json(const TimeRange& range) { return Json::array({time_json(range.start), time_json(range.end)}); }
TimeRange read_range(const Json& value) {
    require(value.is_array() && value.size() == 2, "edit-state range is invalid");
    TimeRange range{read_time(value[0]), read_time(value[1])};
    require(!range.empty(), "edit-state range is empty");
    return range;
}
Json optional_range_json(const std::optional<TimeRange>& range) {
    return range ? range_json(*range) : Json(nullptr);
}
std::optional<TimeRange> read_optional_range(const Json& value) {
    return value.is_null() ? std::nullopt : std::optional<TimeRange>{read_range(value)};
}
Json mapping_json(const SourceMapping& mapping) {
    return { {"timeline_origin", time_json(mapping.timeline_origin)},
             {"source_origin", time_json(mapping.source_origin)},
             {"rate", time_json(mapping.rate)},
             {"loop", optional_range_json(mapping.loop_range)} };
}
SourceMapping read_mapping(const Json& value) {
    SourceMapping mapping;
    mapping.timeline_origin = read_time(value.at("timeline_origin"));
    mapping.source_origin = read_time(value.at("source_origin"));
    mapping.rate = read_time(value.at("rate"));
    mapping.loop_range = read_optional_range(value.at("loop"));
    require(mapping.rate != Rational{0}, "edit-state source rate is zero");
    return mapping;
}
std::string nonempty_string(const Json& value) {
    const auto result = value.get<std::string>();
    require(!result.empty(), "edit-state identity is empty");
    return result;
}

std::optional<Time> fade_length(const std::optional<TimeRange>& fade) {
    if (!fade) return std::nullopt;
    require(!fade->empty(), "observed native fade is empty");
    return fade->duration();
}
Json optional_time_json(const std::optional<Time>& time) {
    return time ? time_json(*time) : Json(nullptr);
}
std::optional<Time> read_optional_time(const Json& value) {
    if (value.is_null()) return std::nullopt;
    const auto time = read_time(value);
    require(time > Time{0}, "observed native fade length is invalid");
    return time;
}

struct SavedItem {
    std::string track;
    std::string owner;
    std::string take;
    std::string participant;
    std::string source;
    TimeRange range;
    SourceMapping mapping;
    TimeRange native_range;
    SourceMapping native_mapping;
    std::optional<Time> native_in;
    std::optional<Time> native_out;
    std::optional<TimeRange> fade_in;
    std::optional<TimeRange> fade_out;
    FadeCurve in_curve, out_curve, native_in_curve, native_out_curve;
    std::int64_t order = 0;
};

SavedItem read_item(const std::string& text) {
    const auto value = Json::parse(text);
    require(integer(value.at("version")) == 1, "unsupported visual-state version");
    SavedItem item;
    item.track = nonempty_string(value.at("track"));
    item.owner = nonempty_string(value.at("owner"));
    item.take = nonempty_string(value.at("take"));
    item.participant = nonempty_string(value.at("participant"));
    item.source = nonempty_string(value.at("source"));
    item.range = read_range(value.at("range"));
    item.mapping = read_mapping(value.at("mapping"));
    item.native_range = value.contains("native_range") ? read_range(value.at("native_range")) : item.range;
    item.native_mapping = value.contains("native_mapping") ? read_mapping(value.at("native_mapping")) : item.mapping;
    item.native_in = read_optional_time(value.at("native_in"));
    item.native_out = read_optional_time(value.at("native_out"));
    item.fade_in = read_optional_range(value.at("fade_in"));
    item.fade_out = read_optional_range(value.at("fade_out"));
    auto curve = [&](const char* key) {
        if (!value.contains(key)) return FadeCurve{};
        const auto& pair = value.at(key);
        return FadeCurve{pair.at(0).get<double>(), pair.at(1).get<double>()};
    };
    item.in_curve = curve("in_curve");
    item.out_curve = curve("out_curve");
    item.native_in_curve = curve("native_in_curve");
    item.native_out_curve = curve("native_out_curve");
    item.order = integer(value.at("order"));
    return item;
}

Json dissolve_json(const Dissolve& dissolve) {
    return { {"id", dissolve.id}, {"outgoing", dissolve.outgoing_participant_id},
             {"incoming", dissolve.incoming_participant_id}, {"range", range_json(dissolve.range)},
             {"phase", range_json(dissolve.phase_range)}, {"order", dissolve.stack_order},
             {"enabled", dissolve.enabled}, {"automatic", dissolve.automatic} };
}
Dissolve read_dissolve(const Json& value) {
    Dissolve result;
    result.id = nonempty_string(value.at("id"));
    result.outgoing_participant_id = nonempty_string(value.at("outgoing"));
    result.incoming_participant_id = nonempty_string(value.at("incoming"));
    result.range = read_range(value.at("range"));
    result.phase_range = read_range(value.at("phase"));
    result.stack_order = integer(value.at("order"));
    result.enabled = value.at("enabled").get<bool>();
    result.automatic = value.at("automatic").get<bool>();
    require(result.outgoing_participant_id != result.incoming_participant_id,
            "edit-state transition has identical participants");
    return result;
}

using Bounds = std::map<std::string, TimeRange>;
struct SavedTrack {
    std::string id;
    Bounds bounds;
    std::vector<Dissolve> dissolves;
};
SavedTrack read_track(const std::string& text) {
    const auto value = Json::parse(text);
    require(integer(value.at("version")) == 1, "unsupported transition-state version");
    SavedTrack result;
    result.id = nonempty_string(value.at("track"));
    require(value.at("participants").is_object(), "edit-state participant bounds are invalid");
    for (const auto& participant : value.at("participants").items()) {
        require(!participant.key().empty(), "edit-state participant identity is empty");
        result.bounds.emplace(participant.key(), read_range(participant.value()));
    }
    require(value.at("dissolves").is_array(), "edit-state transitions are invalid");
    std::set<std::string> ids;
    for (const auto& entry : value.at("dissolves")) {
        auto dissolve = read_dissolve(entry);
        require(ids.insert(dissolve.id).second, "edit-state transition identity is duplicated");
        result.dissolves.push_back(std::move(dissolve));
    }
    return result;
}

bool mapping_equal(const SourceMapping& left, const SourceMapping& right, Time reference) {
    return left.rate == right.rate && left.loop_range == right.loop_range &&
        left.source_time(reference) == right.source_time(reference);
}
Time absolute(Time value) { return value < Time{0} ? Time{0} - value : value; }
bool native_boundary_equal(Time left, Time right) {
    return absolute(left - right) <= Time{2, 1000000000};
}
bool native_mapping_equal(const SourceMapping& left, const SourceMapping& right, Time reference) {
    if (left.rate != right.rate || left.loop_range != right.loop_range) return false;
    auto difference = absolute(left.source_time(reference) - right.source_time(reference));
    if (left.loop_range) difference = std::min(difference, left.loop_range->duration() - difference);
    // Host capture rounds each time and rate independently to 1e-9. The error
    // bound includes both source/time observations and rate error over the span.
    // This tolerance is only for reconciling native observations. Render times
    // and accepted canonical mappings remain exact rational values.
    const auto tick = Time{1, 1000000000};
    const auto span = absolute(reference - left.timeline_origin) + absolute(reference - right.timeline_origin);
    const auto bound = tick * (Rational{2} + absolute(left.rate) * Rational{2} + span);
    return difference <= bound;
}
bool global_mapping_equal(const Clip& current, const SavedItem& previous) {
    return current.source_id == previous.source &&
        mapping_equal(current.mapping, previous.mapping, previous.range.start);
}
bool rigid_copy_or_move(const Clip& current, const SavedItem& previous) {
    return current.range.duration() == previous.range.duration() &&
        current.source_id == previous.source && current.mapping.rate == previous.mapping.rate &&
        current.mapping.loop_range == previous.mapping.loop_range &&
        current.mapping.source_time(current.range.start) == previous.mapping.source_time(previous.range.start);
}
TimeRange shifted(TimeRange range, Time delta) { return {range.start + delta, range.end + delta}; }
std::optional<TimeRange> shifted(const std::optional<TimeRange>& range, Time delta) {
    return range ? std::optional<TimeRange>{shifted(*range, delta)} : std::nullopt;
}

void canonicalize_observation(Clip& clip, const SavedItem& previous) {
    if (clip.source_id != previous.source || clip.mapping.rate != previous.native_mapping.rate ||
        clip.mapping.loop_range != previous.native_mapping.loop_range) return;
    if (clip.range == previous.native_range &&
        mapping_equal(clip.mapping, previous.native_mapping, clip.range.start)) {
        clip.range = previous.range;
        clip.mapping = previous.mapping;
        return;
    }
    const auto delta = clip.range.start - previous.native_range.start;
    if (delta != Time{0} &&
        native_boundary_equal(clip.range.end - previous.native_range.end, delta) &&
        native_boundary_equal(clip.mapping.source_time(clip.range.start),
                              previous.native_mapping.source_time(previous.native_range.start))) {
        clip.range = shifted(previous.range, delta);
        clip.mapping = previous.mapping;
        clip.mapping.timeline_origin = clip.mapping.timeline_origin + delta;
        return;
    }
    if (clip.range != previous.native_range &&
        native_mapping_equal(clip.mapping, previous.native_mapping, clip.range.start)) {
        if (native_boundary_equal(clip.range.start, previous.native_range.start)) clip.range.start = previous.range.start;
        if (native_boundary_equal(clip.range.end, previous.native_range.end)) clip.range.end = previous.range.end;
        clip.mapping = previous.mapping;
    }
}

bool same_parent_observation(const SavedItem& left, const SavedItem& right) {
    return left.owner == right.owner && left.track == right.track && left.take == right.take &&
        left.participant == right.participant && left.source == right.source && left.range == right.range &&
        mapping_equal(left.mapping, right.mapping, left.range.start) &&
        left.native_in == right.native_in && left.native_out == right.native_out &&
        left.fade_in == right.fade_in && left.fade_out == right.fade_out;
}

std::optional<TimeRange> reconcile_fade(
    const std::optional<TimeRange>& observed, const std::optional<Time>& previous_native,
    const std::optional<TimeRange>& previous_phase, const Clip& current,
    const SavedItem& previous, bool pure_split) {
    if (pure_split) return previous_phase;
    const auto native = fade_length(observed);
    const bool partial_phase = previous_phase &&
        (previous_phase->start < previous.range.start || previous.range.end < previous_phase->end);
    const bool trim_clamped_handle = current.range != previous.range && partial_phase &&
        previous_native && native && *previous_native > current.range.duration() &&
        *native == current.range.duration() && global_mapping_equal(current, previous);
    if (native != previous_native && !trim_clamped_handle) return observed; // An explicit handle edit.
    if (rigid_copy_or_move(current, previous))
        return shifted(previous_phase, current.range.start - previous.range.start);
    if (current.range == previous.range) return previous_phase;
    if (partial_phase && global_mapping_equal(current, previous)) return previous_phase;
    // Ordinary edge trims keep REAPER's edge-relative manual fade semantics.
    return observed;
}

Bounds participant_bounds(const VideoTrack& track) {
    Bounds result;
    for (const auto& clip : track.clips) {
        auto entry = result.emplace(clip.participant_id, clip.range);
        entry.first->second.start = std::min(entry.first->second.start, clip.range.start);
        entry.first->second.end = std::max(entry.first->second.end, clip.range.end);
    }
    return result;
}

std::string detached_id(const std::string& track, const std::string& anchor) {
    return "part/" + std::to_string(track.size()) + ":" + track + "/" +
           std::to_string(anchor.size()) + ":" + anchor;
}

void group_copied_pieces(VideoTrack& track, const std::vector<std::optional<SavedItem>>& previous,
                         const std::vector<bool>& pure_split) {
    using Key = std::tuple<std::string, std::string, Time>;
    std::map<Key, std::vector<std::size_t>> copies;
    for (std::size_t index = 0; index < track.clips.size(); ++index) {
        if (!previous[index] || pure_split[index]) continue;
        const auto& saved = *previous[index];
        const auto& clip = track.clips[index];
        if ((saved.track == track.id && saved.owner == clip.id) || !rigid_copy_or_move(clip, saved)) continue;
        copies[{saved.track, saved.participant, clip.range.start - saved.range.start}].push_back(index);
    }
    for (auto& copy : copies) {
        auto& indices = copy.second;
        std::sort(indices.begin(), indices.end(), [&](std::size_t left, std::size_t right) {
            const auto& a = track.clips[left];
            const auto& b = track.clips[right];
            if (a.range.start != b.range.start) return a.range.start < b.range.start;
            if (a.range.end != b.range.end) return a.range.end < b.range.end;
            return a.id < b.id;
        });
        std::vector<std::size_t> group;
        auto finish = [&] {
            if (group.empty()) return;
            const auto identity = detached_id(track.id, track.clips[group.front()].id);
            auto order = track.clips[group.front()].stack_order;
            for (const auto index : group) order = std::min(order, track.clips[index].stack_order);
            for (const auto index : group) {
                track.clips[index].participant_id = identity;
                track.clips[index].stack_order = order;
            }
            group.clear();
        };
        for (const auto index : indices) {
            if (!group.empty() && track.clips[group.back()].range.end != track.clips[index].range.start) finish();
            group.push_back(index);
        }
        finish();
    }
}

void detach_discontinuous_pieces(VideoTrack& track, const std::vector<Time>& movement) {
    std::map<std::string, std::vector<std::size_t>> participants;
    std::set<std::string> used;
    for (std::size_t index = 0; index < track.clips.size(); ++index) {
        participants[track.clips[index].participant_id].push_back(index);
        used.insert(track.clips[index].participant_id);
    }
    for (auto& entry : participants) {
        auto& indices = entry.second;
        std::sort(indices.begin(), indices.end(), [&](std::size_t left, std::size_t right) {
            const auto& a = track.clips[left];
            const auto& b = track.clips[right];
            if (a.range.start != b.range.start) return a.range.start < b.range.start;
            if (a.range.end != b.range.end) return a.range.end < b.range.end;
            return a.id < b.id;
        });
        std::vector<std::vector<std::size_t>> groups;
        for (const auto index : indices) {
            if (groups.empty() ||
                track.clips[groups.back().back()].range.end != track.clips[index].range.start ||
                movement[groups.back().back()] != movement[index]) groups.emplace_back();
            groups.back().push_back(index);
        }
        if (groups.size() <= 1) continue;
        std::size_t keep = 0;
        for (std::size_t group = 0; group < groups.size(); ++group) {
            if (movement[groups[group].front()] == Time{0}) { keep = group; break; }
        }
        for (std::size_t group = 0; group < groups.size(); ++group) {
            if (group == keep) continue;
            auto identity = detached_id(track.id, track.clips[groups[group].front()].id);
            while (!used.insert(identity).second) identity += "/copy";
            for (const auto index : groups[group]) track.clips[index].participant_id = identity;
        }
    }
}

void carry_transitions(VideoTrack& track, const std::optional<SavedTrack>& previous,
                       const std::vector<std::optional<SavedItem>>& item_state) {
    const auto bounds = participant_bounds(track);
    if (previous) {
        track.dissolves = previous->id == track.id ? previous->dissolves : std::vector<Dissolve>{};
        struct Copy {
            std::string old_participant;
            std::string participant;
            Time delta;
            bool consistent = true;
            std::int64_t order = 0;
        };
        std::map<std::string, Copy> copies;
        for (std::size_t index = 0; index < track.clips.size(); ++index) {
            if (!item_state[index] || item_state[index]->track != previous->id) continue;
            const auto& saved = *item_state[index];
            const auto& clip = track.clips[index];
            if (saved.participant == clip.participant_id) continue;
            const auto delta = clip.range.start - saved.range.start;
            auto entry = copies.emplace(clip.participant_id,
                Copy{saved.participant, clip.participant_id, delta, true, clip.stack_order});
            auto& copy = entry.first->second;
            copy.consistent = copy.consistent && copy.old_participant == saved.participant &&
                copy.delta == delta && rigid_copy_or_move(clip, saved);
            copy.order = std::max(copy.order, clip.stack_order);
        }
        for (auto& entry : copies) {
            auto& copy = entry.second;
            const auto old = previous->bounds.find(copy.old_participant);
            copy.consistent = copy.consistent && old != previous->bounds.end() &&
                bounds.at(copy.participant) == shifted(old->second, copy.delta);
        }
        // A native Track/item-group duplicate copies all pieces and its existing
        // transition phase. Re-key both participants together, including a split
        // within the overlap; reconstructing separate fades would restart it.
        for (const auto& transition : previous->dissolves) {
            for (const auto& out_entry : copies) {
                const auto& outgoing = out_entry.second;
                if (!outgoing.consistent || outgoing.old_participant != transition.outgoing_participant_id) continue;
                for (const auto& in_entry : copies) {
                    const auto& incoming = in_entry.second;
                    if (!incoming.consistent || incoming.old_participant != transition.incoming_participant_id ||
                        incoming.delta != outgoing.delta) continue;
                    auto copied = transition;
                    copied.id = "copy/" + std::to_string(transition.id.size()) + ":" + transition.id + "/" +
                        detached_id(outgoing.participant, incoming.participant);
                    copied.outgoing_participant_id = outgoing.participant;
                    copied.incoming_participant_id = incoming.participant;
                    copied.range = shifted(transition.range, outgoing.delta);
                    copied.phase_range = shifted(transition.phase_range, outgoing.delta);
                    copied.stack_order = std::max(outgoing.order, incoming.order);
                    track.dissolves.push_back(std::move(copied));
                }
            }
        }
    }
    std::vector<Dissolve> kept;
    for (auto transition : track.dissolves) {
        const auto outgoing = bounds.find(transition.outgoing_participant_id);
        const auto incoming = bounds.find(transition.incoming_participant_id);
        if (outgoing == bounds.end() || incoming == bounds.end()) continue;
        if (previous && previous->id == track.id) {
            const auto old_outgoing = previous->bounds.find(transition.outgoing_participant_id);
            const auto old_incoming = previous->bounds.find(transition.incoming_participant_id);
            if (old_outgoing != previous->bounds.end() && old_incoming != previous->bounds.end()) {
                const auto delta = outgoing->second.start - old_outgoing->second.start;
                if (outgoing->second.end - old_outgoing->second.end == delta &&
                    incoming->second.start - old_incoming->second.start == delta &&
                    incoming->second.end - old_incoming->second.end == delta) {
                    transition.range = shifted(transition.range, delta);
                    transition.phase_range = shifted(transition.phase_range, delta);
                }
            }
        }
        if (!transition.automatic) {
            transition.range.start = std::max(transition.range.start,
                std::max(outgoing->second.start, incoming->second.start));
            transition.range.end = std::min(transition.range.end,
                std::min(outgoing->second.end, incoming->second.end));
            if (transition.range.empty()) continue;
        }
        kept.push_back(std::move(transition));
    }
    track.dissolves = std::move(kept);
    reconcile_automatic_dissolves(track);
}

} // namespace

ReconciledEditState reconcile_edits(
    VideoTrack& current, const std::map<std::string, std::string>& item_saved_json,
    const std::string& track_saved_json) {
    try {
        require(!current.id.empty(), "native track identity is empty");
        VideoTrack working = current;
        std::vector<std::optional<SavedItem>> previous(working.clips.size());
        std::vector<std::optional<Time>> native_in(working.clips.size()), native_out(working.clips.size());
        std::vector<TimeRange> native_ranges;
        std::vector<SourceMapping> native_mappings;
        std::vector<FadeCurve> native_in_curves, native_out_curves;
        std::optional<SavedTrack> track_state;
        if (!track_saved_json.empty()) track_state = read_track(track_saved_json);
        std::set<std::string> ids;
        std::map<std::string, std::vector<std::size_t>> owner_groups;
        std::optional<std::int64_t> highest_order;
        for (std::size_t index = 0; index < working.clips.size(); ++index) {
            auto& clip = working.clips[index];
            require(!clip.id.empty() && ids.insert(clip.id).second, "native item identity is missing or repeated");
            require(!clip.take_id.empty() && !clip.source_id.empty(), "native Take/source identity is empty");
            require(!clip.range.empty(), "native item range is empty");
            native_in[index] = fade_length(clip.fade_in);
            native_out[index] = fade_length(clip.fade_out);
            native_ranges.push_back(clip.range);
            native_mappings.push_back(clip.mapping);
            native_in_curves.push_back(clip.in_curve);
            native_out_curves.push_back(clip.out_curve);
            const auto saved = item_saved_json.find(clip.id);
            if (saved == item_saved_json.end() || saved->second.empty()) continue;
            previous[index] = read_item(saved->second);
            canonicalize_observation(clip, *previous[index]);
            if (previous[index]->track != working.id) continue;
            owner_groups[previous[index]->owner].push_back(index);
            highest_order = highest_order ? std::max(*highest_order, previous[index]->order) : previous[index]->order;
        }

        std::vector<bool> pure_split(working.clips.size(), false);
        std::vector<SplitInheritance> new_split_children;
        for (auto& group : owner_groups) {
            auto& indices = group.second;
            if (indices.size() < 2) continue;
            const auto& parent = *previous[indices.front()];
            std::sort(indices.begin(), indices.end(), [&](std::size_t left, std::size_t right) {
                return working.clips[left].range.start < working.clips[right].range.start;
            });
            bool partition = native_boundary_equal(working.clips[indices.front()].range.start, parent.range.start);
            Time next = parent.range.start;
            for (const auto index : indices) {
                const auto& clip = working.clips[index];
                partition = partition && same_parent_observation(parent, *previous[index]) &&
                    native_boundary_equal(clip.range.start, next) && global_mapping_equal(clip, parent);
                next = clip.range.end;
            }
            partition = partition && native_boundary_equal(next, parent.range.end);
            if (partition) {
                const bool parent_present = std::any_of(indices.begin(), indices.end(), [&](std::size_t index) {
                    return working.clips[index].id == parent.owner && working.clips[index].take_id == parent.take;
                });
                for (std::size_t part = 0; part < indices.size(); ++part) {
                    const auto index = indices[part];
                    pure_split[index] = true;
                    auto& clip = working.clips[index];
                    clip.range.start = part == 0 ? parent.range.start : clip.range.start;
                    clip.range.end = part + 1 == indices.size() ? parent.range.end : working.clips[indices[part + 1]].range.start;
                    clip.mapping = parent.mapping;
                    if (parent_present && clip.id != parent.owner && clip.take_id != parent.take) {
                        new_split_children.push_back({parent.owner, parent.take, clip.id, clip.take_id,
                            (native_ranges[index].start - parent.native_range.start) * absolute(parent.native_mapping.rate)});
                    }
                }
            }
        }

        const bool has_prior_orders = highest_order.has_value();
        std::vector<Time> movement(working.clips.size());
        for (std::size_t index = 0; index < working.clips.size(); ++index) {
            auto& clip = working.clips[index];
            if (!previous[index]) {
                clip.participant_id = clip.id;
            } else {
                const auto& saved = *previous[index];
                const bool same_owner = saved.track == working.id && saved.owner == clip.id;
                clip.participant_id = same_owner || pure_split[index] ? saved.participant : clip.id;
                clip.fade_in = reconcile_fade(clip.fade_in, saved.native_in, saved.fade_in, clip, saved, pure_split[index]);
                clip.fade_out = reconcile_fade(clip.fade_out, saved.native_out, saved.fade_out, clip, saved, pure_split[index]);
                auto restore_curve = [&](FadeCurve& current, FadeCurve observed, FadeCurve visual) {
                    if (pure_split[index] || (current.direction == observed.direction && current.s == observed.s))
                        current = visual;
                };
                restore_curve(clip.in_curve, saved.native_in_curve, saved.in_curve);
                restore_curve(clip.out_curve, saved.native_out_curve, saved.out_curve);
                if (rigid_copy_or_move(clip, saved)) movement[index] = clip.range.start - saved.range.start;
                if (same_owner || pure_split[index]) {
                    clip.stack_order = saved.order;
                    continue;
                }
            }
            if (has_prior_orders) {
                require(*highest_order < std::numeric_limits<std::int64_t>::max(), "visual stack order overflow");
                clip.stack_order = ++*highest_order;
            }
        }
        group_copied_pieces(working, previous, pure_split);
        detach_discontinuous_pieces(working, movement);
        carry_transitions(working, track_state, previous);

        ReconciledEditState result;
        result.new_split_children = std::move(new_split_children);
        for (std::size_t index = 0; index < working.clips.size(); ++index) {
            const auto& clip = working.clips[index];
            Json value{ {"version", 1}, {"track", working.id}, {"owner", clip.id}, {"take", clip.take_id},
                        {"participant", clip.participant_id}, {"source", clip.source_id},
                        {"range", range_json(clip.range)}, {"mapping", mapping_json(clip.mapping)},
                        {"native_range", range_json(native_ranges[index])},
                        {"native_mapping", mapping_json(native_mappings[index])},
                        {"native_in", optional_time_json(native_in[index])},
                        {"native_out", optional_time_json(native_out[index])},
                        {"fade_in", optional_range_json(clip.fade_in)}, {"fade_out", optional_range_json(clip.fade_out)},
                        {"in_curve", {clip.in_curve.direction, clip.in_curve.s}},
                        {"out_curve", {clip.out_curve.direction, clip.out_curve.s}},
                        {"native_in_curve", {native_in_curves[index].direction, native_in_curves[index].s}},
                        {"native_out_curve", {native_out_curves[index].direction, native_out_curves[index].s}},
                        {"order", clip.stack_order} };
            result.item_state.emplace(clip.id, value.dump());
        }
        Json bounds = Json::object();
        for (const auto& participant : participant_bounds(working))
            bounds[participant.first] = range_json(participant.second);
        Json transitions = Json::array();
        for (const auto& transition : working.dissolves) transitions.push_back(dissolve_json(transition));
        result.track_state = Json({ {"version", 1}, {"track", working.id},
            {"participants", std::move(bounds)}, {"dissolves", std::move(transitions)} }).dump();
        current = std::move(working);
        return result;
    } catch (const std::exception& error) {
        throw std::invalid_argument(std::string("ReaMier visual edit state: ") + error.what());
    }
}

} // namespace reamier::host
