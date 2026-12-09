// This is free and unencumbered software released into the public domain.

#include "reamier/renderer.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace reamier;
using Color = std::array<int, 4>;

namespace {
int checks = 0;
void require(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void pixel(const Frame& frame, int x, int y, Color expected, const std::string& label, int tolerance = 0) {
    const auto offset = (static_cast<std::size_t>(y) * frame.width + x) * 4;
    for (std::size_t channel = 0; channel < 4; ++channel)
        require(std::abs(static_cast<int>(frame.rgba[offset + channel]) - expected[channel]) <= tolerance,
                label + " pixel channel " + std::to_string(channel) + " expected " + std::to_string(expected[channel])
                + " got " + std::to_string(frame.rgba[offset + channel]));
}

void solid(const Frame& frame, Color expected, const std::string& label, int tolerance = 0) {
    for (int y = 0; y < frame.height; ++y)
        for (int x = 0; x < frame.width; ++x) pixel(frame, x, y, expected, label, tolerance);
}

Scene scene_for(const std::filesystem::path& root) {
    Scene scene;
    scene.width = scene.height = 16;
    scene.frame_rate = Rational(25);
    for (const auto* name : {"red", "blue", "white", "half-white", "clear", "sequence", "landscape", "mutable", "broken", "ntsc"}) {
        MediaAsset asset;
        asset.id = name; asset.path = (root / (std::string(name) + ".mkv")).string();
        asset.width = 16; asset.height = std::string(name) == "landscape" ? 8 : 16;
        asset.frame_rate = Rational(25);
        asset.logical_extent = TimeRange{0, std::string(name) == "sequence" ? Time(6, 25) : Time(1)};
        if (std::string(name) == "ntsc") {
            asset.frame_rate = Rational(30000, 1001);
            asset.logical_extent = TimeRange{0, Time(8 * 1001, 30000)};
        }
        scene.media.push_back(asset);
    }
    VideoTrack track;
    track.id = "front";
    scene.tracks.push_back(track);
    return scene;
}

Clip clip(const std::string& id, const std::string& source, Time start = 0, Time end = 1, std::int64_t order = 0) {
    Clip value;
    value.id = id; value.take_id = id + "-take"; value.participant_id = id + "-participant";
    value.source_id = source; value.range = {start, end}; value.stack_order = order;
    return value;
}

Effect effect(const std::string& id, const std::string& service, std::map<std::string, double> parameters) {
    Effect value;
    value.id = id; value.service = service; value.parameters = std::move(parameters);
    return value;
}

void expect_error(Renderer& renderer, const Scene& scene, RenderErrorCode code, const std::string& label) {
    try { renderer.render(scene, 0); }
    catch (const RenderError& error) { require(error.code() == code, label + " wrong error code: " + error.what()); return; }
    throw std::runtime_error(label + " unexpectedly rendered a frame");
}

void time_and_decode_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    solid(renderer.render(scene, 0), {0, 0, 0, 0}, "empty scene");
    auto sequence = clip("sequence-clip", "sequence", 0, Time(6, 25));
    scene.tracks[0].clips = {sequence};
    solid(renderer.render_frame(scene, 0), {255, 0, 0, 255}, "first source frame");
    solid(renderer.render(scene, Time(1, 50)), {255, 0, 0, 255}, "subframe preceding-frame hold");
    solid(renderer.render_frame(scene, 2), {0, 0, 255, 255}, "nonsequential seek");
    solid(renderer.render_frame(scene, 1), {0, 255, 0, 255}, "backward seek");
    scene.frame_rate = Rational(50);
    solid(renderer.render_frame(scene, 1), {255, 0, 0, 255}, "output fps change preserves source rate");
    solid(renderer.render_frame(scene, 2), {0, 255, 0, 255}, "output fps change preserves source time");
    scene.frame_rate = Rational(25);
    solid(renderer.render(scene, Time(6, 25)), {0, 0, 0, 0}, "half-open clip end");
    scene.tracks[0].clips[0].mapping.source_origin = Time(1, 25);
    scene.tracks[0].clips[0].mapping.rate = Rational(2);
    solid(renderer.render(scene, Time(1, 25)), {255, 255, 0, 255}, "source offset and speed");
    scene.tracks[0].clips[0].mapping.source_origin = Time(5, 25);
    scene.tracks[0].clips[0].mapping.rate = Rational(-1);
    solid(renderer.render(scene, Time(1, 25)), {255, 0, 255, 255}, "reverse constant mapping");
    scene.tracks[0].clips[0].mapping.source_origin = Time(0);
    scene.tracks[0].clips[0].mapping.rate = Rational(1);
    scene.tracks[0].clips[0].mapping.loop_range = TimeRange{0, Time(6, 25)};
    scene.tracks[0].clips[0].range.end = Time(1);
    solid(renderer.render(scene, Time(7, 25)), {0, 255, 0, 255}, "loop uses original source interval");
    scene.tracks[0].clips[0].mapping.loop_range.reset();
    auto& asset = scene.media[5];
    asset.normalization_start = Time(2);
    asset.logical_extent = TimeRange{Time(2), Time(2) + Time(6, 25)};
    scene.tracks[0].clips[0].mapping.source_origin = Time(2) + Time(1, 25);
    scene.tracks[0].clips[0].mapping.rate = Rational(1);
    solid(renderer.render(scene, 0), {0, 255, 0, 255}, "normalization offset");
    asset.logical_extent = TimeRange{Time(2), Time(2) + Time(1, 10)};
    solid(renderer.render(scene, Time(3, 50)), {0, 0, 0, 0}, "CFR padding excluded at logical end");
    auto ntsc = scene_for(root);
    ntsc.frame_rate = Rational(30000, 1001);
    ntsc.tracks[0].clips = {clip("ntsc-clip", "ntsc")};
    const std::array<Color, 8> colors{{{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255},
        {255, 255, 0, 255}, {255, 0, 255, 255}, {0, 255, 255, 255}, {255, 0, 0, 255}, {0, 255, 0, 255}}};
    for (std::size_t index = 0; index < colors.size(); ++index)
        solid(renderer.render_frame(ntsc, static_cast<std::int64_t>(index)), colors[index], "exact NTSC frame index");
    ntsc.frame_rate = Rational(60000, 1001);
    solid(renderer.render_frame(ntsc, 4), {0, 0, 255, 255}, "exact fractional mixed output frame rate");
}

void composition_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    auto red = clip("red-clip", "red", 0, 1, 1);
    auto blue = clip("blue-clip", "blue", 0, 1, 2);
    blue.opacity = 0.5;
    scene.tracks[0].clips = {blue, red};
    solid(renderer.render(scene, 0), {128, 0, 128, 255}, "stack order and source-over");
    std::reverse(scene.tracks[0].clips.begin(), scene.tracks[0].clips.end());
    solid(renderer.render(scene, 0), {128, 0, 128, 255}, "stable stack order independent of container order");
    auto white_a = clip("white-a", "white", 0, Time(4, 25), 1);
    auto white_b = clip("white-b", "white", Time(2, 25), Time(6, 25), 2);
    scene.tracks[0].clips = {white_a, white_b};
    reconcile_automatic_dissolves(scene.tracks[0]);
    require(scene.tracks[0].dissolves.size() == 1, "ordinary overlap creates dissolve");
    solid(renderer.render(scene, Time(3, 25)), {255, 255, 255, 255}, "white dissolve does not create alpha hole");
    scene.tracks[0].clips[0].source_id = "half-white";
    scene.tracks[0].clips[1].source_id = "blue";
    solid(renderer.render(scene, Time(3, 25)), {64, 64, 192, 192}, "premultiplied alpha dissolve");
    VideoTrack background;
    background.id = "background";
    background.clips = {red};
    scene.tracks.push_back(background);
    solid(renderer.render(scene, Time(3, 25)), {128, 64, 192, 255}, "dissolve composed once over background");
    scene.tracks[0].clips.push_back(clip("transparent-third", "clear", 0, 1, 99));
    solid(renderer.render(scene, Time(3, 25)), {128, 64, 192, 255}, "transparent third preserves existing dissolve");
    auto split_scene = scene;
    const auto split = split_clip(scene.tracks[0].clips[0], Time(1, 10), {"right", "right-take", {}});
    split_scene.tracks[0].clips[0] = split.left;
    split_scene.tracks[0].clips.push_back(split.right);
    for (const auto time : {Time(2, 25), Time(1, 10), Time(3, 25), Time(7, 50), Time(4, 25)})
        require(renderer.render(split_scene, time).rgba == renderer.render(scene, time).rgba,
                "pure split keeps rendered transition phase");
    scene.tracks[0].enabled = false;
    solid(renderer.render(scene, 0), {255, 0, 0, 255}, "disabled front track");
    scene.tracks[0].enabled = true;
    scene.tracks[1].solo = true;
    solid(renderer.render(scene, Time(3, 25)), {255, 0, 0, 255}, "Video solo controls Video layers");
}

void effect_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    auto red = clip("red", "red");
    red.effects = {effect("brightness", "reamier.brightness", {{"gain", 0.5}}),
                   effect("opacity", "reamier.opacity", {{"value", 0.5}})};
    scene.tracks[0].clips = {red};
    solid(renderer.render(scene, 0), {64, 0, 0, 128}, "brightness preserves alpha and opacity premultiplies once");
    scene.tracks[0].clips[0].effects = {effect("move", "reamier.transform", {{"translate_x", 1}})};
    const auto moved = renderer.render(scene, 0);
    pixel(moved, 0, 8, {0, 0, 0, 0}, "translation gap");
    pixel(moved, 1, 8, {255, 0, 0, 255}, "translation source");
    scene.tracks[0].clips[0].effects.clear();
    scene.tracks[0].clips[0].fade_in = TimeRange{0, Time(1, 5)};
    solid(renderer.render(scene, Time(1, 10)), {128, 0, 0, 128}, "explicit fade phase");
    auto fade_split = split_clip(scene.tracks[0].clips[0], Time(1, 10), {"fade-right", "fade-right-take", {}});
    scene.tracks[0].clips = {fade_split.left, fade_split.right};
    solid(renderer.render(scene, Time(3, 20)), {191, 0, 0, 191}, "split inherits fade phase");
    scene.tracks[0].clips = {red};
    scene.tracks[0].clips[0].effects.clear();
    scene.tracks[0].clips[0].source_id = "landscape";
    auto fit = renderer.render(scene, 0);
    pixel(fit, 8, 3, {0, 0, 0, 0}, "contain upper gap");
    pixel(fit, 8, 4, {255, 0, 0, 255}, "contain picture starts");
    pixel(fit, 8, 11, {255, 0, 0, 255}, "contain picture ends");
    pixel(fit, 8, 12, {0, 0, 0, 0}, "contain lower gap");
    scene.tracks[0].clips[0].fit = FitMode::cover;
    solid(renderer.render(scene, 0), {255, 0, 0, 255}, "cover has no gap");
    scene.tracks[0].effects = {effect("bad", "unknown.service", {})};
    expect_error(renderer, scene, RenderErrorCode::unsupported_effect, "unknown enabled service");
    scene.tracks[0].effects[0].enabled = false;
    solid(renderer.render(scene, 0), {255, 0, 0, 255}, "disabled unknown service");
}

void lifetime_and_failure_tests(Renderer& renderer, const std::filesystem::path& root) {
    auto scene = scene_for(root);
    scene.tracks[0].clips = {clip("red", "red")};
    const auto owned = renderer.render(scene, 0);
    renderer.clear_cache();
    solid(owned, {255, 0, 0, 255}, "owned image remains valid after MLT frame and decoder destruction");
    scene.media[0].state = MediaState::preparing;
    expect_error(renderer, scene, RenderErrorCode::media_not_ready, "preparing media cannot export stale frame");
    scene.tracks[0].clips[0].mapping.source_origin = Time(-2);
    expect_error(renderer, scene, RenderErrorCode::media_not_ready, "unknown preparation origin cannot become a transparent fallback");
    scene.tracks[0].clips[0].mapping.source_origin = Time(0);
    scene.media[0].state = MediaState::ready;
    scene.media[0].path = (root / "not-present.mkv").string();
    expect_error(renderer, scene, RenderErrorCode::missing_media, "missing media cannot export stale frame");
    scene.tracks[0].clips[0].source_id = "broken";
    expect_error(renderer, scene, RenderErrorCode::decode_failed, "broken media cannot export test card");
    scene.tracks[0].clips[0].source_id = "blue";
    scene.media[1].frame_rate = Rational(30);
    expect_error(renderer, scene, RenderErrorCode::decode_failed, "wrong declared source fps cannot reinterpret time");
    scene.media[1].frame_rate = Rational(25);
    scene.tracks[0].clips[0].source_id = "mutable";
    solid(renderer.render(scene, 0), {255, 0, 0, 255}, "mutable fixture before modification");
    { std::ofstream changed(root / "mutable.mkv", std::ios::app | std::ios::binary); changed << "changed"; }
    expect_error(renderer, scene, RenderErrorCode::media_changed, "changed asset cannot reuse cached decoder");
    auto second_scene = scene_for(root);
    second_scene.tracks[0].clips = {clip("blue", "blue")};
    Renderer second;
    auto concurrent = std::async(std::launch::async, [&second, second_scene] { return second.render(second_scene, 0); });
    // Use separate snapshots: render never retains the caller's mutable scene.
    auto first_scene = scene_for(root);
    first_scene.tracks[0].clips = {clip("white", "white")};
    solid(renderer.render(first_scene, 0), {255, 255, 255, 255}, "first serialized renderer");
    const auto concurrent_result = concurrent.get();
    solid(concurrent_result, {0, 0, 255, 255}, "second serialized renderer produced the correct owned image");
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Fixture directory argument is required");
        const std::filesystem::path root(argv[1]);
        Renderer renderer;
        time_and_decode_tests(renderer, root);
        composition_tests(renderer, root);
        effect_tests(renderer, root);
        lifetime_and_failure_tests(renderer, root);
        std::cout << "Renderer pixel/lifetime checks passed: " << checks << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Renderer test failed: " << error.what() << '\n';
        return 1;
    }
}
