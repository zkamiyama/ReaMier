// SPDX-License-Identifier: Unlicense
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define REAPERAPI_IMPLEMENT
#include "host_api.hpp"
#include "project_audit.hpp"
#include "reamier/bridge_api.h"

#include <cstdio>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

struct Fx {
    std::string id;
    bool container = false;
    std::vector<int> children;
    bool enabled = true;
    bool offline = false;
    int parallel = 0;
    double wet = 1;
    double delta = 0;
    bool automation = false;
};
class TrackEnvelope {};
class MediaItem_Take { public: std::vector<int> chain; std::map<int, Fx> fx; };
class MediaItem { public: std::vector<MediaItem_Take*> takes; };
class MediaTrack {
public:
    std::string name = "fixture";
    std::string kind;
    MediaTrack* parent = nullptr;
    int chain_count = 0;
    int input_count = 0;
    double enabled = 1;
    std::map<int, Fx> fx;
    std::vector<MediaItem*> items;
};
class ReaProject { public: MediaTrack master; std::vector<MediaTrack*> tracks; };

namespace {
using reamier::host::audit_project;
int writes = 0;

void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F function, const char* message) {
    try { function(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error(message);
}
bool named(Fx& fx, const char* key, char* output, int capacity) {
    std::string value;
    const std::string parameter = key;
    if (parameter == "fx_ident") value = fx.id;
    else if (parameter == "parallel") value = std::to_string(fx.parallel);
    else if (parameter == "container_count" && fx.container) value = std::to_string(fx.children.size());
    else if (parameter.find("container_item.") == 0 && fx.container)
        value = std::to_string(fx.children.at(static_cast<std::size_t>(std::stoi(parameter.substr(15)))));
    else return false;
    std::snprintf(output, static_cast<std::size_t>(capacity), "%s", value.c_str());
    return true;
}
void install_api() {
    GetMasterTrack = [](ReaProject* project) { return &project->master; };
    CountTracks = [](ReaProject* project) { return static_cast<int>(project->tracks.size()); };
    GetTrack = [](ReaProject* project, int i) { return project->tracks.at(static_cast<std::size_t>(i)); };
    GetParentTrack = [](MediaTrack* track) { return track->parent; };
    GetSetMediaTrackInfo = [](MediaTrack* track, const char* key, void* value) -> void* {
        if (value) { ++writes; return nullptr; }
        return const_cast<char*>(std::strcmp(key, "P_NAME") == 0 ? track->name.c_str() : track->kind.c_str());
    };
    GetMediaTrackInfo_Value = [](MediaTrack* track, const char*) { return track->enabled; };
    TrackFX_GetCount = [](MediaTrack* track) { return track->chain_count; };
    TrackFX_GetRecCount = [](MediaTrack* track) { return track->input_count; };
    TrackFX_GetNamedConfigParm = [](MediaTrack* track, int index, const char* key, char* value, int capacity) {
        return named(track->fx.at(index), key, value, capacity);
    };
    TrackFX_GetEnabled = [](MediaTrack* track, int index) { return track->fx.at(index).enabled; };
    TrackFX_GetOffline = [](MediaTrack* track, int index) { return track->fx.at(index).offline; };
    TrackFX_GetParamFromIdent = [](MediaTrack*, int, const char* id) {
        return std::strcmp(id, ":wet") == 0 ? 0 : std::strcmp(id, ":delta") == 0 ? 1 : 2;
    };
    TrackFX_GetParam = [](MediaTrack* track, int fx, int parameter, double* minimum, double* maximum) {
        *minimum = 0; *maximum = 1;
        return parameter == 0 ? track->fx.at(fx).wet : parameter == 1 ? track->fx.at(fx).delta : 0;
    };
    GetFXEnvelope = [](MediaTrack* track, int fx, int, bool create) -> TrackEnvelope* {
        if (create) ++writes;
        static TrackEnvelope envelope;
        return track->fx.at(fx).automation ? &envelope : nullptr;
    };
    GetSetEnvelopeInfo_String = [](TrackEnvelope*, const char*, char* value, bool set) {
        if (set) ++writes;
        std::strcpy(value, "1"); return true;
    };
    CountTrackMediaItems = [](MediaTrack* track) { return static_cast<int>(track->items.size()); };
    GetTrackMediaItem = [](MediaTrack* track, int index) { return track->items.at(static_cast<std::size_t>(index)); };
    CountTakes = [](MediaItem* item) { return static_cast<int>(item->takes.size()); };
    GetTake = [](MediaItem* item, int index) { return item->takes.at(static_cast<std::size_t>(index)); };
    TakeFX_GetCount = [](MediaItem_Take* take) { return static_cast<int>(take->chain.size()); };
    TakeFX_GetNamedConfigParm = [](MediaItem_Take* take, int index, const char* key, char* value, int capacity) {
        return named(take->fx.at(index), key, value, capacity);
    };
}

void bridge_placement() {
    ReaProject project;
    MediaTrack video; video.kind = "video"; project.tracks = {&video};
    audit_project(&project, true); // Preparation has not inserted the bridge yet.
    project.master.chain_count = 1;
    project.master.fx[0].id = REAMIER_PLUGIN_VIDEO;
    audit_project(&project, true);
    project.master.chain_count = 2; project.master.fx[1].id = REAMIER_PLUGIN_VIDEO;
    rejects([&] { audit_project(&project); }, "duplicate Master bridge was accepted");
    project.master.chain_count = 1;
    video.chain_count = 1; video.fx[0].id = REAMIER_PLUGIN_VIDEO;
    rejects([&] { audit_project(&project); }, "ordinary Track bridge was accepted");
    video.chain_count = 0; video.input_count = 1; video.fx[0x1000000].id = REAMIER_PLUGIN_VIDEO;
    rejects([&] { audit_project(&project); }, "Track Input bridge was accepted");
    video.input_count = 0;
    project.master.input_count = 1; project.master.fx[0x1000000].id = REAMIER_PLUGIN_VIDEO;
    rejects([&] { audit_project(&project); }, "Master monitoring bridge was accepted");
    project.master.input_count = 0;
    MediaItem item; MediaItem_Take take; video.items = {&item}; item.takes = {&take};
    take.chain = {0}; take.fx[0].id = REAMIER_PLUGIN_VIDEO;
    rejects([&] { audit_project(&project); }, "Take bridge was accepted");
    video.items.clear();
    project.master.fx[0] = Fx{"Container", true, {0x2000001}};
    project.master.fx[0x2000001].id = REAMIER_PLUGIN_VIDEO;
    rejects([&] { audit_project(&project); }, "nested Master bridge was accepted");
}

void containers_and_folders() {
    ReaProject project;
    MediaTrack video, child; video.kind = "video"; child.kind = "video";
    child.parent = &video; project.tracks = {&video, &child};
    audit_project(&project);
    child.kind = "sound";
    child.name = std::string(20000, 's');
    rejects([&] { audit_project(&project); }, "Sound inside Video folder was accepted");
    child.name = "fixture";
    MediaTrack middle; middle.kind = "video"; middle.parent = &video; child.parent = &middle;
    project.tracks = {&video, &middle, &child};
    rejects([&] { audit_project(&project); }, "Sound inside a nested Video folder was accepted");
    child.parent = nullptr;
    video.chain_count = 1; video.fx[0] = Fx{"Container", true, {0x2000001}};
    video.fx[0x2000001].id = "ordinary-native-audio-fx";
    audit_project(&project); // Ordinary audio FX containers may be parked.
    video.fx[0x2000001].id = REAMIER_PLUGIN_OPACITY;
    rejects([&] { audit_project(&project); }, "nested ReaMier Track parameter was silently ignored");
    video.fx[0x2000001].id = "ReaMier/exposure_v1.jsfx";
    rejects([&] { audit_project(&project); }, "nested standalone point effect was silently ignored");
    video.fx[0].id = "ReaMier/levels_v1.jsfx";
    video.fx[0].container = false;
    audit_project(&project);
    video.chain_count = 0;
    MediaItem item; MediaItem_Take take; video.items = {&item}; item.takes = {&take};
    take.chain = {0}; take.fx[0] = Fx{"Container", true, {0x2000001}};
    take.fx[0x2000001].id = REAMIER_PLUGIN_TRANSFORM;
    rejects([&] { audit_project(&project); }, "nested ReaMier Take parameter was silently ignored");
    take.fx[0] = Fx{}; take.fx[0].id = REAMIER_PLUGIN_BRIGHTNESS;
    audit_project(&project);
    video.input_count = 1; video.fx[0x1000000].id = REAMIER_PLUGIN_OPACITY;
    rejects([&] { audit_project(&project); }, "Input FX ReaMier parameter was silently ignored");
}

void preview_and_render() {
    ReaProject project;
    project.master.chain_count = 1; project.master.fx[0].id = REAMIER_PLUGIN_VIDEO;
    auto& bridge = project.master.fx[0];
    bridge.enabled = false;
    audit_project(&project);
    rejects([&] { audit_project(&project, true); }, "bypassed bridge was accepted for render");
    bridge.enabled = true; bridge.offline = true;
    audit_project(&project);
    rejects([&] { audit_project(&project, true); }, "offline bridge was accepted for render");
    bridge.offline = false; project.master.enabled = 0;
    rejects([&] { audit_project(&project, true); }, "bypassed Master chain was accepted for render");
    project.master.enabled = 1; bridge.wet = .5;
    rejects([&] { audit_project(&project, true); }, "partially wet bridge was accepted for render");
    bridge.wet = 1; bridge.parallel = 1;
    rejects([&] { audit_project(&project, true); }, "parallel bridge was accepted for render");
    bridge.parallel = 0; bridge.automation = true;
    rejects([&] { audit_project(&project, true); }, "automated bridge was accepted for render");
    bridge.automation = false; project.master.chain_count = 2; project.master.fx[1].id = "native-video-fx";
    rejects([&] { audit_project(&project, true); }, "non-final bridge was accepted for render");
    project.master.chain_count = 1;
    audit_project(&project, true);
}

} // namespace

int main() {
    try {
        install_api(); bridge_placement(); containers_and_folders(); preview_and_render();
        check(writes == 0, "project audit modified the host");
        std::cout << "Project audit placement, container, folder and render-state checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
