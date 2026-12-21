#include "reamier/model.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>
#include <utility>

namespace reamier {
namespace {

using Unsigned = std::uint64_t;
constexpr auto integer_max = std::numeric_limits<std::int64_t>::max();
constexpr auto integer_min = std::numeric_limits<std::int64_t>::min();

Unsigned magnitude(std::int64_t value) noexcept {
    return value < 0 ? Unsigned(-(value + 1)) + 1 : Unsigned(value);
}

std::int64_t signed_magnitude(Unsigned value, bool negative) {
    const auto limit = Unsigned(integer_max) + Unsigned(negative);
    if (value > limit) {
        throw std::overflow_error("rational numerator overflow");
    }
    if (negative && value == Unsigned(integer_max) + 1) {
        return integer_min;
    }
    return negative ? -static_cast<std::int64_t>(value) : static_cast<std::int64_t>(value);
}

Unsigned checked_product(Unsigned lhs, Unsigned rhs) {
    if (rhs != 0 && lhs > std::numeric_limits<Unsigned>::max() / rhs) {
        throw std::overflow_error("rational multiplication overflow");
    }
    return lhs * rhs;
}

std::int64_t scaled_numerator(std::int64_t numerator, std::int64_t scale) {
    return signed_magnitude(checked_product(magnitude(numerator), Unsigned(scale)), numerator < 0);
}

std::int64_t checked_sum(std::int64_t lhs, std::int64_t rhs, bool subtract) {
    if (subtract) {
        if ((rhs > 0 && lhs < integer_min + rhs) || (rhs < 0 && lhs > integer_max + rhs)) {
            throw std::overflow_error("rational subtraction overflow");
        }
        return lhs - rhs;
    }
    if ((rhs > 0 && lhs > integer_max - rhs) || (rhs < 0 && lhs < integer_min - rhs)) {
        throw std::overflow_error("rational addition overflow");
    }
    return lhs + rhs;
}

Rational sum(Rational lhs, Rational rhs, bool subtract) {
    const auto shared = std::gcd(lhs.denominator(), rhs.denominator());
    const auto left_scale = rhs.denominator() / shared;
    const auto right_scale = lhs.denominator() / shared;
    const auto numerator = checked_sum(scaled_numerator(lhs.numerator(), left_scale),
                                       scaled_numerator(rhs.numerator(), right_scale), subtract);
    const auto reduction = std::gcd(magnitude(numerator), Unsigned(shared));
    const auto denominator = checked_product(Unsigned(right_scale),
                                              Unsigned(rhs.denominator()) / reduction);
    if (denominator > Unsigned(integer_max)) {
        throw std::overflow_error("rational denominator overflow");
    }
    return Rational(numerator / static_cast<std::int64_t>(reduction),
                    static_cast<std::int64_t>(denominator));
}

int compare_positive(Unsigned left_numerator, Unsigned left_denominator,
                     Unsigned right_numerator, Unsigned right_denominator) noexcept {
    bool inverted = false;
    for (;;) {
        const auto left_whole = left_numerator / left_denominator;
        const auto right_whole = right_numerator / right_denominator;
        if (left_whole != right_whole) {
            const auto comparison = left_whole < right_whole ? -1 : 1;
            return inverted ? -comparison : comparison;
        }
        const auto left_remainder = left_numerator % left_denominator;
        const auto right_remainder = right_numerator % right_denominator;
        if (left_remainder == 0 || right_remainder == 0) {
            const auto comparison = left_remainder == right_remainder ? 0 :
                (left_remainder == 0 ? -1 : 1);
            return inverted ? -comparison : comparison;
        }
        left_numerator = left_denominator;
        left_denominator = left_remainder;
        right_numerator = right_denominator;
        right_denominator = right_remainder;
        inverted = !inverted;
    }
}

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::invalid_argument(message);
    }
}

void validate_opacity(double opacity) {
    require(std::isfinite(opacity) && opacity >= 0.0 && opacity <= 1.0,
            "opacity must be finite and between zero and one");
}

struct Participant {
    std::string id;
    TimeRange range;
    std::int64_t stack_order = 0;
    bool any_enabled = false;
    std::vector<TimeRange> pieces;
    std::string owner;
    bool visual = true;
};

std::map<std::string, Participant> participants(const VideoTrack& track) {
    std::map<std::string, Participant> result;
    for (const auto& clip : track.clips) {
        require(!clip.participant_id.empty(), "clip participant id is empty");
        require(!clip.range.empty(), "clip range must have a positive duration");
        auto entry = result.emplace(clip.participant_id,
            Participant{clip.participant_id, clip.range, clip.stack_order, clip.enabled, {}, clip.owner, true});
        auto& participant = entry.first->second;
        participant.visual = participant.visual && participant.owner == clip.owner &&
            clip.kind != LayerKind::controller && clip.kind != LayerKind::adjustment;
        participant.range.start = std::min(participant.range.start, clip.range.start);
        participant.range.end = std::max(participant.range.end, clip.range.end);
        participant.stack_order = std::max(participant.stack_order, clip.stack_order);
        participant.any_enabled = participant.any_enabled || clip.enabled;
        participant.pieces.push_back(clip.range);
    }
    for (auto& entry : result) {
        auto& pieces = entry.second.pieces;
        std::sort(pieces.begin(), pieces.end(), [](const TimeRange& lhs, const TimeRange& rhs) {
            return lhs.start < rhs.start;
        });
        for (std::size_t index = 1; index < pieces.size(); ++index) {
            require(pieces[index - 1].end == pieces[index].start,
                    "participant pieces must be contiguous without overlap");
        }
    }
    return result;
}

bool ordinary_overlap(const Participant& outgoing, const Participant& incoming) {
    return outgoing.visual && incoming.visual && outgoing.owner == incoming.owner &&
           outgoing.range.start < incoming.range.start &&
           incoming.range.start < outgoing.range.end &&
           outgoing.range.end <= incoming.range.end;
}

TimeRange transition_range(const Participant& outgoing, const Participant& incoming) {
    return {incoming.range.start, outgoing.range.end};
}

std::string automatic_id(const std::string& outgoing, const std::string& incoming) {
    return "auto/" + std::to_string(outgoing.size()) + ":" + outgoing + "/" +
        std::to_string(incoming.size()) + ":" + incoming;
}

void validate_effects(const std::vector<Effect>& effects, std::set<std::string>& ids) {
    for (const auto& effect : effects) {
        require(!effect.id.empty() && ids.insert(effect.id).second,
                "owner-scoped effect ids must be present and unique");
        require(!effect.service.empty(), "effect service is empty");
        for (const auto& parameter : effect.parameters) {
            require(!parameter.first.empty() && std::isfinite(parameter.second),
                    "effect parameter must have a name and finite value");
            require(effect.properties.count(parameter.first) == 0,
                    "effect property has both numeric and string values");
        }
    }
}

} // namespace

Rational::Rational(std::int64_t numerator, std::int64_t denominator)
    : numerator_(numerator), denominator_(denominator) {
    if (denominator <= 0) {
        throw std::invalid_argument("rational denominator must be positive");
    }
    const auto divisor = static_cast<std::int64_t>(std::gcd(magnitude(numerator), Unsigned(denominator)));
    numerator_ /= divisor;
    denominator_ /= divisor;
}

double Rational::to_double() const noexcept {
    return static_cast<double>(numerator_) / static_cast<double>(denominator_);
}

std::int64_t Rational::floor() const noexcept {
    const auto whole = numerator_ / denominator_;
    return numerator_ % denominator_ < 0 ? whole - 1 : whole;
}

Rational Rational::from_seconds(double value, std::int64_t ticks_per_second) {
    if (!std::isfinite(value) || ticks_per_second <= 0) {
        throw std::invalid_argument("seconds and tick resolution must be finite and valid");
    }
    const auto ticks = std::round(static_cast<long double>(value) * ticks_per_second);
    // 2^63 has an exact floating representation, unlike INT64_MAX on MSVC.
    const auto limit = std::ldexp(1.0L, 63);
    if (ticks < -limit || ticks >= limit) {
        throw std::overflow_error("seconds exceed the rational time range");
    }
    return {static_cast<std::int64_t>(ticks), ticks_per_second};
}

Rational operator+(Rational lhs, Rational rhs) { return sum(lhs, rhs, false); }
Rational operator-(Rational lhs, Rational rhs) { return sum(lhs, rhs, true); }

Rational operator*(Rational lhs, Rational rhs) {
    auto left_numerator = magnitude(lhs.numerator());
    auto right_numerator = magnitude(rhs.numerator());
    auto left_denominator = Unsigned(lhs.denominator());
    auto right_denominator = Unsigned(rhs.denominator());
    const auto first = std::gcd(left_numerator, right_denominator);
    left_numerator /= first;
    right_denominator /= first;
    const auto second = std::gcd(right_numerator, left_denominator);
    right_numerator /= second;
    left_denominator /= second;
    const auto denominator = checked_product(left_denominator, right_denominator);
    if (denominator > Unsigned(integer_max)) {
        throw std::overflow_error("rational denominator overflow");
    }
    return {signed_magnitude(checked_product(left_numerator, right_numerator),
                             (lhs.numerator() < 0) != (rhs.numerator() < 0)),
            static_cast<std::int64_t>(denominator)};
}

Rational operator/(Rational lhs, Rational rhs) {
    if (rhs.numerator() == 0) {
        throw std::invalid_argument("rational division by zero");
    }
    auto numerator = magnitude(lhs.numerator());
    auto divisor = magnitude(rhs.numerator());
    auto denominator = Unsigned(lhs.denominator());
    auto multiplier = Unsigned(rhs.denominator());
    const auto first = std::gcd(numerator, divisor);
    numerator /= first;
    divisor /= first;
    const auto second = std::gcd(multiplier, denominator);
    multiplier /= second;
    denominator /= second;
    const auto result_denominator = checked_product(denominator, divisor);
    if (result_denominator > Unsigned(integer_max)) {
        throw std::overflow_error("rational denominator overflow");
    }
    return {signed_magnitude(checked_product(numerator, multiplier),
                             (lhs.numerator() < 0) != (rhs.numerator() < 0)),
            static_cast<std::int64_t>(result_denominator)};
}

bool operator==(Rational lhs, Rational rhs) noexcept {
    return lhs.numerator() == rhs.numerator() && lhs.denominator() == rhs.denominator();
}

bool operator<(Rational lhs, Rational rhs) noexcept {
    if ((lhs.numerator() < 0) != (rhs.numerator() < 0)) {
        return lhs.numerator() < 0;
    }
    const auto comparison = compare_positive(magnitude(lhs.numerator()), Unsigned(lhs.denominator()),
                                             magnitude(rhs.numerator()), Unsigned(rhs.denominator()));
    return lhs.numerator() < 0 ? comparison > 0 : comparison < 0;
}

bool TimeRange::contains(Time time) const noexcept { return start <= time && time < end; }
bool TimeRange::empty() const noexcept { return end <= start; }
Time TimeRange::duration() const { return end - start; }
bool operator==(const TimeRange& lhs, const TimeRange& rhs) noexcept {
    return lhs.start == rhs.start && lhs.end == rhs.end;
}
bool operator!=(const TimeRange& lhs, const TimeRange& rhs) noexcept { return !(lhs == rhs); }
bool overlaps(const TimeRange& lhs, const TimeRange& rhs) noexcept {
    return !lhs.empty() && !rhs.empty() && lhs.start < rhs.end && rhs.start < lhs.end;
}

Time frame_time(std::int64_t frame_index, Rational frame_rate, Time origin) {
    require(frame_rate > Rational{0}, "frame rate must be positive");
    return origin + Rational{frame_index} / frame_rate;
}

bool ordered_stretch_pair(Rational rate, Time left, Time right) {
    return rate < 0 ? right <= left : left <= right;
}

namespace {
constexpr std::int64_t remap_ticks = 3000000000LL;
Time remap_seconds(double seconds) {
    return Time::from_seconds(seconds, remap_ticks);
}
}

Time native_video_source_time(const Clip& clip, Time timeline) {
    const auto native = clip.mapping.source_time(timeline);
    if (clip.kind == LayerKind::composition && clip.reverse_composition)
        return clip.composition_length - native - Time(1,1000000000);
    return native;
}

// Absolute media seconds or child-composition local seconds. An enabled
// remap replaces the entire native mapping, including reverse and looping.
Time video_source_time(const Scene& scene, const Clip& clip, Time timeline) {
    for (const auto& effect : clip.effects) {
        if (effect.enabled && effect.service == "reamier.time_remap") {
            const auto key = evaluate_effect(effect, timeline, scene.animation);
            // 3 GHz represents both nanoseconds and standard film/NTSC frame
            // boundaries exactly. A 1 GHz rounding can seek one frame early.
            return remap_seconds(key.parameters.at("source_time"));
        }
    }
    return native_video_source_time(clip,timeline);
}

std::vector<TimeRemapKey> project_time_remap(const Clip& clip, Rational fps) {
    require(clip.kind == LayerKind::media || clip.kind == LayerKind::composition,
            "Time Remap requires video media or a composition");
    require(!clip.range.empty() && fps > 0, "Time Remap requires a positive duration and frame rate");
    constexpr std::size_t max_keys = 200002;
    constexpr std::int64_t max_samples = 2000000;
    std::set<Time> boundaries{clip.range.start,clip.range.end};
    for (const auto& marker : clip.mapping.markers)
        if (clip.range.contains(marker.timeline)) boundaries.insert(marker.timeline);
    require(boundaries.size() <= max_keys, "Time Remap projection exceeds the key budget");
    const auto source_at = [&](Time t) {
        const auto source = native_video_source_time(clip,t);
        // The exact reverse endpoint is exclusive and can be -1 ns.
        if (t == clip.range.end && source < 0 && source >= Time(-1,1000000000)) return Time(0);
        require(source >= 0 && source <= Time(time_remap_max_seconds),
                "Native source time is outside the 0 to 86400 second Time Remap range");
        return remap_seconds(source.to_double());
    };
    const auto first_frame = (clip.range.start * fps).floor();
    const auto last_frame = (clip.range.end * fps).floor();
    require(first_frame < integer_max && last_frame < integer_max &&
            static_cast<long double>(last_frame)-first_frame <= max_samples,
            "Time Remap projection exceeds the automation sample budget");
    std::vector<TimeRemapKey> keys;
    const auto append = [&](TimeRemapKey key) {
        require(keys.size() < max_keys, "Time Remap projection exceeds the 200002 key budget");
        keys.push_back(key);
    };
    append({clip.range.start,source_at(clip.range.start)});
    for (auto it = std::next(boundaries.begin()); it != boundaries.end(); ++it) {
        const auto left = keys.back();
        const TimeRemapKey right{*it,source_at(*it)};
        bool needs_samples = clip.mapping.loop_range.has_value();
        const auto first = (left.timeline*fps).floor()+1;
        const auto last = (right.timeline*fps).floor();
        // A marker interval with zero slope can usually keep just its two
        // endpoints. Verify in the same tick domain as the actual remap.
        // Curves and wrapped intervals retain samples on the render grid.
        for (auto i=first; !needs_samples && i<=last; ++i) {
            const auto t = frame_time(i,fps);
            if (t >= right.timeline) break;
            const auto fraction = (t-left.timeline).to_double() /
                                  (right.timeline-left.timeline).to_double();
            const auto interpolated = left.source.to_double() +
                (right.source.to_double()-left.source.to_double())*fraction;
            needs_samples = remap_seconds(interpolated) != source_at(t);
        }
        if (needs_samples) {
            for (auto i=first;i<=last;++i) {
                const auto t=frame_time(i,fps);
                if (t >= right.timeline) break;
                append({t,source_at(t)});
            }
        }
        append(right);
    }
    return keys;
}

Time SourceMapping::source_time(Time timeline_time) const {
    auto map_time = [&]() -> Time {
        if (markers.empty()) return source_origin + (timeline_time - timeline_origin) * rate;
        const auto next = std::upper_bound(markers.begin(), markers.end(), timeline_time,
            [](Time t, const StretchMarker& m) { return t < m.timeline; });
        if (next == markers.begin() || next == markers.end()) {
            const auto& edge = next == markers.begin() ? markers.front() : markers.back();
            return edge.source + (timeline_time - edge.timeline) * rate;
        }
        const auto& left = *(next - 1);
        if (timeline_time == left.timeline) return left.source;
        // Integrate a linear change of playback speed. Quantize only the
        // interpolated offset, keeping exact endpoints and reverse epsilon.
        const double u = (timeline_time - left.timeline).to_double() /
                         (next->timeline - left.timeline).to_double();
        const double phase = u + left.slope * u * (u - 1);
        return left.source + Time::from_seconds((next->source - left.source).to_double() * phase);
    };
    const auto unwrapped = map_time();
    if (!loop_range) {
        return unwrapped;
    }
    require(!loop_range->empty(), "source loop range must be nonempty");
    const auto relative = unwrapped - loop_range->start;
    const auto duration = loop_range->duration();
    return loop_range->start + relative - Rational{(relative / duration).floor()} * duration;
}

Time normalized_source_time(const MediaAsset& asset, const SourceMapping& mapping, Time time) {
    return mapping.source_time(time) - asset.normalization_start;
}

Effect evaluate_effect(const Effect& effect, Time time, const ParameterEvaluator& evaluator) {
    Effect evaluated = effect;
    if(effect.enabled && effect.frames && !effect.frames->empty()) {
        const auto& keys=*effect.frames;
        const double t=time.to_double();
        auto right=keys.upper_bound(t);
        auto left=right==keys.begin()?right:std::prev(right);
        const bool blend=right!=keys.end() && left!=right && left->second.compatible(right->second);
        const double a=blend?(t-left->first)/(right->first-left->first):0;
        for(const auto& field:left->second.values) {
            double value=field.second;
            if(blend) value+=a*(right->second.values.at(field.first)-value);
            evaluated.parameters[field.first]=value;
        }
        evaluated.frames.reset();
    }
    if (!evaluator || !effect.enabled) {
        return evaluated;
    }
    for (auto& parameter : evaluated.parameters) {
        const auto value = evaluator(effect.id, parameter.first, time);
        if (value) {
            require(std::isfinite(*value), "evaluated parameter must be finite");
            parameter.second = *value;
        }
    }
    return evaluated;
}

double FadeCurve::evaluate(double phase) const {
    // Bounded, monotone visual approximation of REAPER's two shape controls.
    const double u = std::clamp(phase, 0., 1.);
    const double x = u + std::clamp(direction, -1., 1.) * u * (1 - u);
    const double shape = std::clamp(s, -1., 1.);
    return x + (shape < 0 ? shape * .5 : shape) * x * (1 - x) * (2 * x - 1);
}

double clip_opacity_at(const Clip& clip, Time time) {
    auto opacity = clip.opacity;
    if (clip.fade_in) {
        require(!clip.fade_in->empty(), "fade-in range must be nonempty");
        opacity *= clip.in_curve.evaluate(((time - clip.fade_in->start) / clip.fade_in->duration()).to_double());
    }
    if (clip.fade_out) {
        require(!clip.fade_out->empty(), "fade-out range must be nonempty");
        opacity *= 1.0 - clip.out_curve.evaluate(((time - clip.fade_out->start) / clip.fade_out->duration()).to_double());
    }
    return opacity;
}

double Dissolve::progress(Time time) const {
    require(!phase_range.empty(), "dissolve phase must have a positive duration");
    return std::clamp(((time - phase_range.start) / phase_range.duration()).to_double(), 0.0, 1.0);
}

const MediaAsset& find_media(const Scene& scene, const std::string& source_id) {
    const auto asset = std::find_if(scene.media.begin(), scene.media.end(), [&](const MediaAsset& value) {
        return value.id == source_id;
    });
    if (asset == scene.media.end()) {
        throw std::invalid_argument("missing media asset: " + source_id);
    }
    return *asset;
}

bool visible_track(const Scene& scene, const VideoTrack& track) {
    auto ancestor = [&](const VideoTrack& child, const VideoTrack& parent) {
        auto id = child.folder;
        while (!id.empty()) {
            if (id == parent.id) return true;
            auto it = std::find_if(scene.tracks.begin(),scene.tracks.end(),[&](const auto& t){return t.id == id;});
            if (it == scene.tracks.end()) break;
            id = it->folder;
        }
        return false;
    };
    bool solo = false, selected = false;
    for (const auto& t : scene.tracks) {
        if (!t.enabled && ancestor(track,t)) return false;
        if (!t.enabled || !t.solo) continue;
        solo = true;
        if (t.id == track.id || ancestor(t,track) || ancestor(track,t)) selected = true;
    }
    return track.enabled && (!solo || selected);
}

std::vector<std::size_t> render_stack(const Scene& scene, const std::string& folder) {
    std::vector<std::size_t> tracks;
    for (auto i=scene.tracks.size(); i>0; --i) {
        const auto& track=scene.tracks[i-1];
        if (track.folder==folder && visible_track(scene,track)) tracks.push_back(i-1);
    }
    return tracks;
}

VideoTrack scoped_track(const VideoTrack& original, const std::string& owner) {
    auto track = original;
    auto& clips = track.clips;
    clips.erase(std::remove_if(clips.begin(),clips.end(),[&](const Clip& c){
        return c.owner != owner || c.kind == LayerKind::controller;
    }),clips.end());
    std::set<std::string> participants;
    for (const auto& clip : clips)
        if (clip.kind != LayerKind::adjustment) participants.insert(clip.participant_id);
    auto& transitions = track.dissolves;
    transitions.erase(std::remove_if(transitions.begin(),transitions.end(),[&](const Dissolve& d){
        return !participants.count(d.incoming_participant_id) || !participants.count(d.outgoing_participant_id);
    }),transitions.end());
    return track;
}

void validate_scene(const Scene& scene) {
    require(scene.width > 0 && scene.height > 0 && scene.frame_rate > Rational{0},
            "scene dimensions and frame rate must be positive");
    std::set<std::string> media_ids;
    for (const auto& asset : scene.media) {
        require(!asset.id.empty() && media_ids.insert(asset.id).second,
                "media ids must be present and unique");
        require(asset.video_stream_index >= 0, "video stream index must be nonnegative");
        require(asset.frame_rate > Rational{0}, "media frame rate must be positive");
        if (asset.state == MediaState::ready) {
            require(!asset.path.empty() && asset.width > 0 && asset.height > 0,
                    "ready media requires a path and positive dimensions");
        }
        if (asset.logical_extent) {
            require(!asset.logical_extent->empty(), "media logical extent must be nonempty");
        }
    }
    std::set<std::string> track_ids;
    std::set<std::string> clip_ids;
    std::set<std::string> effect_ids;
    std::set<std::string> dissolve_ids;
    std::map<std::string, std::string> participant_tracks;
    for (const auto& track : scene.tracks) {
        require(!track.id.empty() && track_ids.insert(track.id).second,
                "track ids must be present and unique");
        validate_opacity(track.opacity);
        validate_effects(track.effects, effect_ids);
        for (const auto& fx : track.effects)
            require(fx.service != "reamier.time_remap", "Time Remap requires a video take");
        const auto members = participants(track);
        for (const auto& member : members) {
            require(participant_tracks.emplace(member.first, track.id).second,
                    "a participant cannot span multiple Video tracks");
        }
        for (const auto& clip : track.clips) {
            require(!clip.id.empty() && clip_ids.insert(clip.id).second,
                    "clip ids must be present and unique");
            require(clip.kind != LayerKind::media || media_ids.count(clip.source_id) != 0, "clip refers to an unknown media asset");
            require(clip.mapping.rate != Rational{0}, "zero-speed mapping is not supported");
            bool remapping = false;
            for (const auto& fx : clip.effects) {
                if (!fx.enabled || fx.service != "reamier.time_remap") continue;
                require(!remapping, "Only one Time Remap can be active per take");
                require(clip.kind == LayerKind::media || clip.kind == LayerKind::composition,
                        "Time Remap requires media or a composition");
                require(fx.parameters.count("source_time"), "Time Remap requires source seconds");
                remapping = true;
            }
            const auto& markers = clip.mapping.markers;
            for (std::size_t i = 0; i < markers.size(); ++i) {
                require(i == 0 || markers[i-1].timeline < markers[i].timeline, "stretch markers are out of order");
                require(i == 0 || ordered_stretch_pair(clip.mapping.rate, markers[i-1].source, markers[i].source),
                        "stretch markers change source direction");
                require(std::abs(markers[i].slope) <= 1, "invalid stretch marker slope");
            }
            if (clip.mapping.loop_range) {
                require(!clip.mapping.loop_range->empty(), "source loop range must be nonempty");
            }
            if (clip.fade_in) {
                require(!clip.fade_in->empty(), "fade-in range must be nonempty");
            }
            if (clip.fade_out) {
                require(!clip.fade_out->empty(), "fade-out range must be nonempty");
            }
            validate_opacity(clip.opacity);
            validate_effects(clip.effects, effect_ids);
        }
        for (const auto& dissolve : track.dissolves) {
            require(!dissolve.id.empty() && dissolve_ids.insert(dissolve.id).second,
                    "dissolve ids must be present and unique");
            require(!dissolve.range.empty() && !dissolve.phase_range.empty(),
                    "dissolve ranges must be nonempty");
            const auto outgoing = members.find(dissolve.outgoing_participant_id);
            const auto incoming = members.find(dissolve.incoming_participant_id);
            require(outgoing != members.end() && incoming != members.end() && outgoing != incoming,
                    "dissolve requires two distinct existing participants");
            require(outgoing->second.range.start <= dissolve.range.start &&
                    incoming->second.range.start <= dissolve.range.start &&
                    dissolve.range.end <= outgoing->second.range.end &&
                    dissolve.range.end <= incoming->second.range.end,
                    "dissolve must fit within both participants");
        }
    }
    std::map<std::string,std::string> parents, folders, owners;
    std::map<std::string,std::vector<std::string>> children;
    for (const auto& track : scene.tracks) {
        if (!track.folder.empty()) {
            require(folders.count(track.folder), "Video folder must precede its children");
        }
        folders[track.id] = track.folder;
        for (const auto& clip : track.clips) {
            owners[clip.id] = clip.owner;
            parents[clip.id] = clip.parent;
            require(clip.kind != LayerKind::composition || !clip.source_id.empty(),
                    "Root cannot be a composition source");
            if (clip.kind == LayerKind::composition) children[clip.owner].push_back(clip.source_id);
        }
    }
    for (const auto& entry : parents) {
        auto id = entry.second;
        for (int depth = 0; !id.empty(); ++depth) {
            require(parents.count(id), "Missing transform parent");
            require(owners.at(id) == owners.at(entry.first), "Parent outside composition");
            require(depth < 64, "Parent cycle or hierarchy deeper than 64");
            id = parents.at(id);
        }
    }
    std::map<std::string,int> heights;
    std::function<int(const std::string&,int)> height = [&](const std::string& id, int depth) {
        require(depth <= 32, "Composition nesting exceeds 32");
        auto& value = heights[id];
        require(value >= 0, "Composition cycle");
        if (value) return value;
        value = -1;
        int result = 1;
        for (const auto& child : children[id]) result = std::max(result, 1 + height(child, depth + 1));
        require(result <= 33, "Composition nesting exceeds 32");
        return value = result;
    };
    for (const auto& entry : children) height(entry.first, 0);
}

SplitResult split_clip(const Clip& clip, Time split_time, const SplitIdentity& right_identity) {
    require(clip.range.start < split_time && split_time < clip.range.end,
            "split must be strictly inside the clip");
    require(!right_identity.clip_id.empty() && right_identity.clip_id != clip.id,
            "split requires a new clip id");
    require(!right_identity.take_id.empty() && right_identity.take_id != clip.take_id,
            "split requires a new take id");
    require(right_identity.effect_ids.size() == clip.effects.size(),
            "split requires a new owner-scoped id for each copied effect");
    std::set<std::string> effect_ids;
    for (const auto& effect : clip.effects) {
        effect_ids.insert(effect.id);
    }
    SplitResult result{clip, clip};
    result.left.range.end = split_time;
    result.right.range.start = split_time;
    result.right.id = right_identity.clip_id;
    result.right.take_id = right_identity.take_id;
    for (std::size_t index = 0; index < result.right.effects.size(); ++index) {
        const auto& id = right_identity.effect_ids[index];
        require(!id.empty() && effect_ids.insert(id).second,
                "copied effect ids must identify the new owner uniquely");
        result.right.effects[index].id = id;
    }
    return result;
}

void reconcile_automatic_dissolves(VideoTrack& track) {
    const auto members = participants(track);
    std::vector<Dissolve> updated;
    for (auto dissolve : track.dissolves) {
        if (!dissolve.automatic) {
            updated.push_back(std::move(dissolve));
            continue;
        }
        const auto outgoing = members.find(dissolve.outgoing_participant_id);
        const auto incoming = members.find(dissolve.incoming_participant_id);
        if (outgoing == members.end() || incoming == members.end() ||
            !ordinary_overlap(outgoing->second, incoming->second)) {
            continue;
        }
        const auto range = transition_range(outgoing->second, incoming->second);
        if (dissolve.range != range) {
            dissolve.range = range;
            dissolve.phase_range = range;
            dissolve.stack_order = std::max(outgoing->second.stack_order, incoming->second.stack_order);
        }
        updated.push_back(std::move(dissolve));
    }
    std::map<std::string,std::string> scopes;
    for (const auto& member : members) scopes[member.first]=member.second.owner;
    for (auto left = members.begin(); left != members.end(); ++left) {
        auto right = left;
        for (++right; right != members.end(); ++right) {
            const Participant* outgoing = &left->second;
            const Participant* incoming = &right->second;
            if (incoming->range.start < outgoing->range.start) {
                std::swap(outgoing, incoming);
            }
            if (!outgoing->any_enabled || !incoming->any_enabled || !ordinary_overlap(*outgoing, *incoming)) {
                continue;
            }
            const auto range = transition_range(*outgoing, *incoming);
            const auto has_transition = std::any_of(updated.begin(), updated.end(), [&](const Dissolve& value) {
                return scopes.at(value.outgoing_participant_id)==outgoing->owner && overlaps(range, value.range);
            });
            const auto has_third = std::any_of(members.begin(), members.end(), [&](const auto& value) {
                const auto& other = value.second;
                return other.visual && other.owner==outgoing->owner && other.id != outgoing->id && other.id != incoming->id && other.any_enabled &&
                    overlaps(range, other.range);
            });
            if (!has_transition && !has_third) {
                updated.push_back({automatic_id(outgoing->id, incoming->id), outgoing->id, incoming->id,
                    range, range, std::max(outgoing->stack_order, incoming->stack_order), true, true});
            }
        }
    }
    track.dissolves = std::move(updated);
}

std::vector<Layer> layers_at(const VideoTrack& track, Time time, const std::string* owner) {
    if (!track.enabled) {
        return {};
    }
    std::set<std::string> participants;
    std::map<std::string, const Clip*> active;
    for (const auto& clip : track.clips) {
        if (owner) {
            if (clip.owner!=*owner || clip.kind==LayerKind::controller) continue;
            if (!track.dissolves.empty() && clip.kind!=LayerKind::adjustment)
                participants.insert(clip.participant_id);
        }
        if (clip.enabled && clip.range.contains(time)) {
            require(active.emplace(clip.participant_id, &clip).second,
                    "multiple active clips share a participant id");
        }
    }
    std::set<std::string> consumed;
    std::vector<Layer> layers;
    for (const auto& dissolve : track.dissolves) {
        if (!dissolve.enabled || !dissolve.range.contains(time)) {
            continue;
        }
        if (owner && (!participants.count(dissolve.outgoing_participant_id) ||
                      !participants.count(dissolve.incoming_participant_id))) continue;
        const auto outgoing = active.find(dissolve.outgoing_participant_id);
        const auto incoming = active.find(dissolve.incoming_participant_id);
        if (outgoing == active.end() && incoming == active.end()) {
            continue;
        }
        for (const auto* id : {&dissolve.outgoing_participant_id, &dissolve.incoming_participant_id}) {
            require(consumed.insert(*id).second, "simultaneous dissolves share a participant");
        }
        layers.push_back({outgoing == active.end() ? nullptr : outgoing->second,
                          incoming == active.end() ? nullptr : incoming->second,
                          &dissolve, dissolve.stack_order, dissolve.id});
    }
    for (const auto& entry : active) {
        if (consumed.count(entry.first) == 0) {
            const auto* clip = entry.second;
            layers.push_back({clip, nullptr, nullptr, clip->stack_order, clip->id});
        }
    }
    std::sort(layers.begin(), layers.end(), [](const Layer& lhs, const Layer& rhs) {
        if (lhs.stack_order != rhs.stack_order) {
            return lhs.stack_order < rhs.stack_order;
        }
        return lhs.stable_id < rhs.stable_id;
    });
    return layers;
}

PremultipliedRgba premultiply(double r, double g, double b, double alpha) noexcept {
    alpha = std::clamp(alpha, 0.0, 1.0);
    return {r * alpha, g * alpha, b * alpha, alpha};
}

PremultipliedRgba with_opacity(PremultipliedRgba color, double opacity) noexcept {
    opacity = std::clamp(opacity, 0.0, 1.0);
    return {color.r * opacity, color.g * opacity, color.b * opacity, color.a * opacity};
}

PremultipliedRgba source_over(PremultipliedRgba foreground, PremultipliedRgba background) noexcept {
    const auto remainder = 1.0 - foreground.a;
    return {foreground.r + remainder * background.r,
            foreground.g + remainder * background.g,
            foreground.b + remainder * background.b,
            foreground.a + remainder * background.a};
}

PremultipliedRgba cross_dissolve(PremultipliedRgba outgoing, PremultipliedRgba incoming,
                               double progress) noexcept {
    progress = std::clamp(progress, 0.0, 1.0);
    const auto remaining = 1.0 - progress;
    return {remaining * outgoing.r + progress * incoming.r,
            remaining * outgoing.g + progress * incoming.g,
            remaining * outgoing.b + progress * incoming.b,
            remaining * outgoing.a + progress * incoming.a};
}

} // namespace reamier

