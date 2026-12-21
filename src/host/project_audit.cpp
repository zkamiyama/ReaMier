// SPDX-License-Identifier: Unlicense
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "project_audit.hpp"
#include "host_api.hpp"
#include "reamier/bridge_api.h"
#include "reamier/point_registry.hpp"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <set>
#include <stdexcept>
#include <string>

namespace reamier::host {
namespace {

bool is_video(MediaTrack* track) {
    const auto* value = static_cast<const char*>(GetSetMediaTrackInfo(track, "P_EXT:ReaMier.kind", nullptr));
    return value && std::strcmp(value, "video") == 0;
}

std::string track_name(MediaTrack* track) {
    const auto* name = static_cast<const char*>(GetSetMediaTrackInfo(track, "P_NAME", nullptr));
    return name && *name ? "track '" + std::string(name) + "'" : "an unnamed track";
}

bool parameter_fx(const std::string& id) {
    return id == "ReaMier/video_control_v1.jsfx" || point_plugin(id) || id == REAMIER_PLUGIN_OPACITY || id == REAMIER_PLUGIN_TRANSFORM ||
           id == REAMIER_PLUGIN_BRIGHTNESS || id == REAMIER_PLUGIN_TIME_REMAP;
}

int nonnegative_integer(const char* text) {
    char* end = nullptr;
    errno = 0;
    const long value = std::strtol(text, &end, 10);
    if (errno || end == text || *end || value < 0 || value > INT_MAX)
        throw std::runtime_error("REAPER returned an invalid FX Container address");
    return static_cast<int>(value);
}

struct FxOwner {
    MediaTrack* track;
    MediaItem_Take* take;
    bool master;
    bool video;
    std::string label;
    bool named(int fx, const char* key, char* value, int capacity) const {
        return take ? TakeFX_GetNamedConfigParm(take, fx, key, value, capacity)
                    : TrackFX_GetNamedConfigParm(track, fx, key, value, capacity);
    }
};

struct Audit {
    int master_bridge = -1;
    std::size_t visited = 0;

    void visit(const FxOwner& owner, int fx, bool input, unsigned depth,
               std::set<int>& addresses) {
        if (depth > 64 || ++visited > 100000 || !addresses.insert(fx).second)
            throw std::runtime_error("FX Container hierarchy is invalid or exceeds the supported audit limit");
        char value[2048]{};
        owner.named(fx, "fx_ident", value, sizeof(value));
        const std::string identifier = value;
        if (identifier == REAMIER_PLUGIN_VIDEO) {
            if (!owner.master || owner.take || input || depth != 0)
                throw std::runtime_error("ReaMier Video Bridge must be directly in the Master FX chain; remove the misplaced bridge from " + owner.label);
            if (master_bridge >= 0)
                throw std::runtime_error("The Master FX chain contains more than one ReaMier Video Bridge; keep exactly one");
            master_bridge = fx;
        }
        if (owner.video && parameter_fx(identifier) && (depth != 0 || input))
            throw std::runtime_error("ReaMier video effects inside FX Containers or Input FX are unsupported; move the effect directly into the Video track or take FX chain on " + owner.label);

        if (!owner.named(fx, "container_count", value, sizeof(value))) return;
        const int count = nonnegative_integer(value);
        if (count > 100000)
            throw std::runtime_error("FX Container exceeds the supported audit limit");
        for (int child = 0; child < count; ++child) {
            const auto key = "container_item." + std::to_string(child);
            if (!owner.named(fx, key.c_str(), value, sizeof(value)))
                throw std::runtime_error("REAPER could not enumerate an FX Container on " + owner.label);
            visit(owner, nonnegative_integer(value), input, depth + 1, addresses);
        }
    }

    void track(MediaTrack* track, bool master) {
        const FxOwner owner{track, nullptr, master, !master && is_video(track),
                            master ? "Master" : track_name(track)};
        std::set<int> addresses;
        for (int i = 0; i < TrackFX_GetCount(track); ++i) visit(owner, i, false, 0, addresses);
        for (int i = 0; i < TrackFX_GetRecCount(track); ++i) visit(owner, 0x1000000 + i, true, 0, addresses);
        if (master) return;
        for (int i = 0; i < CountTrackMediaItems(track); ++i) {
            auto* item = GetTrackMediaItem(track, i);
            for (int j = 0; j < CountTakes(item); ++j) {
                auto* take = GetTake(item, j);
                if (!take) continue;
                const FxOwner take_owner{track, take, false, owner.video, "a take on " + owner.label};
                addresses.clear();
                for (int fx = 0; fx < TakeFX_GetCount(take); ++fx)
                    visit(take_owner, fx, false, 0, addresses);
            }
        }
    }
};

bool active(TrackEnvelope* envelope) {
    char value[32]{};
    return envelope && GetSetEnvelopeInfo_String(envelope, "ACTIVE", value, false) && std::atoi(value) != 0;
}

void render_bridge(MediaTrack* master, int fx) {
    if (!TrackFX_GetEnabled(master, fx) || TrackFX_GetOffline(master, fx) ||
        GetMediaTrackInfo_Value(master, "I_FXEN") == 0)
        throw std::runtime_error("Enable the Master FX chain and take ReaMier Video Bridge online before rendering");
    if (fx != TrackFX_GetCount(master) - 1)
        throw std::runtime_error("Move ReaMier Video Bridge to the end of the Master FX chain before rendering");
    char parallel[32]{};
    if (TrackFX_GetNamedConfigParm(master, fx, "parallel", parallel, sizeof(parallel)) && std::atoi(parallel) != 0)
        throw std::runtime_error("ReaMier Video Bridge must use serial processing before rendering");
    for (const char* identifier : {":wet", ":bypass", ":delta"}) {
        const int parameter = TrackFX_GetParamFromIdent(master, fx, identifier);
        if (parameter < 0) continue;
        double minimum = 0, maximum = 1;
        const double value = TrackFX_GetParam(master, fx, parameter, &minimum, &maximum);
        if (active(GetFXEnvelope(master, fx, parameter, false)) ||
            (std::strcmp(identifier, ":wet") == 0 && std::abs(value - maximum) > 1e-8) ||
            (std::strcmp(identifier, ":delta") == 0 && std::abs(value - minimum) > 1e-8))
            throw std::runtime_error("ReaMier Video Bridge requires 100% wet, Delta off, and no wet/bypass/Delta automation before rendering");
    }
}

} // namespace

void audit_project(ReaProject* project, bool for_render) {
    auto* master = GetMasterTrack(project);
    if (!master) throw std::runtime_error("Cannot inspect the project Master track");
    Audit audit;
    audit.track(master, true);
    for (int index = 0; index < CountTracks(project); ++index) {
        auto* track = GetTrack(project, index);
        if (!is_video(track)) {
            std::set<MediaTrack*> ancestors;
            for (auto* parent = GetParentTrack(track); parent; parent = GetParentTrack(parent)) {
                if (!ancestors.insert(parent).second)
                    throw std::runtime_error("Track folder hierarchy contains a cycle");
                if (is_video(parent))
                    throw std::runtime_error("Sound " + track_name(track) + " is inside Video " + track_name(parent) + "; move Sound outside that folder before preparing Video");
            }
        }
        audit.track(track, false);
    }
    if (for_render && audit.master_bridge >= 0) render_bridge(master, audit.master_bridge);
}

} // namespace reamier::host
