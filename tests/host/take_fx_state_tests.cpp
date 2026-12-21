#ifndef NOMINMAX
#define NOMINMAX
#endif
#define REAPERAPI_IMPLEMENT
#include "host_api.hpp"
#include "take_fx_state.hpp"
#include "reamier/bridge_api.h"

#include <algorithm>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

struct Point { double time; double value; int shape; double tension; bool selected; };
class TrackEnvelope { public: std::string id; std::vector<Point> points; };
struct MockEffect {
    GUID guid{};
    std::string identifier = REAMIER_PLUGIN_CONTROL;
    double static_value = .37;
    std::map<int, TrackEnvelope> envelopes;
};
class MediaItem_Take { public: std::string id; std::vector<MockEffect> fx; };
class MediaItem { public: MediaItem_Take take; std::string state; };

namespace {
using namespace reamier;
using namespace reamier::host;
unsigned next_guid = 10;
int state_writes = 0;
int copied_effects = 0;
bool fail_restore = false;
int restore_calls = 0;
std::string relative_edges = "8";

void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F function, const char* message) {
    try { function(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
std::string chunk(const TrackEnvelope& envelope) {
    std::ostringstream stream;
    stream << "<PARMENV 0 0 1 .5\nEGUID " << envelope.id << "\nACT 1\nVIS 0\n" << std::setprecision(9);
    for (const auto& point : envelope.points)
        stream << "PT " << point.time << ' ' << point.value << ' ' << point.shape << ' ' << point.tension << ' ' << point.selected << '\n';
    return stream.str() + ">\n";
}
void install_mock_api() {
    GetSetMediaItemInfo = [](MediaItem* item, const char*, void* value) -> void* {
        if (value) { item->state = static_cast<const char*>(value); ++state_writes; }
        return const_cast<char*>(item->state.c_str());
    };
    GetActiveTake = [](MediaItem* item) { return &item->take; };
    GetSetMediaItemTakeInfo_String = [](MediaItem_Take* take, const char*, char* value, bool) {
        std::strcpy(value, take->id.c_str()); return true;
    };
    guidToString = [](const GUID* guid, char* text) { std::snprintf(text, 64, "{fx-%u}", static_cast<unsigned>(guid->Data1)); };
    TakeFX_GetCount = [](MediaItem_Take* take) { return static_cast<int>(take->fx.size()); };
    TakeFX_GetFXGUID = [](MediaItem_Take* take, int index) -> GUID* { return &take->fx.at(static_cast<std::size_t>(index)).guid; };
    TakeFX_GetNamedConfigParm = [](MediaItem_Take* take, int index, const char*, char* output, int capacity) {
        std::snprintf(output, static_cast<std::size_t>(capacity), "%s", take->fx.at(static_cast<std::size_t>(index)).identifier.c_str());
        return true;
    };
    TakeFX_GetNumParams = [](MediaItem_Take*, int) { return 1; };
    TakeFX_GetEnvelope = [](MediaItem_Take* take, int index, int parameter, bool create) -> TrackEnvelope* {
        auto& envelopes = take->fx.at(static_cast<std::size_t>(index)).envelopes;
        auto found = envelopes.find(parameter);
        if (found != envelopes.end()) return &found->second;
        if (!create) return nullptr;
        return &envelopes.emplace(parameter, TrackEnvelope{"{new-env-" + std::to_string(next_guid++) + "}", {}}).first->second;
    };
    get_config_var_string = [](const char*, char* output, int capacity) {
        std::snprintf(output, static_cast<std::size_t>(capacity), "%s", relative_edges.c_str()); return true;
    };
    CountAutomationItems = [](TrackEnvelope*) { return 0; };
    CountEnvelopePoints = [](TrackEnvelope* envelope) { return static_cast<int>(envelope->points.size()); };
    GetEnvelopePoint = [](TrackEnvelope* envelope, int index, double* time, double* value, int* shape, double* tension, bool* selected) {
        const auto& point = envelope->points.at(static_cast<std::size_t>(index));
        *time = point.time; *value = point.value; *shape = point.shape; *tension = point.tension; *selected = point.selected;
        return true;
    };
    SetEnvelopePoint = [](TrackEnvelope* envelope, int index, double* time, double* value, int* shape, double* tension, bool* selected, bool*) {
        auto& point = envelope->points.at(static_cast<std::size_t>(index));
        point = {*time, *value, *shape, *tension, *selected}; return true;
    };
    Envelope_SortPoints = [](TrackEnvelope* envelope) {
        std::stable_sort(envelope->points.begin(), envelope->points.end(), [](const Point& a, const Point& b) { return a.time < b.time; });
        return true;
    };
    GetEnvelopeStateChunk = [](TrackEnvelope* envelope, char* output, int capacity, bool) {
        const auto value = chunk(*envelope);
        if (value.size() + 1 >= static_cast<std::size_t>(capacity)) return false;
        std::strcpy(output, value.c_str()); return true;
    };
    GetSetEnvelopeInfo_String = [](TrackEnvelope* envelope, const char*, char* output, bool) {
        std::strcpy(output, envelope->id.c_str()); return true;
    };
    SetEnvelopeStateChunk = [](TrackEnvelope* envelope, const char* text, bool) {
        ++restore_calls;
        if (fail_restore && restore_calls == 2) { fail_restore = false; return false; }
        std::istringstream input(text);
        std::string line;
        envelope->points.clear();
        while (std::getline(input, line)) {
            if (line.rfind("EGUID ", 0) == 0) envelope->id = line.substr(6);
            if (line.rfind("PT ", 0) == 0) {
                Point point{};
                std::istringstream fields(line.substr(3));
                fields >> point.time >> point.value >> point.shape >> point.tension >> point.selected;
                if (!fields) return false;
                envelope->points.push_back(point);
            }
        }
        return true;
    };
    TakeFX_CopyToTake = [](MediaItem_Take* parent, int source, MediaItem_Take* child, int index, bool) {
        auto effect = parent->fx.at(static_cast<std::size_t>(source));
        effect.guid.Data1 = next_guid++;
        for (auto& entry : effect.envelopes) entry.second.id = "{new-env-" + std::to_string(next_guid++) + "}";
        child->fx.insert(child->fx.begin() + index, std::move(effect));
        ++copied_effects;
    };
    TakeFX_Delete = [](MediaItem_Take* take, int index) {
        take->fx.erase(take->fx.begin() + index); return true;
    };
}
struct Scenario {
    MediaItem parent;
    MediaItem child;
    std::string before;
    std::vector<Point> original_points;
    std::map<std::string, MediaItem*> items() { return {{"parent", &parent}, {"child", &child}}; }
    std::vector<SplitInheritance> proof() { return {{"parent", "take-parent", "child", "take-child", Time{1, 2}}}; }
    Scenario() {
        parent.take.id = "take-parent"; child.take.id = "take-child";
        MockEffect effect;
        effect.guid.Data1 = next_guid++;
        original_points = {{0, .123456789012345, 5, .653456789012345, true},
                           {.8, .923456789012345, 3, -.23, false}, {2, .3, 0, 0, false}};
        effect.envelopes.emplace(0, TrackEnvelope{"{original-envelope}", original_points});
        parent.take.fx.push_back(std::move(effect));
        remember_take_fx({{"parent", &parent}});
        before = parent.state;
        child.state = before; // Native Split copies this pre-edit item attribute.
        parent.take.fx[0].envelopes[0].points = {{0, original_points[0].value, 5, original_points[0].tension, true},
                                               {.5, .4, 0, 0, false}};
    }
};

void full_curve_restore_and_intentional_deletion() {
    Scenario scenario;
    SplitControls copied;
    check(repair_split_take_fx(scenario.proof(), scenario.items(),&copied), "proved split was not repaired");
    auto key=[](const MockEffect& fx){return "{fx-"+std::to_string(fx.guid.Data1)+"}";};
    check(copied.at("take-child").at(key(scenario.parent.take.fx.at(0)))==key(scenario.child.take.fx.at(0)),
          "copied control was not mapped to the child GUID");
    check(scenario.child.take.fx.size() == 1 && scenario.child.take.fx[0].static_value == .37,
          "static native effect settings were lost");
    const auto& envelope = scenario.child.take.fx[0].envelopes[0];
    check(envelope.id != "{original-envelope}" && envelope.points.size() == scenario.original_points.size(),
          "restored envelope lost points or reused the parent's identity");
    for (std::size_t i = 0; i < envelope.points.size(); ++i) {
        const auto& actual = envelope.points[i]; const auto& expected = scenario.original_points[i];
        check(actual.time == expected.time - .5 && actual.value == expected.value && actual.shape == expected.shape &&
              actual.tension == expected.tension && actual.selected == expected.selected,
              "native curve precision, shape, tension or negative-time phase changed");
    }
    check(!repair_split_take_fx({}, scenario.items()), "an existing child chain was overwritten without new split evidence");
    check(scenario.parent.take.fx[0].envelopes[0].points.size() == scenario.original_points.size(),
          "the surviving left Bezier curve retained its truncated geometry");
    remember_take_fx(scenario.items());
    const auto writes = state_writes;
    remember_take_fx(scenario.items());
    check(state_writes == writes, "unchanged capture wrote native state again");
    scenario.child.take.fx.clear(); // A later intentional deletion has no new-child proof.
    check(!repair_split_take_fx({}, scenario.items()) && scenario.child.take.fx.empty(), "deleted native effect was resurrected");
    clear_take_fx_state(&scenario.child);
    check(scenario.child.state.empty(), "fresh Sound-to-Video conversion retained old effect inheritance");
}
void conservative_guards_and_rollback() {
    Scenario scenario;
    relative_edges = "0";
    repair_split_take_fx(scenario.proof(), scenario.items());
    check(scenario.child.take.fx.empty(),
          "copy-enabled preference was treated as accidental FX loss");
    relative_edges = "unknown";
    repair_split_take_fx(scenario.proof(), scenario.items());
    check(scenario.child.take.fx.empty(), "unknown preference enabled speculative recovery");
    relative_edges = "8";
    scenario.child.state.clear();
    rejects([&] { repair_split_take_fx(scenario.proof(), scenario.items()); }, "missing pre-edit state was guessed");
    check(scenario.child.take.fx.empty(), "missing pre-edit state caused partial mutation");
    scenario.child.state = "{corrupt";
    rejects([&] { remember_take_fx(scenario.items()); }, "corrupt native state was silently replaced");
    check(scenario.child.state == "{corrupt", "corrupt native state was overwritten on failure");
    scenario.child.state = scenario.before;
    fail_restore = true;
    restore_calls = 0;
    const auto parent_before_failure = chunk(scenario.parent.take.fx[0].envelopes[0]);
    const auto copies = copied_effects;
    rejects([&] { repair_split_take_fx(scenario.proof(), scenario.items()); }, "native envelope failure was ignored");
    fail_restore = false;
    check(copied_effects == copies + 1 && scenario.child.take.fx.empty(), "failed native repair did not roll back its copied FX");
    check(chunk(scenario.parent.take.fx[0].envelopes[0]) == parent_before_failure,
          "failed native repair did not roll back the existing parent curve");
    scenario.parent.take.fx.clear();
    check(!repair_split_take_fx(scenario.proof(), scenario.items()), "a deleted parent FX was resurrected from stale saved state");
}
void native_copied_curve_phase() {
    Scenario scenario;
    relative_edges = "0";
    scenario.child.take.fx.push_back(scenario.parent.take.fx[0]); // Native Split reuses FX GUID.
    scenario.child.take.fx[0].static_value = .88;
    auto& envelope = scenario.child.take.fx[0].envelopes[0];
    envelope.id = "{native-child-envelope}";
    envelope.points = {{0, .4, 5, .65, false}, {1.5, .3, 0, 0, false}};
    const auto copied_before = copied_effects;
    check(repair_split_take_fx(scenario.proof(), scenario.items()), "native-copied curve phase was not restored");
    check(copied_effects == copied_before && scenario.child.take.fx.size() == 1 &&
          scenario.child.take.fx[0].static_value == .88 && envelope.id == "{native-child-envelope}",
          "repair replaced native-copied FX or changed static settings/identity");
    check(envelope.points.size() == scenario.original_points.size() && envelope.points[0].time == -.5 &&
          envelope.points[0].value == scenario.original_points[0].value,
          "native-copied Bezier phase did not preserve its full original curve");
    relative_edges = "8";
}
void static_effect_inheritance() {
    Scenario scenario;
    scenario.parent.take.fx[0].envelopes.clear();
    remember_take_fx({{"parent", &scenario.parent}});
    scenario.child.state = scenario.parent.state;
    check(repair_split_take_fx(scenario.proof(), scenario.items()) && scenario.child.take.fx.size() == 1 &&
          scenario.child.take.fx[0].envelopes.empty() && scenario.child.take.fx[0].static_value == .37,
          "a static native effect was not inherited independently of automation");
}
} // namespace

int main() {
    try {
        install_mock_api();
        full_curve_restore_and_intentional_deletion();
        conservative_guards_and_rollback();
        native_copied_curve_phase();
        static_effect_inheritance();
        std::cout << "Take FX inheritance invariants passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
