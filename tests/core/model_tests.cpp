// SPDX-License-Identifier: Unlicense
#include "reamier/model.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace reamier;

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class Function>
void rejects(Function function, const std::string& message) {
    try {
        function();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error(message);
}

void same_pixel(PremultipliedRgba lhs, PremultipliedRgba rhs, const std::string& message) {
    check(std::abs(lhs.r - rhs.r) < 1e-12 && std::abs(lhs.g - rhs.g) < 1e-12 &&
          std::abs(lhs.b - rhs.b) < 1e-12 && std::abs(lhs.a - rhs.a) < 1e-12, message);
}

Clip clip(std::string id, Time start, Time end, std::int64_t order) {
    Clip result;
    result.id = std::move(id);
    result.take_id = "take-" + result.id;
    result.participant_id = "participant-" + result.id;
    result.source_id = result.id;
    result.range = {start, end};
    result.mapping = {start, Time{0}, Rational{1}};
    result.stack_order = order;
    return result;
}

PremultipliedRgba sample_clip(const Clip& value, Time time) {
    const auto position = value.mapping.source_time(time).to_double();
    const auto color = (std::sin(position) + 1.0) * 0.5;
    const auto blue = value.source_id == "a" ? 0.25 : 0.75;
    return with_opacity(premultiply(color, 1.0 - color, blue, 1.0), clip_opacity_at(value, time));
}

PremultipliedRgba sample_track(const VideoTrack& track, Time time) {
    PremultipliedRgba output;
    for (const auto& layer : layers_at(track, time)) {
        PremultipliedRgba pixel;
        if (layer.outgoing && layer.incoming) {
            pixel = cross_dissolve(sample_clip(*layer.outgoing, time), sample_clip(*layer.incoming, time),
                                   layer.dissolve->progress(time));
        } else {
            pixel = sample_clip(layer.outgoing ? *layer.outgoing : *layer.incoming, time);
        }
        output = source_over(pixel, output);
    }
    return output;
}

void rational_and_source_time() {
    check(frame_time(30000, Rational{30000, 1001}) == Time{1001}, "fractional fps must not drift");
    check(Rational{-1, 3}.floor() == -1, "negative time floor must not truncate to zero");
    const auto maximum = std::numeric_limits<std::int64_t>::max();
    const auto minimum = std::numeric_limits<std::int64_t>::min();
    check(Rational{maximum, maximum - 1} > Rational{maximum - 1, maximum},
          "fraction comparison must avoid cross-product overflow");
    check(Rational{maximum, 2} * Rational{2, maximum} == Rational{1}, "multiply must cancel first");
    check(Rational{minimum} / Rational{minimum} == Rational{1}, "minimum signed numerator must divide");
    rejects([] { Rational invalid{1, 0}; }, "zero denominator was accepted");
    rejects([] { Rational::from_seconds(std::numeric_limits<double>::infinity()); },
            "nonfinite host time was accepted");

    MediaAsset media;
    media.normalization_start = Time{5, 2};
    media.logical_extent = TimeRange{Time{5, 2}, Time{11, 4}};
    SourceMapping mapping{Time{100}, Time{5, 2}, Rational{1}};
    const auto last_sample = Time{100} + frame_time(6, Rational{25});
    check(normalized_source_time(media, mapping, last_sample) == Time{6, 25},
          "normalization must preserve the original start offset");
    check(media.logical_extent->contains(mapping.source_time(last_sample)), "last valid sample disappeared");
    check(!media.logical_extent->contains(mapping.source_time(Time{100} + Time{1, 4})),
          "CFR padded tail must remain outside the logical extent");
    mapping.rate = Rational{-1};
    mapping.source_origin = Time{11, 4};
    check(mapping.source_time(Time{100} + Time{1, 10}) == Time{53, 20},
          "reverse source mapping must retain its origin");
}

void split_preserves_the_image() {
    VideoTrack track;
    track.id = "video";
    auto outgoing = clip("a", Time{0}, Time{10}, 0);
    outgoing.mapping = {Time{0}, Time{3}, Rational{3, 2}};
    auto incoming = clip("b", Time{8}, Time{18}, 1);
    track.clips = {outgoing, incoming};
    reconcile_automatic_dissolves(track);
    check(track.dissolves.size() == 1, "ordinary overlap requires one dissolve");
    const auto original_dissolve = track.dissolves.front();
    check(original_dissolve.range == TimeRange{Time{8}, Time{10}}, "dissolve interval is incorrect");

    std::vector<PremultipliedRgba> before;
    for (int frame = 0; frame < 450; ++frame) {
        before.push_back(sample_track(track, frame_time(frame, Rational{25})));
    }
    const auto parts = split_clip(outgoing, Time{9}, {"a-right", "take-a-right", {}});
    track.clips = {parts.left, parts.right, incoming};
    reconcile_automatic_dissolves(track);
    check(track.dissolves.size() == 1 && track.dissolves.front().id == original_dissolve.id,
          "split must preserve transition identity");
    check(track.dissolves.front().phase_range == original_dissolve.phase_range,
          "split must preserve the original transition phase");
    check(track.dissolves.front().progress(Time{9}) == 0.5, "split restarted the dissolve");
    for (int frame = 0; frame < 450; ++frame) {
        same_pixel(before[frame], sample_track(track, frame_time(frame, Rational{25})),
                   "split changed an evaluated image");
    }
    check(!parts.left.range.contains(Time{9}) && parts.right.range.contains(Time{9}),
          "half-open split boundary must select exactly one child");

    auto third = clip("transparent", Time{7}, Time{11}, 2);
    third.opacity = 0.0;
    track.clips.push_back(third);
    reconcile_automatic_dissolves(track);
    check(track.dissolves.size() == 1, "third item replaced an existing dissolve");
    same_pixel(before[225], sample_track(track, Time{9}), "transparent third item changed the dissolve");

    track.clips[0].enabled = false;
    track.clips[1].enabled = false;
    same_pixel(sample_clip(incoming, Time{9}), sample_track(track, Time{9}),
               "remaining participant must retain full weight when its peer is muted");
}

void loop_and_fade_phase_survive_split() {
    auto original = clip("looped", Time{10}, Time{20}, 0);
    original.mapping = {Time{10}, Time{11, 4}, Rational{1}, TimeRange{Time{2}, Time{3}}};
    original.fade_in = TimeRange{Time{10}, Time{14}};
    original.fade_out = TimeRange{Time{16}, Time{20}};
    const auto parts = split_clip(original, Time{12}, {"looped-child", "looped-take-child", {}});
    check(original.mapping.source_time(Time{10}) == Time{11, 4}, "loop lost its source offset");
    check(original.mapping.source_time(Time{21, 2}) == Time{9, 4}, "positive loop did not wrap");
    check(original.mapping.source_time(Time{9}) == Time{11, 4}, "negative relative time did not wrap");
    check(clip_opacity_at(parts.right, Time{12}) == 0.5, "split restarted a partially completed fade");
    for (int frame = 0; frame < 250; ++frame) {
        const auto time = Time{10} + frame_time(frame, Rational{25});
        const auto& child = parts.left.range.contains(time) ? parts.left : parts.right;
        same_pixel(sample_clip(original, time), sample_clip(child, time), "loop/fade phase changed after split");
    }
    original.mapping.rate = Rational{-1};
    check(original.mapping.source_time(Time{11}) == Time{11, 4}, "reverse loop lost its phase");
    check(original.mapping.source_time(Time{43, 4}) == Time{2}, "reverse loop offset is incorrect");
    original.mapping.loop_range = TimeRange{Time{3}, Time{3}};
    rejects([&] { original.mapping.source_time(Time{12}); }, "empty loop range was accepted");
}

void alpha_crossfade_is_a_single_group() {
    const auto white = premultiply(1.0, 1.0, 1.0, 1.0);
    const auto red_background = premultiply(1.0, 0.0, 0.0, 1.0);
    same_pixel(source_over(cross_dissolve(white, white, 0.5), red_background), white,
               "opaque white dissolve leaked its background");
    const auto transparent = PremultipliedRgba{};
    const auto half_white = cross_dissolve(transparent, white, 0.5);
    same_pixel(half_white, premultiply(1.0, 1.0, 1.0, 0.5),
               "alpha and premultiplied color must interpolate together");
    check(source_over(with_opacity(white, 0.5), with_opacity(white, 0.5)).a == 0.75,
          "test must distinguish independent fades from an opaque dissolve");
}

void effect_identity_survives_edits() {
    Effect first{"take-with-fx|fx-first", "reamier.opacity", true, {{"value", 0.8}}, {}};
    Effect second{"take-with-fx|fx-second", "reamier.opacity", true, {{"value", 0.9}}, {}};
    const ParameterEvaluator curves = [](const std::string& id, const std::string& parameter, Time time)
        -> std::optional<double> {
        if (parameter != "value") return std::nullopt;
        if (id == "take-with-fx|fx-first") return time.to_double() / 10.0;
        if (id == "take-with-fx|fx-second") return 0.7;
        if (id == "new-take|fx-first") return 0.6;
        return std::nullopt;
    };
    std::vector<Effect> stack{first, second};
    std::swap(stack[0], stack[1]);
    check(evaluate_effect(stack[0], Time{2}, curves).parameters.at("value") == 0.7,
          "effect reorder redirected automation");
    check(evaluate_effect(stack[1], Time{2}, curves).parameters.at("value") == 0.2,
          "effect reorder lost the first curve");
    const auto deleted = stack.back();
    stack.pop_back();
    Effect added = deleted;
    added.id = "take-with-fx|fx-new";
    stack.push_back(added);
    check(evaluate_effect(stack.back(), Time{2}, curves).parameters.at("value") == 0.8,
          "new effect inherited a deleted instance's curve");
    stack.back() = deleted;
    check(evaluate_effect(stack.back(), Time{2}, curves).parameters.at("value") == 0.2,
          "restoring an instance lost its curve identity");
    check(first.parameters.at("value") == 0.8, "evaluation changed the persistent static state");

    auto original = clip("with-fx", Time{0}, Time{10}, 0);
    original.effects = {first, second};
    const auto split = split_clip(original, Time{4},
        {"new-child", "new-take", {"new-take|fx-first", "new-take|fx-second"}});
    check(split.right.effects[0].id == "new-take|fx-first" &&
          split.right.effects[0].parameters == first.parameters,
          "split must preserve static state with a distinct owner-scoped identity");
    check(evaluate_effect(split.left.effects[0], Time{2}, curves).parameters.at("value") == 0.2 &&
          evaluate_effect(split.right.effects[0], Time{2}, curves).parameters.at("value") == 0.6,
          "retained native FX GUIDs on different takes redirected automation");
    rejects([&] {
        split_clip(original, Time{4},
            {"new-child", "new-take", {"take-with-fx|fx-first", "new-take|fx-second"}});
    }, "split reused the original owner-scoped effect identity");
}

void stretch_and_curves() {
    auto c = clip("a", 0, 10, 0);
    c.mapping.markers = {{0, 1, .5}, {2, 5, 0}, {6, 7, 0}};
    check(c.mapping.source_time(1) == Time{5,2}, "stretch slope was ignored");
    check(c.mapping.source_time(2) == 5 && c.mapping.source_time(4) == 6, "marker boundary or interpolation");
    check(c.mapping.source_time(7) == 8, "stretch tail lost native rate");
    c.mapping.loop_range = TimeRange{1,5};
    check(c.mapping.source_time(2) == 1, "loop did not wrap after stretching");
    c.fade_in = TimeRange{0,10};
    c.in_curve = {.7, -.3};
    check(clip_opacity_at(c, 5) > .5, "curved fade remained linear");
    const auto split = split_clip(c, 3, {"child","take-child",{}});
    for (int i = 0; i < 250; ++i) {
        const auto t = frame_time(i, 25);
        const auto& part = t < Time{3} ? split.left : split.right;
        check(part.mapping.source_time(t) == c.mapping.source_time(t) &&
              clip_opacity_at(c,t) == clip_opacity_at(part,t), "split changed stretch or fade");
    }
    for (double d : {-1., 0., 1.}) for (double s : {-1., 0., 1.}) {
        const FadeCurve curve{d,s};
        check(curve.evaluate(0) == 0 && curve.evaluate(1) == 1, "fade endpoint");
        for (int n = 1; n <= 100; ++n)
            check(curve.evaluate(n*.01) >= curve.evaluate((n-1)*.01), "fade must be monotone");
    }
}

void overlap_and_validation_rules() {
    VideoTrack track;
    track.id = "video";
    track.clips = {clip("a", Time{0}, Time{5}, 0), clip("b", Time{5}, Time{10}, 1)};
    reconcile_automatic_dissolves(track);
    check(track.dissolves.empty(), "adjacent clips received a fade");
    track.clips[1].range = {Time{1}, Time{4}};
    reconcile_automatic_dissolves(track);
    check(track.dissolves.empty(), "contained clips received an automatic dissolve");
    track.clips[1].range = {Time{4}, Time{8}};
    {
        auto nested = track;
        nested.clips.back().owner = "sub";
        reconcile_automatic_dissolves(nested);
        check(nested.dissolves.empty(), "dissolve crossed a composition boundary");
        nested.clips.push_back(clip("d", Time{4}, Time{8}, 2));
        reconcile_automatic_dissolves(nested);
        check(nested.dissolves.size()==1 && nested.dissolves.front().incoming_participant_id==nested.clips.back().participant_id,
              "unrelated composition suppressed a dissolve");
        nested.dissolves.clear();
        nested.clips.back().kind=LayerKind::adjustment;
        reconcile_automatic_dissolves(nested);
        check(nested.dissolves.empty(), "adjustment participated in transition");
    }
    track.clips.push_back(clip("c", Time{9, 2}, Time{9}, 2));
    reconcile_automatic_dissolves(track);
    check(track.dissolves.empty(), "three-way overlap received competing automatic dissolves");

    Scene scene;
    MediaAsset asset;
    asset.id = "a";
    asset.path = "fixture.mkv";
    asset.width = 16;
    asset.height = 16;
    scene.media.push_back(asset);
    track.clips = {clip("a", Time{0}, Time{5}, 0)};
    scene.tracks.push_back(track);
    validate_scene(scene);
    auto& native=scene.tracks[0].clips[0].mapping;
    native.markers={{0,2,0},{1,1,0},{2,0,0}};
    rejects([&] { validate_scene(scene); }, "forward mapping accepted backward keys");
    native.rate=-1; validate_scene(scene);
    native.markers.back().source=2;
    rejects([&] { validate_scene(scene); }, "reverse mapping changed direction");
    native.markers.clear(); native.rate=1;
    auto overlapping_piece = track.clips[0];
    overlapping_piece.id = "piece";
    overlapping_piece.range = {Time{1}, Time{2}};
    scene.tracks[0].clips.push_back(overlapping_piece);
    rejects([&] { validate_scene(scene); }, "overlapping pieces shared a participant id");
}

} // namespace

void time_maps() {
    Scene order; order.tracks.resize(3); order.tracks[0].id="top"; order.tracks[1].id="off"; order.tracks[1].enabled=false; order.tracks[2].id="bottom";
    check(render_stack(order,"")==std::vector<std::size_t>{2,0},"MLT stack order");
    VideoTrack scoped; scoped.clips={clip("visible",0,3,0),clip("nested",0,3,0)};
    scoped.clips.back().owner="other";
    const std::string root;
    const auto view=layers_at(scoped,0,&root);
    check(view.size()==1 && view.front().outgoing==&scoped.clips.front(),"borrow visible clips from scene");
    Scene s; auto c=clip("media",0,6,0);
    c.mapping.markers={{0,2,0},{2,6,0}};
    c.mapping.loop_range=TimeRange{0,3};
    Effect fx; fx.id="time"; fx.service="reamier.time_remap";
    fx.parameters["source_time"]=4; c.effects.push_back(fx);
    check(video_source_time(s,c,1)==4,"remap must override stretch and loop");
    MediaAsset asset; asset.id=c.source_id; asset.frame_rate=24; s.media.push_back(asset);
    c.effects.front().parameters["source_time"]=2./24;
    check(video_source_time(s,c,0)==Time(2,24),"24fps remap selected previous frame");
    c.effects.front().parameters["source_time"]=2./24-1e-8;
    check(video_source_time(s,c,0)<Time(2,24),"subframe remap rounded forward");
    c.effects.front().parameters["source_time"]=1001./30000;
    check(video_source_time(s,c,0)==Time(1001,30000),"fractional NTSC frame lost");
    const int keys[]={0,2,2,1,3};
    s.animation=[&](const auto&,const auto&,Time t){ return double(keys[t.floor()]); };
    for (int i=0;i<5;++i) check(video_source_time(s,c,i)==keys[i],"nonmonotone video time");
    c.kind=LayerKind::composition; c.reverse_composition=true; c.composition_length=6;
    check(video_source_time(s,c,3)==1,"composition reversed twice");
    c.effects.front().enabled=false;
    check(video_source_time(s,c,1)==Time(5)-Time(1,1000000000),"bypass restores native mapping");
}

// Mirrors the native linear envelope evaluation between inserted keys.
Time sampled_projection(const std::vector<TimeRemapKey>& keys, Time time) {
    const auto next = std::lower_bound(keys.begin(), keys.end(), time,
        [](const auto& key, Time t) { return key.timeline < t; });
    if (next == keys.begin()) return next->source;
    if (next == keys.end()) return keys.back().source;
    if (next->timeline == time) return next->source;
    const auto& left = *(next-1);
    const auto u = (time-left.timeline).to_double()/(next->timeline-left.timeline).to_double();
    return Time::from_seconds(left.source.to_double() +
        (next->source.to_double()-left.source.to_double())*u,3000000000LL);
}

void project_native_time() {
    Scene scene;
    auto c = clip("projection",Time(3,10),Time(43,10),0);
    c.mapping = {c.range.start,Time(2),Rational(3,2)};
    auto verify = [&](Rational fps) {
        const auto original = c.mapping;
        const auto keys = project_time_remap(c,fps);
        check(keys.front().timeline==c.range.start && keys.back().timeline==c.range.end,
              "projection endpoints omitted");
        for (std::size_t i=1;i<keys.size();++i)
            check(keys[i-1].timeline<keys[i].timeline,"projection keys not strictly ordered");
        for (auto frame=(c.range.start*fps).floor();frame_time(frame,fps)<c.range.end;++frame) {
            auto t=frame_time(frame,fps);
            if (!c.range.contains(t)) continue;
            auto expected=Time::from_seconds(video_source_time(scene,c,t).to_double(),3000000000LL);
            check(sampled_projection(keys,t)==expected,"projection changed sampled native time");
        }
        check(c.mapping.rate==original.rate && c.mapping.markers.size()==original.markers.size()
              && c.mapping.loop_range==original.loop_range,"projection mutated native mapping");
        return keys;
    };
    check(verify(25).size()==2,"uniform playrate should remain a two-key ramp");
    c.mapping.markers={{c.range.start,2,0},{Time(13,10),3,0},{Time(33,10),7,0}};
    auto keys=verify(25);
    for (const auto& marker:c.mapping.markers)
        check(std::any_of(keys.begin(),keys.end(),[&](const auto& key){
            return key.timeline==marker.timeline && key.source==marker.source;
        }),"stretch marker not projected");
    c.mapping.markers[1].slope=.75;
    check(verify(25).size()>4,"curved stretch needs interior keys");
    verify(24); verify(Rational(30000,1001));
    c.mapping.loop_range=TimeRange{2,5};
    verify(25);
    c.mapping.loop_range.reset();
    c.mapping.markers.clear(); c.mapping.rate=-1; c.mapping.source_origin=5;
    verify(24);
    c.kind=LayerKind::composition; c.reverse_composition=true;
    c.mapping.rate=1; c.mapping.source_origin=0; c.composition_length=4;
    verify(25);
    c.kind=LayerKind::media; c.reverse_composition=false;
    c.mapping.source_origin=-1;
    rejects([&]{project_time_remap(c,25);},"unrepresentable source time must not be clipped silently");
    rejects([&]{project_time_remap(c,0);},"invalid project frame rate");
}

int main() {
    try {
        rational_and_source_time();
        split_preserves_the_image();
        loop_and_fade_phase_survive_split();
        alpha_crossfade_is_a_single_group();
        effect_identity_survives_edits();
        stretch_and_curves();
        time_maps();
        project_native_time();
        overlap_and_validation_rules();
        std::cout << "core invariants passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "core invariant failed: " << error.what() << '\n';
        return 1;
    }
}

