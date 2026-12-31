// SPDX-License-Identifier: GPL-3.0-or-later
#include "point_effects.hpp"
#include "slang_cpu.hpp"
#include "time_graph.hpp"
#include <iostream>
#include <set>

using namespace reamier;
using namespace reamier::detail;

static float diff(const Pixels &a, const Pixels &b) {
    float d = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        auto check = [&](float x, float y) {
            if (!std::isfinite(x) || !std::isfinite(y))
                throw std::runtime_error("nonfinite channel");
            d = std::max(d, std::abs(x - y));
        };
        check(a[i].x, b[i].x);
        check(a[i].y, b[i].y);
        check(a[i].z, b[i].z);
        check(a[i].w, b[i].w);
    }
    return d;
}
static void transitions() {
    Pixels red(81, Pixel{1, 0, 0, 1}), blue(81, Pixel{0, 0, 1, 1}), out(81);
    for (auto service : {"reamier.directional_slide", "reamier.push", "reamier.color_dip"}) {
        auto sample = [&](double completion, double feather) {
            auto fx = point_fixture::effect(
                service, {{"completion", completion}, {"feather", feather}, {"map_track", 1}});
            auto k = standalone_point(fx, *point_effect(service));
            k.canvas[0] = k.canvas[1] = k.bounds[1] = 9;
            k.formats[3] = 4;
            k.in_space = 2;
            cpu_dispatch(k, out, red, &blue);
            return out[40];
        };
        auto expect = [&](double t, double f, Pixel target) {
            if (diff({sample(t, f)}, {target}) > 1e-5f)
                throw std::runtime_error(std::string(service) + " feather reference");
        };
        for (double f : {0., .5, 1.}) {
            expect(0, f, red[0]);
            expect(1, f, blue[0]);
        }
        if (std::string_view(service) == "reamier.color_dip") {
            expect(.125, 0, {.75, 0, 0, 1});
            expect(.125, 1, {.84375, 0, 0, 1});
            expect(.5, 1, {0, 0, 0, 1});
            expect(.875, 1, {0, 0, .84375, 1});
        } else {
            expect(.01, 1, red[0]);
            expect(.99, 1, blue[0]);
            expect(.5, .25, {.5, 0, .5, 1});
            expect(.25, 0, red[0]);
            expect(.75, 0, blue[0]);
        }
    }
}
using Keys = std::set<std::string>;
static const std::map<std::string, std::array<double, 2>> peaks = {
#include "control_peaks.inc"
};
static int mismatches = 0;
// The second fixture activates mode-dependent controls, including nonzero
// audio bands, a separate matte, an out-of-frame warp and subthreshold alpha.
static void probe(int w, int h, int f, bool alt, Keys &pending) {
    auto source = [&](int t) {
        Pixels a;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int n = (x + 5 * t + w * 100) % w + y * w;
                float alpha = n % 7 == 0 ? (alt ? .11f : 0.f) : (n % 3 == 0 ? 1 : .6f);
                a.push_back({alpha * ((n * 17) % 71) / 61, alpha * ((n * 11) % 83) / 83,
                             alpha * ((n * 13) % 47) / 49, alpha});
            }
        return a;
    };
    auto a = source(f), map = source(f + 3);
    for (auto &s : point_effects) {
        if (int(s.id) > 184)
            continue;
        auto run = [&](Effect fx) {
            Pixels result = a, tmp(a.size()), b = map;
            if (temporal_effect(s.id)) {
                auto scene = point_fixture::source();
                scene.width = w;
                scene.height = h;
                auto &track = scene.tracks[0];
                auto &clip = track.clips[0];
                clip.range = {0, 100};
                clip.effects = {fx};
                auto node = time_input(scene, fx, &clip, &track, "");
                run_time(
                    scene, Time(f, 25), node, fx,
                    [&](Time tick, int i) { (i ? result : b) = source(int((tick * Time(25)).floor())); },
                    [&](const Constants &k, bool) {
                        cpu_dispatch(k, tmp, a, &b, &result);
                        tmp.swap(result);
                    });
            } else
                plan_effects(
                    {fx}, 1, false,
                    [&](Constants k) {
                        k.canvas[0] = w;
                        k.canvas[1] = h;
                        k.bounds[1] = h;
                        k.source_size[0] = f * 40;
                        k.source_size[1] = 25000;
                        k.formats[3] = 4;
                        k.in_space = 2;
                        auto dest = map_track(k) ? &map : &result;
                        if (gradient_track(k)) {
                            auto matte = source(f + 6);
                            bind_gradient(k);
                            cpu_dispatch(k, tmp, result, dest, &matte);
                        } else
                            cpu_dispatch(k, tmp, result, dest);
                        tmp.swap(result);
                    },
                    [](const Effect &) { throw std::runtime_error("unexpected external"); });
            return result;
        };
        auto base = point_fixture::effect(s.service);
        if (alt) {
            int id = int(s.id);
            if (s.id == PointId::cloner)
                base.parameters["mode"] = 1;
            if (id == 2)
                base.parameters["amount"] = 2;
            if (id == 18)
                base.parameters = {{"mode", 1}, {"radius", 1}};
            if (id == 37)
                base.parameters["scale"] = .2;
            if (id == 42)
                base.parameters["angle_deg"] = 39;
            if (id == 61)
                base.parameters["mode"] = 1;
            if (id == 62)
                base.parameters["frequency"] = 1;
            if (id == 66)
                base.parameters["mode"] = 3;
            if (id == 67)
                base.parameters["radius"] = 1.5;
            if (id == 68)
                base.parameters["shape"] = 1;
            if (id == 81)
                base.parameters["shape"] = 2;
            if (id == 84)
                base.parameters["type"] = 1;
            if (id == 99)
                base.parameters["mode"] = 1;
            if (id == 101)
                base.parameters["band_0"] = .7;
            if (id == 102)
                base.parameters = {{"mode", 1}, {"height_px", 9}};
            if (id == 118)
                base.parameters["amount"] = -.7;
            if (id == 134)
                base.parameters["radius"] = 1.7;
            if (id == 138)
                base.parameters = {{"center_x", 0}, {"center_y", 0}};
            if (id == 153)
                base.parameters["map_track"] = 1;
            if (id == 156)
                base.parameters["threshold"] = .85;
            if (id >= 159 && id <= 168)
                base.parameters["completion"] = .74;
        }
        auto d = run(base);
        if (!temporal_effect(s.id)) {
            auto off = base;
            off.enabled = false;
            if (diff(a, run(off)) != 0)
                throw std::runtime_error(std::string(s.service) + " bypass");
        }
        if (diff(d, run(base)) != 0)
            throw std::runtime_error(std::string(s.service) + " unstable");
        for (int j = 0; j < s.count; j++) {
            const auto &p = s.parameters[j];
            auto key = std::string(s.service) + "." + p.key;
            double peak = 0;
            std::array<double,4> edits{p.low, p.high, p.low + .3137 * (p.high - p.low), p.low + .7923 * (p.high - p.low)};
            // Probe the full numeric range with the sparse grid. For the
            // dense radial fixture measure partial and complete revolutions.
            if (alt && s.id == PointId::cloner && j == 1) edits={1,1000,67,133};
            for (double x : edits) {
                if (s.id == PointId::levels && ((std::string_view(p.key) == "input_black" && x >= 1) ||
                                                (std::string_view(p.key) == "input_white" && x <= 0)))
                    continue;
                auto fx = base;
                fx.parameters[p.key] = x;
                // Check host name -> slot routing independently of pixel responsiveness.
                auto args = standalone_point(fx, s);
                const auto expected = float(p.discrete ? std::floor(x + .5) : x);
                float actual = args.scalar(j);
                if (s.id == PointId::cloner && (j==1 || j==4)) {
                    const auto high=args.scalar(j==1 ? 11 : 12);
                    if (double(actual)+65536.*high!=std::floor(x+.5))
                        throw std::runtime_error(key + " lost index precision");
                    actual=float(double(actual)+65536.*high);
                }
                if (s.id == PointId::gradient_ramp && j >= 10) {
                    const int options = int(args.scalar(10));
                    actual = float(j == 10 ? options & 1 : options >> 1);
                }
                if (actual != expected)
                    throw std::runtime_error(key + " wrong control slot");
                peak = std::max(peak, double(diff(d, run(fx))));
            }
            if (peak > 1e-6)
                pending.erase(key);
            // Allow float math variation across compilers. A neutral control
            // must remain neutral even when its active case passes.
            const double reference = peaks.at(key)[alt];
            if (std::abs(peak - reference) > 1e-5 + .005 * reference) {
                std::cerr << key << " fixture " << alt << " expected " << reference
                          << " observed " << peak << '\n';
                ++mismatches;
            }
        }
    }
}
static void hold() {
    auto scene = point_fixture::source();
    auto &track = scene.tracks[0];
    auto &c = track.clips[0];
    c.range = {2, 5};
    c.effects = {point_fixture::effect("reamier.frame_hold", {{"frame", 7}, {"mix", .25}})};
    auto &fx = c.effects.front();
    auto node = time_input(scene, fx, &c, &track, "");
    int requests = 0;
    run_time(
        scene, Time(3), node, fx,
        [&](Time t, int) {
            if (t != Time(57, 25))
                throw std::runtime_error("Hold lost clip offset");
            ++requests;
        },
        [](const Constants &k, bool) {
            if (k.color[1] != .25f)
                throw std::runtime_error("Hold Mix");
        });
    if (requests != 1)
        throw std::runtime_error("Hold request count");
}
int main() {
    hold();
    Keys pending;
    for (auto &s : point_effects)
        if (int(s.id) <= 184)
            for (int j = 0; j < s.count; j++)
                pending.insert(std::string(s.service) + "." + s.parameters[j].key);
    const auto count = pending.size();
    probe(47, 35, 8, false, pending);
    probe(73, 49, 6, true, pending);
    for (auto &k : pending)
        std::cerr << "No observable response: " << k << '\n';
    transitions();
    std::cout << count - pending.size() << "/" << count << " controls changed pixels\n";
    return mismatches || !pending.empty() || count != 935 || peaks.size() != count;
}
