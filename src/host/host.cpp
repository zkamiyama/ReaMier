#include "reamier/original_media.hpp"
#define REAPERAPI_IMPLEMENT
#include "preview_ram_settings.hpp"
#include "reamier/vulkan_heap_quota.hpp"
#include "host_api.hpp"
#include "system_memory.hpp"
#include "reamier/point_registry.hpp"
#include "runtime.hpp"
#include "video_stack.hpp"
#include "workspace.hpp"
#include "toolbar_profile.hpp"
#include "tab_strip.hpp"
#include "composition_tabs.hpp"
#include "viewer_scope.hpp"
#include "viewer.hpp"
#include "ui_theme.hpp"
#include "viewer_input.hpp"
#include "ruler_overlay.hpp"
#include "item_thumbnail.hpp"
#include "reamier/viewer_perf.hpp"
#include "studio_status.hpp"
#include "command_log.hpp"
#include "comp_bake.hpp"
#include "../render/checkpoints.hpp"
#include <chrono>
#include "composition_graph.hpp"
#include "video_source.hpp"
#include "media_preparation.hpp"
#include "edit_state.hpp"
#include "edit_policy.hpp"
#include "take_fx_state.hpp"
#include "project_audit.hpp"
#include "windows_runtime.hpp"
#ifdef _WIN32
#include "release_updater_win.hpp"
#endif
#include "ffmpeg_tools.hpp"
#include "native_media_probe.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cctype>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <cstdio>
#include <utility>

namespace {
using namespace reamier;
using namespace reamier::host;
using Json = nlohmann::json;
reaper_plugin_info_t* reaper_host = nullptr;
std::unique_ptr<RenderWorker> worker;
std::unique_ptr<MediaPreparation> preparation;
std::unique_ptr<WindowsRuntime> windows_runtime;
std::unique_ptr<NativeMediaProbe> native_media_probe;
FfmpegTools ffmpeg_tools;
std::atomic<std::uint64_t> revision{0};
std::map<ReaProject*, int> observed_changes;
std::uint64_t preparation_generation = 0;
bool watches_dirty = false; // Main thread, including captures initiated by Actions.
bool in_update = false;
bool in_native_render_command = false;
bool in_native_split_command = false;
struct PendingRender { ReaProject* project; int command; int flag; };
std::optional<PendingRender> pending_render;
std::string startup_error;
std::mutex bridge_lifetime_mutex;
std::condition_variable bridge_idle;
std::size_t bridge_calls = 0;
bool bridge_closing = false;
struct CachedCurve { std::string signature; std::weak_ptr<const std::vector<double>> values; };
std::map<std::string, CachedCurve> curve_cache;
constexpr std::size_t maximum_automation_samples = 8000000;

bool active_envelope(TrackEnvelope* envelope) {
    if (!envelope) return false;
    char active[32]{};
    return GetSetEnvelopeInfo_String(envelope, "ACTIVE", active, false) && std::atoi(active) != 0;
}

class BridgeCall {
public:
    BridgeCall() {
        std::lock_guard<std::mutex> lock(bridge_lifetime_mutex);
        if (!bridge_closing && worker) { instance_ = worker.get(); ++bridge_calls; }
    }
    ~BridgeCall() {
        if (!instance_) return;
        std::lock_guard<std::mutex> lock(bridge_lifetime_mutex);
        if (--bridge_calls == 0) bridge_idle.notify_all();
    }
    RenderWorker* get() const noexcept { return instance_; }
private:
    RenderWorker* instance_ = nullptr;
};

std::string guid(const GUID* value) {
    char text[64]{};
    if (value) guidToString(value, text);
    return text;
}
std::string item_text(MediaItem* item, const char* key) {
    if (std::strcmp(key, "GUID") == 0)
        return guid(static_cast<const GUID*>(GetSetMediaItemInfo(item, key, nullptr)));
    const auto* text = static_cast<const char*>(GetSetMediaItemInfo(item, key, nullptr));
    return text ? text : "";
}
std::string take_text(MediaItem_Take* take, const char* key) {
    if (std::strcmp(key, "GUID") == 0)
        return guid(static_cast<const GUID*>(GetSetMediaItemTakeInfo(take, key, nullptr)));
    const auto* text = static_cast<const char*>(GetSetMediaItemTakeInfo(take, key, nullptr));
    return text ? text : "";
}
std::string track_text(MediaTrack* track, const char* key) {
    const auto* text = static_cast<const char*>(GetSetMediaTrackInfo(track, key, nullptr));
    return text ? text : "";
}
void set_item_text(MediaItem* item, const char* key, const std::string& value) {
    GetSetMediaItemInfo_String(item, key, const_cast<char*>(value.c_str()), true);
}
void set_take_text(MediaItem_Take* take, const char* key, const std::string& value) {
    GetSetMediaItemTakeInfo_String(take, key, const_cast<char*>(value.c_str()), true);
}
void set_track_text(MediaTrack* track, const char* key, const std::string& value) {
    GetSetMediaTrackInfo_String(track, key, const_cast<char*>(value.c_str()), true);
}
Json read_json(const std::string& text) {
    if (text.empty()) return Json::object();
    return Json::parse(text);
}
bool video_track(MediaTrack* track) {
    return track_text(track, "P_EXT:ReaMier.kind") == "video";
}
Rational frame_rate(ReaProject* project) {
    const double fps = TimeMap_curFrameRate(project, nullptr);
    if (!std::isfinite(fps) || fps <= 0 || fps > 240)
        throw std::runtime_error("A video frame rate between 1 and 240 fps is required");
    for (const int n : {24000, 30000, 48000, 60000, 120000})
        if (std::abs(fps - static_cast<double>(n) / 1001.0) < 0.0001) return {n, 1001};
    return Rational::from_seconds(fps, 1000000);
}
Rational parse_rational(const std::string& text) {
    const auto slash = text.find('/');
    return slash == std::string::npos ? Rational(std::stoll(text))
        : Rational(std::stoll(text.substr(0, slash)), std::stoll(text.substr(slash + 1)));
}
std::string ratio_string(Rational value) {
    return std::to_string(value.numerator()) + "/" + std::to_string(value.denominator());
}

std::string fx_id(MediaTrack* track, MediaItem_Take* take, int index) {
    char text[2048]{};
    if (take) TakeFX_GetNamedConfigParm(take, index, "fx_ident", text, sizeof(text));
    else TrackFX_GetNamedConfigParm(track, index, "fx_ident", text, sizeof(text));
    return text;
}
bool is_plugin(const std::string& identifier, const char* plugin) {
    return identifier == plugin;
}
bool parameter_plugin(const std::string& identifier) {
    return identifier == REAMIER_PLUGIN_CONTROL;
}
int find_fx(MediaTrack* track, const char* plugin) {
    for (int i = 0; i < TrackFX_GetCount(track); ++i)
        if (is_plugin(fx_id(track, nullptr, i), plugin)) return i;
    return -1;
}
int add_track_fx(MediaTrack* track, const char* plugin, const char* name) {
    int index = TrackFX_AddByName(track, plugin, false, -1);
    if (index < 0) index = TrackFX_AddByName(track, name, false, -1);
    if (index < 0 || !is_plugin(fx_id(track, nullptr, index), plugin))
        throw std::runtime_error(std::string("ReaMier effect is unavailable: ") + name);
    return index;
}
void ensure_master(ReaProject* project) {
    auto* master = GetMasterTrack(project);
    if (find_fx(master, REAMIER_PLUGIN_VIDEO) < 0)
        add_track_fx(master, REAMIER_PLUGIN_VIDEO, "CLAP: ReaMier Video Bridge");
}
void ensure_audio_gate(MediaTrack* track) {
    const int channels = static_cast<int>(GetMediaTrackInfo_Value(track, "I_NCHAN"));
    if (channels < 2 || channels > 64)
        throw std::runtime_error("Video tracks currently require 2 to 64 native audio channels");
    if (GetMediaTrackInfo_Value(track, "I_FXEN") == 0)
        SetMediaTrackInfo_Value(track, "I_FXEN", 1);
    int index = find_fx(track, REAMIER_PLUGIN_AUDIO_GATE);
    if (index < 0) index = add_track_fx(track, REAMIER_PLUGIN_AUDIO_GATE, "CLAP: ReaMier Native Audio Gate");
    if (index != TrackFX_GetCount(track) - 1) {
        TrackFX_CopyToTrack(track, index, track, TrackFX_GetCount(track), true);
        index = find_fx(track, REAMIER_PLUGIN_AUDIO_GATE);
    }
    if (!TrackFX_GetEnabled(track, index)) TrackFX_SetEnabled(track, index, true);
    if (TrackFX_GetOffline(track, index)) TrackFX_SetOffline(track, index, false);
    char parallel[32]{};
    TrackFX_GetNamedConfigParm(track, index, "parallel", parallel, sizeof(parallel));
    if (std::strcmp(parallel, "0")) TrackFX_SetNamedConfigParm(track, index, "parallel", "0");
    int inputs = 0, outputs = 0;
    TrackFX_GetIOSize(track, index, &inputs, &outputs);
    if (inputs != 64 || outputs != 64)
        throw std::runtime_error("The native audio gate did not expose all 64 channels");
    for (int pin = 0; pin < 64; ++pin) {
        const unsigned low = pin < 32 ? 1u << pin : 0;
        const unsigned high = pin >= 32 ? 1u << (pin - 32) : 0;
        for (int output = 0; output < 2; ++output) {
            int got_high = 0;
            const auto got_low = static_cast<unsigned>(TrackFX_GetPinMappings(track, index, output, pin, &got_high));
            if (got_low != low || static_cast<unsigned>(got_high) != high)
                TrackFX_SetPinMappings(track, index, output, pin, static_cast<int>(low), static_cast<int>(high));
        }
    }
}

// Video tracks are silent routing endpoints. In particular a pre-FX send must
// not bypass the final gate. Keep original routing on the send itself so native
// reordering/deletion cannot make an array index restore another send's state.
void park_audio_routing(MediaTrack* track, bool video) {
    constexpr auto key = "P_EXT:ReaMier.audio_routing";
    const auto text = track_text(track, key);
    auto saved = read_json(text);
    if (video && text.empty()) {
        for (const char* property : {"B_MAINSEND", "I_RECMON", "I_RECARM", "I_SOLO", "I_FXEN", "B_MUTE", "I_MIDIHWOUT"})
            saved[property] = GetMediaTrackInfo_Value(track, property);
        set_track_text(track, key, saved.dump());
        SetMediaTrackInfo_Value(track, "B_MUTE", 0);
        SetMediaTrackInfo_Value(track, "I_SOLO", 0);
    }
    if (video) {
        // Native Solo belongs to REAPER's audio graph. Consume a new click as
        // the independent visual toggle; the dedicated action exposes it too.
        if (GetMediaTrackInfo_Value(track, "I_SOLO") != 0) {
            set_track_text(track, "P_EXT:ReaMier.solo", track_text(track, "P_EXT:ReaMier.solo") == "1" ? "0" : "1");
            SetMediaTrackInfo_Value(track, "I_SOLO", 0);
        }
        for (const char* property : {"B_MAINSEND", "I_RECMON", "I_RECARM"})
            if (GetMediaTrackInfo_Value(track, property) != 0) SetMediaTrackInfo_Value(track, property, 0);
        if (GetMediaTrackInfo_Value(track, "I_MIDIHWOUT") != -1)
            SetMediaTrackInfo_Value(track, "I_MIDIHWOUT", -1);
    } else if (!text.empty()) {
        for (const auto& property : saved.items())
            SetMediaTrackInfo_Value(track, property.key().c_str(), property.value().get<double>());
        set_track_text(track, key, "");
    }
    for (const int category : {0, 1}) {
        for (int index = 0; index < GetTrackNumSends(track, category); ++index) {
            const auto* stored = static_cast<const char*>(GetSetTrackSendInfo(track, category, index, key, nullptr));
            const std::string previous = stored ? stored : "";
            if (video) {
                if (previous.empty() || previous.front() != '{') {
                    const auto audio = !previous.empty() ? std::stod(previous) : GetTrackSendInfo_Value(track, category, index, "I_SRCCHAN");
                    const auto value = Json{{"audio", audio}, {"midi", GetTrackSendInfo_Value(track, category, index, "I_MIDIFLAGS")}}.dump();
                    GetSetTrackSendInfo_String(track, category, index, key, const_cast<char*>(value.c_str()), true);
                }
                if (GetTrackSendInfo_Value(track, category, index, "I_SRCCHAN") != -1)
                    SetTrackSendInfo_Value(track, category, index, "I_SRCCHAN", -1);
                const int midi = static_cast<int>(GetTrackSendInfo_Value(track, category, index, "I_MIDIFLAGS"));
                if ((midi & 31) != 31) SetTrackSendInfo_Value(track, category, index, "I_MIDIFLAGS", midi | 31);
            } else if (!previous.empty()) {
                if (previous.front() == '{') {
                    const auto state = read_json(previous);
                    SetTrackSendInfo_Value(track, category, index, "I_SRCCHAN", state.at("audio").get<double>());
                    SetTrackSendInfo_Value(track, category, index, "I_MIDIFLAGS", state.at("midi").get<double>());
                } else SetTrackSendInfo_Value(track, category, index, "I_SRCCHAN", std::stod(previous));
                char empty[] = "";
                GetSetTrackSendInfo_String(track, category, index, key, empty, true);
            }
        }
    }
}

// Preserve audio/native-video FX on the object but bypass them while it is Video.
// ReaMier parameter FX retain their native envelopes, enabled state and order.
void park_native_fx(MediaTrack* track, MediaItem_Take* take, bool video) {
    const char* key = "P_EXT:ReaMier.native_fx";
    Json saved = read_json(take ? take_text(take, key) : track_text(track, key));
    bool changed = false;
    const int count = take ? TakeFX_GetCount(take) : TrackFX_GetCount(track);
    for (int i = 0; i < count; ++i) {
        const auto identifier = fx_id(track, take, i);
        if (parameter_plugin(identifier) || is_plugin(identifier, REAMIER_PLUGIN_AUDIO_GATE)) continue;
        const auto id = guid(take ? TakeFX_GetFXGUID(take, i) : TrackFX_GetFXGUID(track, i));
        const bool enabled = take ? TakeFX_GetEnabled(take, i) : TrackFX_GetEnabled(track, i);
        if (video) {
            if (!saved.contains(id)) { saved[id] = enabled; changed = true; }
            if (enabled) {
                if (take) TakeFX_SetEnabled(take, i, false); else TrackFX_SetEnabled(track, i, false);
            }
        } else if (saved.contains(id)) {
            if (take) TakeFX_SetEnabled(take, i, saved[id].get<bool>());
            else TrackFX_SetEnabled(track, i, saved[id].get<bool>());
        }
    }
    if (!video && !saved.empty()) { saved = Json::object(); changed = true; }
    if (changed) {
        if (take) set_take_text(take, key, saved.dump());
        else set_track_text(track, key, saved.dump());
    }
}

void convert_item(MediaItem* item, bool video, Rational fps) {
    const char* key = "P_EXT:ReaMier.sound_state";
    auto saved_text = item_text(item, key);
    if (video && saved_text.empty()) {
        Json saved;
        for (const char* property : {"B_MUTE", "D_VOL", "D_FADEINLEN", "D_FADEOUTLEN",
                                    "D_FADEINLEN_AUTO", "D_FADEOUTLEN_AUTO", "C_FADEINSHAPE", "C_FADEOUTSHAPE",
                                    "D_FADEINDIR", "D_FADEOUTDIR", "D_FADEINDIR_NEW", "D_FADEOUTDIR_NEW",
                                    "D_FADEINDIR2_NEW", "D_FADEOUTDIR2_NEW", "I_FADELPF"})
            saved[property] = GetMediaItemInfo_Value(item, property);
        set_item_text(item, key, saved.dump());
        SetMediaItemInfo_Value(item, "B_MUTE", 0);
        SetMediaItemInfo_Value(item, "D_VOL", 1);
        for (const char* property : {"D_FADEINLEN", "D_FADEOUTLEN"}) SetMediaItemInfo_Value(item, property, 0);
        for (const char* property : {"C_FADEINSHAPE", "C_FADEOUTSHAPE", "D_FADEINDIR", "D_FADEOUTDIR",
                                    "D_FADEINDIR_NEW", "D_FADEOUTDIR_NEW", "D_FADEINDIR2_NEW", "D_FADEOUTDIR2_NEW", "I_FADELPF"})
            SetMediaItemInfo_Value(item, property, 0);
        SetMediaItemInfo_Value(item, "D_FADEINLEN_AUTO", -1);
        SetMediaItemInfo_Value(item, "D_FADEOUTLEN_AUTO", -1);
        set_item_text(item, "P_EXT:ReaMier.participant", item_text(item, "GUID"));
        set_item_text(item, "P_EXT:ReaMier.normalization_fps", ratio_string(fps));
        set_item_text(item, "P_EXT:ReaMier.visual_state", "");
        clear_take_fx_state(item);
    }
    for (int i = 0; i < CountTakes(item); ++i) {
        auto* take = GetTake(item, i);
        if (!take) continue;
        auto* source = GetMediaItemTake_Source(take);
        if (!source) continue;
        if (video && !native_video_source(source)) {
            // The duplicate is owned by the wrapper. The original source's
            // lifetime belongs to REAPER and may be shared by another item.
            auto* native_copy = source->Duplicate();
            if (!native_copy) throw std::runtime_error("Cannot duplicate the native source for Video mode");
            auto* wrapper = wrap_video_source(native_copy);
            GetSetMediaItemTakeInfo(take, "P_SOURCE", wrapper);
            if (GetMediaItemTake_Source(take) != wrapper) {
                delete wrapper;
                throw std::runtime_error("REAPER did not accept the Video source");
            }
            delete source;
        } else if (!video && native_video_source(source)) {
            auto* restored = native_video_source(source)->Duplicate();
            if (!restored) throw std::runtime_error("Cannot restore the native Sound source");
            GetSetMediaItemTakeInfo(take, "P_SOURCE", restored);
            if (GetMediaItemTake_Source(take) != restored) {
                delete restored;
                throw std::runtime_error("REAPER did not accept the restored Sound source");
            }
            delete source;
        }
        park_native_fx(nullptr, take, video);
    }
    if (!video && !saved_text.empty()) {
        const auto saved = read_json(saved_text);
        for (const auto& property : saved.items())
            SetMediaItemInfo_Value(item, property.key().c_str(), property.value().get<double>());
        set_item_text(item, key, "");
    }
}

struct ParameterDefinition {
    const char* key; double minimum; double maximum; bool hold=false; bool native_curve=false; bool vector_curve=false; bool discrete=false;
};
std::vector<ParameterDefinition> schema(const std::string& plugin, std::string& service) {
    if (is_plugin(plugin, REAMIER_SERVICE_TIME_REMAP)) {
        service = REAMIER_SERVICE_TIME_REMAP;
        return {{"source_time", 0, time_remap_max_seconds}};
    }
    if (is_plugin(plugin, REAMIER_SERVICE_OPACITY)) { service = REAMIER_SERVICE_OPACITY; return {{"value", 0, 1, false, true}}; }
    if (is_plugin(plugin, REAMIER_SERVICE_BRIGHTNESS)) { service = REAMIER_SERVICE_BRIGHTNESS; return {{"gain", 0, 4, false, true}}; }
    if (is_plugin(plugin, REAMIER_SERVICE_TRANSFORM)) {
        service = REAMIER_SERVICE_TRANSFORM;
        return {{"translate_x", -16384, 16384, false, true}, {"translate_y", -16384, 16384, false, true},
                {"scale_x", .01, 16, false, true}, {"scale_y", .01, 16, false, true},
                {"rotation_degrees", -3600, 3600, false, true}};
    }
    if (const auto* point = point_effect(plugin)) {
        service = point->service;
        std::vector<ParameterDefinition> parameters;
        const int size=point->count;
        parameters.reserve(size);
        for (int i = 0; i < size; ++i) {
            const auto& p = point->parameters[i];
            parameters.push_back({p.key, p.low, p.high, p.hold, p.native_curve, p.vector_curve, p.discrete});
        }
        return parameters;
    }
    return {};
}

constexpr auto remap_key="P_EXT:ReaMier.timeRemap";
constexpr int seconds_slot=1;
bool remap_control(MediaItem_Take* take,int index) {
    if(!take) return false;
    const auto owner=take_text(take,remap_key);
    return video::remap_binding(true,fx_id(nullptr,take,index)==REAMIER_PLUGIN_CONTROL,
        !owner.empty() && owner==guid(TakeFX_GetFXGUID(take,index)));
}
constexpr auto stack_key="P_EXT:ReaMier.videoStack";
StructuredFrame ramp_frame(const video::ramp::Data& data,double local_time) {
    StructuredFrame f;
    f.values["ramp_mode"]=data.mode;
    for(std::size_t i=0;i<data.points.size();++i) {
        const auto& point=data.points[i];
        f.ids.push_back(point.id);
        const auto p="ramp_"+std::to_string(i)+"_";
        const auto rgb=video::ramp::color(point,local_time);
        f.values[p+"x"]=video::ramp::position(point,local_time)/video::ramp::unit;
        f.values[p+"r"]=rgb[0]; f.values[p+"g"]=rgb[1]; f.values[p+"b"]=rgb[2];
        f.values[p+"basis"]=point.basis;
        f.values[p+"u"]=point.u/double(video::ramp::unit);
        f.values[p+"v"]=point.v/double(video::ramp::unit);
    }
    return f;
}
std::string new_id();
std::string append_video(MediaTrack* track,MediaItem_Take* take,const char* plugin) {
    auto data=take ? take_text(take,stack_key) : track_text(track,stack_key);
    video::parse(data);
    const auto id=new_id();
    if(data.empty()) data="RM1";
    data+=" E "+id+" "+plugin+" 1";
    if(take) set_take_text(take,stack_key,data);
    else set_track_text(track,stack_key,data);
    if((take ? take_text(take,stack_key) : track_text(track,stack_key))!=data)
        throw std::runtime_error("Unable to save video effect");
    return id;
}

std::vector<Effect> capture_effects(MediaTrack* track, MediaItem_Take* take, PreparedProject& prepared,
                                    const std::vector<std::string>& video_ids, double start, double end, double take_rate = 1.0) {
    std::vector<Effect> effects;
    const auto fps = prepared.scene.frame_rate.to_double();
    const int count = take ? TakeFX_GetCount(take) : TrackFX_GetCount(track);
    for (int index = 0; index < count; ++index) {
        std::string service;
        if(!remap_control(take,index)) continue;
        const auto definitions = schema(REAMIER_SERVICE_TIME_REMAP, service);
        if (definitions.empty()) continue;
        Effect effect;
        // REAPER preserves a Take FX GUID when splitting/duplicating an item.
        // Ownership is therefore part of the identity, even within one project.
        effect.id = (take ? take_text(take, "GUID") : guid(GetTrackGUID(track))) + "|" +
                    guid(take ? TakeFX_GetFXGUID(take, index) : TrackFX_GetFXGUID(track, index));
        effect.service = service;
        effect.enabled = take ? (TakeFX_GetEnabled(take, index) && !TakeFX_GetOffline(take, index))
                              : (TrackFX_GetEnabled(track, index) && !TrackFX_GetOffline(track, index));
        if (!effect.enabled) {
            effects.push_back(std::move(effect));
            continue;
        }
        for (const char* extra : {":wet", ":bypass", ":delta"}) {
            const int native = take ? TakeFX_GetParamFromIdent(take, index, extra) : TrackFX_GetParamFromIdent(track, index, extra);
            if (native < 0) continue;
            auto* env = take ? TakeFX_GetEnvelope(take, index, native, false) : GetFXEnvelope(track, index, native, false);
            double minimum = 0, maximum = 1;
            const auto value = take ? TakeFX_GetParam(take, index, native, &minimum, &maximum) : TrackFX_GetParam(track, index, native, &minimum, &maximum);
            if (active_envelope(env) || (std::strcmp(extra, ":wet") == 0 && std::abs(value - maximum) > 1e-8) ||
                (std::strcmp(extra, ":delta") == 0 && std::abs(value - minimum) > 1e-8))
                throw std::runtime_error("Native FX wet/delta or bypass automation is not supported for video; use the ReaMier parameter envelopes");
        }
        for (const auto& definition : definitions) {
            constexpr int parameter=seconds_slot;
            double minimum = 0, maximum = 1;
            const double value = take ? TakeFX_GetParam(take, index, parameter, &minimum, &maximum)
                                      : TrackFX_GetParam(track, index, parameter, &minimum, &maximum);
            auto plain = [=](double native) {
                if (maximum <= minimum) return definition.minimum;
                return definition.minimum + (native - minimum) / (maximum - minimum) * (definition.maximum - definition.minimum);
            };
            effect.parameters[definition.key] = plain(value);
            for (const char* modulation : {"lfo.active", "acs.active", "plink.active"}) {
                const auto key = "param." + std::to_string(parameter) + "." + modulation;
                char state[64]{};
                const bool available = take ? TakeFX_GetNamedConfigParm(take, index, key.c_str(), state, sizeof(state))
                                            : TrackFX_GetNamedConfigParm(track, index, key.c_str(), state, sizeof(state));
                if (available && std::atoi(state) != 0)
                    throw std::runtime_error("Audio-driven parameter modulation is not supported for video; use a native parameter envelope");
            }
            TrackEnvelope* envelope = take ? TakeFX_GetEnvelope(take, index, parameter, false)
                                           : GetFXEnvelope(track, index, parameter, false);
            if (!effect.enabled || !active_envelope(envelope)) continue;
            SampledParameter curve;
            curve.effect_id = effect.id;
            curve.parameter_id = definition.key;
            const auto window = automation_window(start,end,fps);
            curve.first_frame = window.first;
            const auto last_frame = window.second;
            std::size_t samples = static_cast<std::size_t>(last_frame - curve.first_frame + 1);
            for (const auto& existing : prepared.automation) if (existing.values) samples += existing.values->size();
            if (samples > maximum_automation_samples)
                throw std::runtime_error("Prepared video automation exceeds the 8-million-sample memory budget; shorten the project or reduce active envelopes");
            const int scaling = GetEnvelopeScalingMode(envelope);
            std::string signature;
            if (CountAutomationItems(envelope) == 0) {
                std::vector<char> state(65536);
                while (!GetEnvelopeStateChunk(envelope, state.data(), static_cast<int>(state.size()), false)) {
                    if (state.size() >= 16 * 1024 * 1024) throw std::runtime_error("Envelope state exceeds the supported size");
                    state.resize(state.size() * 2);
                }
                std::ostringstream key;
                key << std::setprecision(17) << start << ':' << end << ':' << take_rate << ':' << fps
                    << ':' << bool(take) << ':' << value << ':' << definition.minimum << ':' << definition.maximum
                    << ':' << minimum << ':' << maximum << ':' << scaling << ':' << state.data();
                signature = key.str();
            }
            const auto cache_key = effect.id + ":" + definition.key;
            const auto cached = curve_cache.find(cache_key);
            if (cached != curve_cache.end() && cache_hit(cached->second.signature,signature))
                curve.values = cached->second.values.lock();
            if (curve.values) { prepared.automation.push_back(std::move(curve)); continue; }
            auto values = std::make_shared<std::vector<double>>();
            values->reserve(static_cast<std::size_t>(last_frame - curve.first_frame + 1));
            for (auto frame = curve.first_frame; frame <= last_frame; ++frame) {
                const double time = frame_time(frame, prepared.scene.frame_rate).to_double();
                const double local_time = take ? (time - start) * take_rate : time;
                double evaluated = value;
                Envelope_Evaluate(envelope, local_time, 48000, 1, &evaluated, nullptr, nullptr, nullptr);
                values->push_back(plain(ScaleFromEnvelopeMode(scaling, evaluated)));
            }
            curve.values = values;
            if (!signature.empty()) curve_cache[cache_key] = {std::move(signature), values};
            prepared.automation.push_back(std::move(curve));
        }
        effects.push_back(std::move(effect));
    }
    // Existing native FX keep their original order before the private stack.
    const auto stack=video::parse(take ? take_text(take,stack_key) : track_text(track,stack_key));
    if(stack.empty()) return effects;
    std::map<std::string,int> bridges;
    for(int i=0;i<count;++i) {
        const auto id=guid(take ? TakeFX_GetFXGUID(take,i) : TrackFX_GetFXGUID(track,i));
        if(id.empty()) continue;
        const bool control=fx_id(track,take,i)==REAMIER_PLUGIN_CONTROL && !remap_control(take,i);
        auto result=bridges.emplace(id,control ? i : -1);
        if(!result.second) result.first->second=-1; // Ambiguous native ownership never resolves.
    }
    std::size_t samples=0;
    for(const auto& existing:prepared.automation) if(existing.values) samples+=existing.values->size();
    std::size_t ramp_frames=0;
    for(const auto& entry:stack) {
        Effect fx;
        fx.id=(take ? take_text(take,"GUID") : guid(GetTrackGUID(track)))+"|"+entry.id;
        fx.enabled=entry.enabled;
        if(!entry.upstream.empty())
            fx.properties["upstream"]=(entry.upstream=="@input" || video::external_stage(entry.upstream)) ? entry.upstream :
                fx.id.substr(0,fx.id.size()-entry.id.size())+entry.upstream;
        auto defs=schema(entry.plugin,fx.service);
        const auto* descriptor=point_effect(fx.service);
        const auto format=descriptor ? payload(descriptor->id) : Payload::none;
        std::vector<std::string> extra_bands;
        if(!entry.audio.empty()) {
            if(format!=Payload::audio) throw std::runtime_error("Audio source on non-audio effect");
            for(int i=8;i<entry.bands;++i) extra_bands.push_back("band_"+std::to_string(i));
            for(const auto& key:extra_bands) {
                defs.push_back({key.c_str(),-1,1});
                fx.parameters[key]=0;
            }
        }
        if(defs.empty() || entry.plugin==REAMIER_SERVICE_TIME_REMAP)
            throw std::runtime_error("Unknown ReaMier video schema: "+entry.plugin);
        if(!entry.maskHex.empty()) {
            if(format!=Payload::caption) throw std::runtime_error("Text on non-Readout effect");
            auto mask=std::make_shared<TextMask>();
            auto utf8=[](const std::string& hex) {
                std::string s;
                for(std::size_t i=0;i+1<hex.size();i+=2)
                    s.push_back(char(video::nibble(hex[i])*16+video::nibble(hex[i+1])));
                return s;
            };
            mask->text=utf8(entry.textHex);
            mask->font=utf8(entry.fontHex);
            mask->width=entry.textWidth;
            mask->height=entry.textHeight;
            mask->alpha.reserve(entry.maskHex.size()/2);
            for(std::size_t j=0;j<entry.maskHex.size();j+=2)
                mask->alpha.push_back(std::uint8_t(16*video::nibble(entry.maskHex[j])+video::nibble(entry.maskHex[j+1])));
            fx.caption=mask;
        }
        auto unpack=[&](const video::Entry& data) {
            StructuredFrame frame;
            frame.columns=data.columns;
            frame.rows=data.rows;
            for(std::size_t n=0;n<data.path.size();++n) {
                const auto& v=data.path[n];
                frame.ids.push_back(v.id);
                for(int j=0;j<6;++j) frame.values["vertex_"+std::to_string(6*n+j)]=v.components[j];
            }
            for(std::size_t n=0;n<data.ghosts.size();++n) {
                const auto& g=data.ghosts[n];
                frame.ids.push_back(g.id);
                auto prefix="ghost_"+std::to_string(n)+"_";
                frame.values[prefix+"axis"]=g.axis;
                frame.values[prefix+"radius"]=g.radius;
                frame.values[prefix+"gain"]=g.gain;
                frame.values[prefix+"r"]=g.r;
                frame.values[prefix+"g"]=g.g;
                frame.values[prefix+"b"]=g.b;
            }
            for(std::size_t n=0;n<data.weights.size();++n)
                frame.values["weight_"+std::to_string(n)]=data.weights[n];
            if(!data.grid.empty()) {
                if((format==Payload::warp ? 2 : format==Payload::colors ? 3 : 0)!=data.channels)
                    throw std::runtime_error("Invalid effect grid");
                frame.values["grid_width"]=data.columns;
                frame.values["grid_height"]=data.rows;
                for(std::size_t n=0;n<data.grid.size();++n)
                    frame.values["grid_"+std::to_string(n)]=data.grid[n];
            }
            for(std::size_t n=0;n<data.stops.size();++n) {
                const auto& k=data.stops[n];
                frame.ids.push_back(k.id);
                const auto prefix="stop_"+std::to_string(n)+"_";
                frame.values[prefix+"x"]=k.x/1000000.;
                if(k.automatic) frame.values[prefix+"auto"]=1;
                else if(k.outgoing>=0) {
                    frame.values[prefix+"outgoing"]=k.outgoing/1000000.;
                    frame.values[prefix+"incoming"]=k.incoming/1000000.;
                }
                frame.values[prefix+"r"]=k.r;
                frame.values[prefix+"g"]=k.g;
                frame.values[prefix+"b"]=k.b;
                if(k.profile) {
                    frame.values[prefix+"size"]=k.size;
                    frame.values[prefix+"opacity"]=k.opacity;
                }
            }
            if(data.has_tones()) {
                frame.values["tone_mode"]=1;
                for(std::size_t c=0;c<data.tones.size();++c)
                    for(std::size_t n=0;n<data.tones[c].size();++n) {
                        const auto& k=data.tones[c][n];
                        const auto prefix="tone_"+std::to_string(c)+"_"+std::to_string(n)+"_";
                        frame.ids.push_back(std::to_string(c)+":"+k.id);
                        frame.values[prefix+"x"]=k.x/1000000.;
                        frame.values[prefix+"y"]=k.y;
                    }
            }
            return frame;
        };
        if(entry.color_ramp.mode>=0) {
            auto times=video::ramp::times(entry.color_ramp);
            ramp_frames+=std::max(std::size_t(1),times.size())*entry.color_ramp.points.size();
            if(ramp_frames>16384) throw std::runtime_error("Ramp animation budget exceeded on this track or take");
            if(times.empty()) fx.parameters=ramp_frame(entry.color_ramp,0).values;
            else {
                auto frames=std::make_shared<StructuredFrames>();
                for(double t:times)
                    frames->emplace(start+t/take_rate,ramp_frame(entry.color_ramp,t));
                fx.frames=frames;
            }
        } else if(entry.frames.empty()) {
            auto fields=unpack(entry);
            fx.parameters.insert(fields.values.begin(),fields.values.end());
        } else {
            auto frames=std::make_shared<StructuredFrames>();
            for(const auto& key:entry.frames)
                frames->emplace(start+key.first/take_rate,unpack(key.second));
            fx.frames=frames;
        }
        for(const auto& pair:entry.params) {
            const auto& name=pair.first;
            const auto& c=pair.second;
            auto def=std::find_if(defs.begin(),defs.end(),[&](const auto& d){return name==d.key;});
            if(def==defs.end()) throw std::runtime_error("Unknown video parameter: "+name);
            fx.parameters[name]=c.base;
            if(!c.target.empty() && fx.enabled) {
                const int resolved=video::slot(video_ids,c.target);
                if(!resolved) throw std::runtime_error("Missing or ambiguous video map track: "+c.target);
                fx.parameters[name]=resolved;
            }
            if(!fx.enabled) continue;
            TrackEnvelope* env=nullptr;
            const bool bound=video::native_curve_binding(def->native_curve,!c.target.empty(),c.bridge!="-") &&
                video::vector_binding(def->vector_curve,c.vector_range,def->minimum,def->maximum);
            auto bridge=bound ? bridges.find(c.bridge) : bridges.end();
            if(bridge!=bridges.end() && bridge->second>=0) {
                int i=bridge->second;
                if(take ? TakeFX_GetEnabled(take,i) && !TakeFX_GetOffline(take,i)
                        : TrackFX_GetEnabled(track,i) && !TrackFX_GetOffline(track,i))
                    env=take ? TakeFX_GetEnvelope(take,i,0,false) : GetFXEnvelope(track,i,0,false);
            }
            const auto route=video::source(bound,active_envelope(env),!c.keys.empty());
            if(!route) continue;
            const auto window=automation_window(start,end,fps);
            SampledParameter curve;
            curve.effect_id=fx.id;
            curve.parameter_id=name;
            curve.first_frame=window.first;
            samples+=static_cast<std::size_t>(window.second-window.first+1);
            if(samples>maximum_automation_samples) throw std::runtime_error("Video automation sample budget exceeded");
            auto values=std::make_shared<std::vector<double>>();
            const int mode=route==2 ? GetEnvelopeScalingMode(env) : 0;
            for(auto frame=window.first;frame<=window.second;++frame) {
                double t=video::local_time(frame_time(frame,prepared.scene.frame_rate).to_double(),start,take_rate);
                double value=c.eval(t,def->hold);
                // Overshoot is valid, but not outside the parameter domain.
                if(!c.easing.empty())value=std::clamp(value,def->minimum,def->maximum);
                if(route==2) {
                    double v=0;
                    Envelope_Evaluate(env,t,48000,1,&v,nullptr,nullptr,nullptr);
                    value=def->minimum+std::clamp(ScaleFromEnvelopeMode(mode,v),0.,1.)*(def->maximum-def->minimum);
                }
                values->push_back(value);
            }
            curve.values=values;
            prepared.automation.push_back(std::move(curve));
        }
        effects.push_back(std::move(fx));
    }
    return effects;
}

std::string source_path(PCM_source* source, double& offset, double& length, bool& reversed) {
    if (auto* native = native_video_source(source)) source = native;
    offset = 0; length = source->GetLength(); reversed = false;
    // A native SECTION owns reverse and section offsets. Keep those distinct
    // from the take offset, which is applied by capture_project below.
    if (PCM_Source_GetSectionInfo(source, &offset, &length, &reversed)) {
        std::set<PCM_source*> seen{source};
        while (auto* parent = source->GetSource()) {
            if (!seen.insert(parent).second) throw std::runtime_error("Circular media section");
            source = parent;
            double inner_offset = 0, inner_length = 0;
            bool inner_reverse = false;
            if (!PCM_Source_GetSectionInfo(source, &inner_offset, &inner_length, &inner_reverse)) break;
            // The outer section determines the loop length. Map both of its
            // endpoints into the parent, composing nested reversals by parity.
            offset = inner_offset + (inner_reverse ? inner_length - offset - length : offset);
            reversed = reversed != inner_reverse;
        }
    }
    const char* name = source->GetFileName();
    if (!name || !*name) return {};
    return name;
}

int native_project_dimension(ReaProject* project, const char* name, int fallback) {
    int size = 0;
    const int offset = projectconfig_var_getoffs(name, &size);
    if (offset < 0 || size != sizeof(int)) return fallback;
    const auto* address = static_cast<const int*>(projectconfig_var_addr(project, offset));
    return address && *address > 0 ? *address : fallback;
}
std::pair<int,int> composition_canvas(ReaProject* project) {
    const Scene defaults;
    int width=native_project_dimension(project,"projvidw",defaults.width);
    int height=native_project_dimension(project,"projvidh",defaults.height);
    char setting[256]{};
    if(GetProjExtState(project,"ReaMier","width",setting,sizeof(setting))>0) width=std::stoi(setting);
    if(GetProjExtState(project,"ReaMier","height",setting,sizeof(setting))>0) height=std::stoi(setting);
    return {width,height};
}
bool set_video_size(ReaProject* project, int width, int height) {
    if (!project) project = EnumProjects(-1, nullptr, 0);
    if (!canvas_fits(width,height,worker && worker->configuration().backend!=RenderBackend::cpu)) return false;
    int width_size = 0, height_size = 0;
    const int width_offset = projectconfig_var_getoffs("projvidw", &width_size);
    const int height_offset = projectconfig_var_getoffs("projvidh", &height_size);
    if (width_offset < 0 || height_offset < 0 || width_size != sizeof(int) || height_size != sizeof(int)) return false;
    auto* width_value = static_cast<int*>(projectconfig_var_addr(project, width_offset));
    auto* height_value = static_cast<int*>(projectconfig_var_addr(project, height_offset));
    if (!width_value || !height_value) return false;
    *width_value = width; *height_value = height;
    SetProjExtState(project, "ReaMier", "width", "");
    SetProjExtState(project, "ReaMier", "height", "");
    MarkProjectDirty(project);
    return true;
}

constexpr auto keys_key = "P_EXT:ReaMier.parent_keys";
constexpr auto layer_key = "P_EXT:ReaMier.layer";
constexpr auto owner_key = "P_EXT:ReaMier.composition";
constexpr auto parent_key = "P_EXT:ReaMier.parent";

void read_layer(Clip& clip, const Json& data) {
    const auto kind = data.at("kind").get<std::string>();
    if (kind == "solid") clip.kind = LayerKind::solid;
    else if (video::motion_kind(kind)) clip.kind = LayerKind::graphics;
    else if (kind == "null") clip.kind = LayerKind::controller;
    else if (kind == "adjustment") clip.kind = LayerKind::adjustment;
    else if (kind == "composition") clip.kind = LayerKind::composition;
    else throw std::runtime_error("Unknown generated layer type");
    clip.source_id = "generated:" + kind;
    clip.rgb = data.value("rgb",0xffffffu);

    clip.bypass = data.value("bypass",false);
    if (clip.kind == LayerKind::composition) {
        clip.source_id = data.at("source").get<std::string>();
        if (clip.source_id.empty()) throw std::runtime_error("Root cannot be a composition source");
        clip.composition_start = Time::from_seconds(data.at("start").get<double>());
        clip.composition_length = Time::from_seconds(data.at("duration").get<double>());
        clip.reverse_composition = data.value("reverse",false);
    }
}

#include "composition_sessions.inc"
std::vector<MediaItem*> video_selection(ReaProject* project) {
    const auto scope=active_scope(project);
    std::vector<MediaItem*> items;
    for (int i = 0; i < CountSelectedMediaItems(project); ++i) {
        auto* item = GetSelectedMediaItem(project,i);
        if (video_track(GetMediaItemTrack(item)) && GetActiveTake(item) && item_text(item,owner_key)==scope) items.push_back(item);
    }
    return items;
}

std::string new_id();

void create_layer(ReaProject* project, const std::string& kind, bool parent_selected, int rgb=0xffffff,
                  const std::string& graphics={},const char* title=nullptr) {
    const auto items = video_selection(project);
    const bool composition = kind == "composition";
    if ((composition || parent_selected) && items.empty()) throw std::runtime_error("Select Video items first");
    if (composition) {
        std::set<std::string> selected;
        for (auto* item : items) selected.insert(item_text(item,"GUID"));
        for (int i=0; i<CountTracks(project); ++i) {
            auto* t=GetTrack(project,i);
            if (!video_track(t)) continue;
            for (int j=0; j<CountTrackMediaItems(t); ++j) {
                auto* item=GetTrackMediaItem(t,j);
                const auto parent=item_text(item,parent_key);
                if (!parent.empty() && selected.count(parent)!=selected.count(item_text(item,"GUID")))
                    throw std::runtime_error("Include the entire parent hierarchy or detach it before precomposing");
            }
        }
    }
    double start = 0, end = 0;
    GetSet_LoopTimeRange2(project,false,false,&start,&end,false);
    MediaTrack* track = nullptr;
    std::string owner=active_scope(project);
    if (!items.empty()) {
        owner = item_text(items.front(),owner_key);
        double left = GetMediaItemInfo_Value(items.front(),"D_POSITION"), right = left;
        for (auto* item : items) {
            if (item_text(item,owner_key) != owner) throw std::runtime_error("Select items in one composition");
            const auto pos = GetMediaItemInfo_Value(item,"D_POSITION");
            left = std::min(left,pos);
            right = std::max(right,pos + GetMediaItemInfo_Value(item,"D_LENGTH"));
            auto* candidate = GetMediaItemTrack(item);
            if (!track || GetMediaTrackInfo_Value(candidate,"IP_TRACKNUMBER") < GetMediaTrackInfo_Value(track,"IP_TRACKNUMBER"))
                track = candidate;
        }
        if (composition || parent_selected || end <= start) { start = left; end = right; }
    }
    if (end <= start) { start = GetCursorPositionEx(project); end = start + 5; }
    if (!track && CountSelectedTracks(project) == 1 && video_track(GetSelectedTrack(project,0)) && track_scope(GetSelectedTrack(project,0))==owner)
        track = GetSelectedTrack(project,0);
    // Generated artwork gets a separate track so that an overlapping take
    // never hides the selected footage or changes its audio routing.
    const bool motion=video::motion_kind(kind);
    const bool insert = motion || !track || (kind == "adjustment" && !items.empty());
    if (insert) {
        const int index = track ? static_cast<int>(GetMediaTrackInfo_Value(track,"IP_TRACKNUMBER")) - 1 : 0;
        InsertTrackAtIndex(index,true);
        track = GetTrack(project,index);
        if (!track) throw std::runtime_error("Cannot create layer track");
        set_track_text(track,"P_EXT:ReaMier.kind","video");
        set_scope(track,owner);
        set_track_text(track,"P_NAME",motion ? title : "Video");
        if(motion)park_audio_routing(track,true);
    }
    auto* item = CreateNewMIDIItemInProj(track,start,end,nullptr);
    auto* take = item ? GetActiveTake(item) : nullptr;
    if (!take) {
        if (item) DeleteTrackMediaItem(track,item);
        if (insert) DeleteTrack(track);
        throw std::runtime_error("Cannot create layer take");
    }
    SetMediaItemInfo_Value(item,"B_LOOPSRC",0);
    SetMediaItemInfo_Value(item,"C_BEATATTACHMODE",0);
    Json data{{"kind",kind}};
    if (kind=="solid") data["rgb"]=rgb;
    const auto id = composition ? new_id() : item_text(item,"GUID");
    if (composition) {
        data["source"] = id;
        data["start"] = start;
        data["duration"] = end - start;
    }
    if (kind=="null") append_video(nullptr,take,REAMIER_SERVICE_TRANSFORM);
    set_take_text(take,"P_NAME",motion ? title : kind == "null" ? "Null" : composition ? "Composition" :
        kind == "solid" ? "Solid" : "Adjustment");
    set_take_text(take,layer_key,data.dump());
    set_item_text(item,owner_key,owner);
    if(motion) {
        set_take_text(take,stack_key,graphics);
        if(take_text(take,stack_key)!=graphics || take_text(take,layer_key)!=data.dump() ||
           item_text(item,owner_key)!=owner || !video_track(track) || track_scope(track)!=owner ||
           GetMediaTrackInfo_Value(track,"B_MAINSEND")!=0) {
            DeleteTrack(track);
            throw std::runtime_error("Unable to save graphic layer. Insert cancelled.");
        }
    }
    for (auto* child : items) {
        if (composition) set_item_text(child,owner_key,id);
        if (parent_selected) set_item_text(child,parent_key,id);
    }
    if(composition) {
        for(auto* child:items)SetMediaItemSelected(child,false);
        try { separate_members(project,items); }
        catch(...) {
            for(auto* child:items){set_item_text(child,owner_key,owner);SetMediaItemSelected(child,true);}
            DeleteTrackMediaItem(track,item);
            throw;
        }
    }
    clear_scope_selection(project);
    SetOnlyTrackSelected(track);
    SetMediaItemSelected(item,true);
}

#include "composition_index.inc"

auto bake_directory() {
    return std::filesystem::u8path(GetResourcePath())/"ReaMier"/"CompositionProxies";
}

namespace clog=reamier::host::command_log;
using LogLevel=clog::Level;
std::map<ReaProject*,std::string> logged_media_layout;
void log_media_layout(ReaProject* project,const PreparedProject& data,int mp4,int sound_items) {
    int ready=0,pending=0,failed=0;
    for(const auto& asset:data.scene.media) {
        if(asset.state==MediaState::ready) ++ready;
        else if(asset.state==MediaState::preparing) ++pending;
        else ++failed;
    }
    std::ostringstream text;
    text<<(active_scope(project).empty()?"root":"composition")<<" Video tracks="<<data.scene.tracks.size()
        <<" MP4 candidates="<<mp4<<" Sound items not scanned="<<sound_items
        <<" sources ready="<<ready<<" preparing="<<pending<<" unavailable="<<failed;
    auto next=text.str();
    auto& last=logged_media_layout[project];
    if(!data.error.empty()) next+=" snapshot invalid";
    if(last!=next) {
        last=next;
        if(!data.error.empty()) clog::emit(LogLevel::error,"media","snapshot invalid",
            "Project scope or media metadata could not be captured; see Status");
        clog::emit(failed ? LogLevel::warning : LogLevel::info,"media","scope scanned",next);
    }
}
void suspend_thumbnails() noexcept;
void capture_project(ReaProject* project, bool allow_conversion = true, bool refresh_media = false) {
    suspend_thumbnails();
    rv::interrupt_idle();
    auto prepared = std::make_shared<PreparedProject>();
    prepared->revision = ++revision;
    int mp4_candidates=0,sound_items=0;
    try {
        audit_project(project);
        prepared->scene.frame_rate = frame_rate(project);
        const auto [width,height]=composition_canvas(project);
        prepared->scene.width=width;
        prepared->scene.height=height;
        char setting[256]{};
        if (GetProjExtState(project, "ReaMier", "native_background", setting, sizeof(setting)) > 0)
            prepared->native_background = std::strcmp(setting, "0") != 0;
        auto* settings_root = project_root(project);
        auto setting_text=[&](const std::string& key) {
            char value[4096]{};
            if (settings_root) GetProjExtState(settings_root,"ReaMier",key.c_str(),value,sizeof(value));
            return std::string(value);
        };
        auto& scene_data=prepared->scene;
        scene_data.ocio_config=setting_text("ocio_config");
        scene_data.ocio_display=setting_text("ocio_display");
        scene_data.ocio_view=setting_text("ocio_view");
        scene_data.placebo_finish=setting_text("placebo_finish")=="1";
        auto load_profile=[&](const std::string& id) {
            const auto raw=setting_text("working."+id);
            if (raw.empty()) return;
            Working w;
            if (!parse_working(raw,w,id.empty())) throw std::runtime_error("Invalid working profile");
            scene_data.working[id]=w;
        };
        load_profile("");
        const bool allow_auto = !settings_root ||
            GetProjExtState(settings_root,"ReaMier","auto_dissolve",setting,sizeof(setting))<=0 ||
            std::strcmp(setting,"0")!=0;
        const double project_end = GetProjectLength(project);
        prepared->timeline_end=project_end;
        std::map<std::string, PreparationResult> sources;
        std::map<std::string,std::size_t> added_sources;
        std::map<std::string, std::string> track_errors, clip_errors;
        bool any_video = false;
        const int local_tracks=CountTracks(project);
        auto session=workspaces.find(project);
        const bool inspect=session!=workspaces.end() && session->second.used;
        bool foreignLane=false,missingLane=false;
        std::vector<std::string> video_ids;
        for(int i=0;i<local_tracks;++i) {
            auto* t=GetTrack(project,i);
            if(video_track(t)) video_ids.push_back(guid(GetTrackGUID(t)));
        }
        for (int index = 0; index < local_tracks; ++index) {
            const bool convert=allow_conversion;
            auto* native_track = GetTrack(project,index);
            const bool is_video = video_track(native_track);
            if (convert) {
                for (int j = 0; j < CountTrackMediaItems(native_track); ++j)
                    convert_item(GetTrackMediaItem(native_track, j), is_video, prepared->scene.frame_rate);
                park_audio_routing(native_track, is_video);
                if (is_video) { park_native_fx(native_track, nullptr, true); ensure_audio_gate(native_track); }
            }
            if (!is_video) { sound_items+=CountTrackMediaItems(native_track);continue; }
            any_video = true;
            VideoTrack track;
            track.id = guid(GetTrackGUID(native_track));
            if (auto* parent = GetParentTrack(native_track); parent && video_track(parent))
                track.folder = guid(GetTrackGUID(parent));
            track.enabled = GetMediaTrackInfo_Value(native_track, "B_MUTE") == 0;
            track.solo = track_text(native_track, "P_EXT:ReaMier.solo") == "1";
            if (track.enabled) {
                const auto count = prepared->automation.size();
                try { track.effects = capture_effects(native_track, nullptr, *prepared, video_ids, 0, project_end); }
                catch (const std::exception& error) {
                    prepared->automation.resize(count);
                    track_errors[track.id] = "Track " + std::to_string(index + 1) + ": " + error.what();
                }
            }
            std::map<std::string, std::string> item_states;
            std::map<std::string, MediaItem*> native_items;
            std::map<std::string, SourceMapping> stretched;
            const auto lane=track_scope(native_track);
            if(inspect && !lane.empty()) {
                const auto& ws=session->second;
                const bool shown=GetMediaTrackInfo_Value(native_track,"B_SHOWINTCP")!=0;
                if(lane!=ws.active && shown)foreignLane=true;
                if(lane==ws.active && !shown && !ws.pages.at(lane).hidden.count(track.id))missingLane=true;
            }
            std::int64_t order = 0;
            for (int j = 0; j < CountTrackMediaItems(native_track); ++j) {
                auto* item = GetTrackMediaItem(native_track, j);
                if(!lane.empty() && convert && item_text(item,owner_key).empty())
                    set_item_text(item,owner_key,lane);
                auto* take = GetActiveTake(item);
                if (!take) continue;
                auto* source = GetMediaItemTake_Source(take);
                if (!source) continue;
                Clip clip;
                clip.id = item_text(item, "GUID");
                item_states[clip.id] = item_text(item, "P_EXT:ReaMier.visual_state");
                native_items[clip.id] = item;
                clip.take_id = take_text(take, "GUID");
                clip.participant_id = item_text(item, "P_EXT:ReaMier.participant");
                if (clip.participant_id.empty()) clip.participant_id = clip.id;
                const double start = GetMediaItemInfo_Value(item, "D_POSITION");
                const double duration = GetMediaItemInfo_Value(item, "D_LENGTH");
                if (duration <= 0) continue;
                const double rate = GetMediaItemTakeInfo_Value(take, "D_PLAYRATE");
                const double take_offset = GetMediaItemTakeInfo_Value(take, "D_STARTOFFS");
                double section_offset = 0, section_length = 0;
                bool reversed = false;
                std::string filename;
                PreparationResult result;
                double reference_origin = 0;
                const auto reference = take_text(take, "P_EXT:ReaMier.video_reference");
                clip.parent = item_text(item,parent_key);
                const auto keys = item_text(item,keys_key);
                if (!keys.empty()) {
                    const auto values = read_json(keys);
                    if (!values.is_array() || values.size()>200002) throw std::runtime_error("Invalid parent keys");
                    for (const auto& key : values) {
                        const auto at = key.at(0).get<double>();
                        if (!std::isfinite(at)) throw std::runtime_error("Invalid parent timing");
                        clip.parent_keys[at]=key.at(1).get<Affine>();
                    }
                }
                clip.owner = item_text(item,owner_key);
                if(clip.owner.empty())clip.owner=lane;
                const auto layer = take_text(take,layer_key);
                if (!layer.empty()) {
                    try {
                        read_layer(clip,read_json(layer));
                        if (clip.kind==LayerKind::composition) {
                            load_profile(clip.source_id);
                            auto mode=item_text(item,"P_EXT:ReaMier.boundary");
                            if (!mode.empty()) {
                                if (mode.size()!=1 || mode[0]<'0' || mode[0]>'3')
                                    throw std::runtime_error("Invalid instance color transform");
                                clip.boundary=static_cast<Boundary>(mode[0]-'0');
                            }
                        }
                    }
                    catch (const std::exception& error) {
                        clip.kind = LayerKind::controller;
                        clip.source_id = "invalid:" + clip.id;
                        clip_errors[clip.id] = "Invalid layer at " + std::to_string(start) + " s: " + error.what();
                    }
                } else {
                    try {
                        filename = source_path(source, section_offset, section_length, reversed);
                        if (!reference.empty()) {
                            const auto saved = read_json(reference);
                            if (saved.at("schema").get<int>() != 1)
                                throw std::runtime_error("This associated video reference requires a newer ReaMier version");
                            filename = saved.at("path").get<std::string>();
                            reference_origin = saved.at("source_origin").get<double>();
                            if (!std::isfinite(reference_origin) || std::abs(reference_origin) > 1e9) throw std::runtime_error("Invalid associated video source origin");
                        }
                        auto* native = native_video_source(source);
                        const char* type = (native ? native : source)->GetType();
                        if (reference.empty() && (filename.empty() || (type && std::strncmp(type, "MIDI", 4) == 0))) {
                            ++prepared->non_visual_items;
                            continue;
                        }
                        if (filename.empty()) throw std::runtime_error("The associated video path is empty");
                        auto ext=std::filesystem::u8path(filename).extension().u8string();
                        std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
                        if(ext==".mp4" || ext==".m4v") ++mp4_candidates;
                        const auto& preparation_key = filename;
                        auto [entry, inserted] = sources.try_emplace(preparation_key);
                        if (inserted) entry->second = refresh_media ? preparation->retry(filename)
                                                                   : preparation->request(filename);
                        result = entry->second;
                        const auto extension=std::filesystem::u8path(filename).extension().string();
                        if (extension==".exr" || extension==".EXR") result.asset.exr_path=filename;
                        prepared->watched_sources.insert(result.asset.id);
                        const auto proxy=take_text(take,"P_EXT:ReaMier.preview_proxy");
                        if (!proxy.empty() && proxy!=filename && result.asset.state==MediaState::ready) {
                            try {
                                const auto alt=preparation->request(proxy);
                                prepared->watched_sources.insert(alt.asset.id);
                                const auto& a=alt.asset;
                                const auto& m=result.asset;
                                if (!alt.audio_only && a.state==MediaState::ready && !a.id.empty() &&
                                    a.frame_rate==m.frame_rate && a.normalization_start==m.normalization_start &&
                                    a.normalized_frame_count==m.normalized_frame_count &&
                                    a.logical_extent==m.logical_extent && a.is_still_image==m.is_still_image &&
                                    std::int64_t(a.width)*m.height==std::int64_t(m.width)*a.height) {
                                    if (added_sources.emplace(a.id,prepared->scene.media.size()).second) prepared->scene.media.push_back(a);
                                    prepared->proxies[clip.id]=a.id;
                                }
                            } catch (const std::exception&) {
                                // An optional preview file must never invalidate the master.
                            }
                        }
                    } catch (const std::exception& error) {
                        result.asset.id = "unavailable:" + clip.id;
                        result.asset.state = MediaState::failed;
                        result.error = std::string(error.what()) + (reference.empty() ? "" :
                            ". Use Clear original video association or select the original again.");
                        filename = "Item at " + std::to_string(start) + " s";
                        reference_origin = section_offset = section_length = 0;
                        reversed = false;
                    }
                    if (result.audio_only && reference.empty()) {
                        ++prepared->non_visual_items;
                        continue;
                    }
                    if (result.audio_only) result.error = "Associated file contains no video";
                    if (!result.error.empty()) {
                        if(!result.loading || result.audio_only) {
                            result.loading=std::make_shared<source_loading::Job>();
                            result.loading->stage.store(source_loading::Stage::failed);
                        }
                        prepared->media_errors[result.asset.id] =
                            "Unavailable video: " + filename + ": " + result.error.substr(0, 1024);
                    }
                    if(result.loading) prepared->source_loading_jobs.emplace(result.asset.id,result.loading);
                    clip.source_id = result.asset.id;
                    const auto indexOf=added_sources.emplace(clip.source_id,prepared->scene.media.size());
                    if (indexOf.second) prepared->scene.media.push_back(result.asset);
                    if(result.asset.direct_original && !result.asset.is_still_image &&
                       result.asset.state==MediaState::ready && !result.asset.original_file_identity.empty()) {
                        auto& entries=prepared->thumbs;
                        if(entries.empty() || entries.back().track!=index)
                            entries.push_back({index,prepared->scene.tracks.size(),{}});
                        auto& items=entries.back().items;
                        const double end=start+duration;
                        const double latest=items.empty()?end:rm_workspace::thumbnail_prefix(items.back().maxEnd,end);
                        items.push_back({j,track.clips.size(),indexOf.first->second,start,latest,{}});
                    }
                }
                clip.range = {Time::from_seconds(start), Time::from_seconds(start + duration)};
                clip.mapping.timeline_origin = clip.range.start;
                clip.mapping.source_origin = Time::from_seconds(reference_origin + section_offset + (reversed ? section_length - take_offset : take_offset));
                if (reversed) clip.mapping.source_origin = clip.mapping.source_origin - Time(1, 1000000000);
                clip.mapping.rate = Rational::from_seconds(reversed ? -rate : rate);
                if (GetMediaItemInfo_Value(item, "B_LOOPSRC") != 0 && section_length > 0)
                    clip.mapping.loop_range = TimeRange{Time::from_seconds(reference_origin + section_offset), Time::from_seconds(reference_origin + section_offset + section_length)};
                // Marker coordinates are take seconds (before project playrate)
                // and absolute source seconds. Re-read them after native edits,
                // independent of the persisted affine split reconciliation.
                const int count = GetTakeNumStretchMarkers(take);
                if (count > 0 && rate > 0) {
                    auto& map = stretched[clip.id];
                    map = clip.mapping;
                    for (int k = 0; k < count; ++k) {
                        double pos = 0, src = 0;
                        if (GetTakeStretchMarker(take, k, &pos, &src) < 0) continue;
                        const auto timeline = Time::from_seconds(start + pos / rate);
                        const auto offset = Time::from_seconds(reversed ? take_offset - src : src - take_offset);
                        const auto slope = std::clamp(GetTakeStretchMarkerSlope(take, k), -1., 1.);
                        if (!map.markers.empty() && timeline <= map.markers.back().timeline) continue;
                        map.markers.push_back({timeline, map.source_origin + offset, slope});
                    }
                    if (!map.markers.empty() && map.markers.front().timeline > clip.range.start)
                        map.markers.insert(map.markers.begin(), {clip.range.start, map.source_origin, 0});
                }
                clip.stack_order = order++;
                clip.enabled = GetMediaItemInfo_Value(item, "B_MUTE") == 0;
                clip.opacity = std::clamp(GetMediaItemInfo_Value(item, "D_VOL"), 0.0, 1.0);
                const double fade_in = GetMediaItemInfo_Value(item, "D_FADEINLEN");
                const double fade_out = GetMediaItemInfo_Value(item, "D_FADEOUTLEN");
                if (fade_in > 0) clip.fade_in = TimeRange{clip.range.start, Time::from_seconds(start + fade_in)};
                if (fade_out > 0) clip.fade_out = TimeRange{Time::from_seconds(start + duration - fade_out), clip.range.end};
                clip.in_curve = {GetMediaItemInfo_Value(item, "D_FADEINDIR_NEW"), GetMediaItemInfo_Value(item, "D_FADEINDIR2_NEW")};
                clip.out_curve = {GetMediaItemInfo_Value(item, "D_FADEOUTDIR_NEW"), GetMediaItemInfo_Value(item, "D_FADEOUTDIR2_NEW")};
                track.clips.push_back(std::move(clip));
            }
            const auto track_state = track_text(native_track, "P_EXT:ReaMier.transitions");
            const auto reconciled = reconcile_edits(track, item_states, track_state);
            for (auto& d : track.dissolves)
                d.enabled = transition_enabled(d.automatic,d.enabled,allow_auto);
            if (convert) {
                SplitControls copiedControls;
                repair_split_take_fx(reconciled.new_split_children,native_items,&copiedControls);
                for(const auto& split:reconciled.new_split_children) {
                    auto* parent=GetActiveTake(native_items.at(split.parent_item_id));
                    auto* child=GetActiveTake(native_items.at(split.child_item_id));
                    const auto& copies=copiedControls[split.child_take_id];
                    const auto parentRemap=take_text(parent,remap_key);
                    const auto childRemap=take_text(child,remap_key);
                    if(!parentRemap.empty() && (childRemap.empty() || childRemap==parentRemap)) {
                        const auto mapped=video::split_control(parentRemap,copies);
                        if(mapped!=childRemap) {
                            set_take_text(child,remap_key,mapped);
                            if(take_text(child,remap_key)!=mapped) throw std::runtime_error("Cannot rebind Time Remap");
                        }
                    }
                    const auto original=take_text(parent,stack_key);
                    const auto copied=take_text(child,stack_key);
                    if(original.empty() || (!copied.empty() && copied!=original)) continue;
                    auto entries=video::parse(original);
                    for(auto& entry:entries) for(auto& param:entry.params) {
                        auto& bridge=param.second.bridge;
                        bridge=video::split_control(bridge,copies);
                    }
                    const auto rebased=video::shifted(entries,split.envelope_time_delta.to_double());
                    set_take_text(child,stack_key,rebased);
                    if(take_text(child,stack_key)!=rebased) throw std::runtime_error("Cannot rebase video keys");
                }
            }
            auto* thumbnails=prepared->thumbs.empty() || prepared->thumbs.back().track!=index ?
                nullptr : &prepared->thumbs.back().items;
            std::size_t nextThumb=0;
            for (auto& clip : track.clips) {
                auto* thumb=thumbnails && nextThumb<thumbnails->size() &&
                    &clip==&track.clips[(*thumbnails)[nextThumb].clip] ? &(*thumbnails)[nextThumb++] : nullptr;
                auto* item = native_items.at(clip.id);
                if (auto it = stretched.find(clip.id); it != stretched.end())
                    clip.mapping = std::move(it->second);
                auto* take = GetActiveTake(item);
                const auto start = GetMediaItemInfo_Value(item, "D_POSITION");
                const auto duration = GetMediaItemInfo_Value(item, "D_LENGTH");
                const auto rate = GetMediaItemTakeInfo_Value(take, "D_PLAYRATE");
                if ((!clip.enabled || !track.enabled) && clip.kind != LayerKind::controller) continue;
                const auto count = prepared->automation.size();
                try {
                    clip.effects = capture_effects(nullptr, take, *prepared, video_ids, start, start + duration, rate);
                    const auto plugin=take_text(take,"P_EXT:ReaMier.openfx");
                    if (!plugin.empty()) {
                        if (plugin.rfind("openfx.",0)!=0) throw std::runtime_error("Invalid OpenFX service");
                        Effect filter;
                        filter.id=clip.take_id+"|openfx";
                        filter.service=plugin;
                        clip.effects.push_back(std::move(filter));
                    }
                    auto decay=take_text(take,"P_EXT:ReaMier.feedback");
                    if(!decay.empty() && clip.kind!=LayerKind::adjustment && clip.kind!=LayerKind::controller){
                        Effect fx;
                        fx.id=clip.take_id+"|feedback";
                        fx.service="reamier.feedback";
                        fx.parameters["decay"]=read_json(decay).get<double>();
                        clip.effects.push_back(std::move(fx));
                    }
                    if (clip.kind == LayerKind::adjustment) {
                        const auto data = read_json(take_text(take,layer_key));
                        const auto mask = data.value("mask_fx",std::string{});
                        if (!mask.empty()) {
                            auto fx = std::find_if(clip.effects.begin(),clip.effects.end(),[&](const auto& entry) {
                                return entry.id == clip.take_id + "|" + mask && entry.service == "reamier.transform";
                            });
                            if (fx != clip.effects.end()) {
                                std::rotate(clip.effects.begin(),fx,fx+1);
                                clip.mask_transform = true;
                            }
                        }
                    }
                }
                catch (const std::exception& error) {
                    prepared->automation.resize(count);
                    clip_errors[clip.id] = "Item at " + std::to_string(start) + " s: " + error.what();
                }
                if(thumb)for(auto k=count;k<prepared->automation.size();++k)
                    if(prepared->automation[k].parameter_id=="source_time"){thumb->remap=k;break;}
            }
            if (convert) {
                remember_take_fx(native_items);
                for (const auto& state : reconciled.item_state)
                    if (item_states[state.first] != state.second)
                        set_item_text(native_items.at(state.first), "P_EXT:ReaMier.visual_state", state.second);
                if (track_state != reconciled.track_state)
                    set_track_text(native_track, "P_EXT:ReaMier.transitions", reconciled.track_state);
            }
            prepared->scene.tracks.push_back(std::move(track));
        }
        if (any_video && allow_conversion) ensure_master(project);
        if (!any_video) prepared->native_background = true;
        // Native deletion and moving a parent to Sound can leave an orphan.
        // Detach only in this preview. Undo can restore the original GUID.
        std::map<std::string,std::string> owners;
        for (const auto& track : prepared->scene.tracks)
            for (const auto& clip : track.clips) owners.emplace(clip.id,clip.owner);
        for (auto& track : prepared->scene.tracks) for (auto& clip : track.clips) {
            if (clip.parent.empty()) continue;
            const auto found = owners.find(clip.parent);
            if (found != owners.end() && found->second == clip.owner) continue;
            if (prepared->export_error.empty())
                prepared->export_error = "Missing or out-of-scope parent on " + clip.id + ". Clear or repair the parent.";
            clip.parent.clear();
        }
        validate_scene(prepared->scene);
        for (auto& track : prepared->scene.tracks) {
            if (!visible_track(prepared->scene,track)) continue;
            if (track_errors.count(track.id)) {
                if (prepared->export_error.empty()) prepared->export_error = track_errors.at(track.id);
                for (auto& clip : track.clips) clip.enabled = false;
            }
            for (auto& clip : track.clips) if (clip_errors.count(clip.id)) {
                if (prepared->export_error.empty()) prepared->export_error = clip_errors.at(clip.id);
                clip.enabled = false;
            }
        }
        BakeMap bakes;
        for(const auto& tr:scene_data.tracks) for(const auto& c:tr.clips) {
            if(c.kind!=LayerKind::composition || bakes.count(c.source_id)) continue;
            auto value=setting_text("bake."+c.source_id);
            if(value.empty()) continue;
            try {
                auto cfg=read_json(value);
                auto token=cfg.at("folder").get<std::string>();
                int scale=cfg.at("scale").get<int>();
                auto work=scene_data.profile(c.source_id);
                if(token.empty() || token.find_first_not_of("0123456789")!=std::string::npos ||
                   (scale!=1 && scale!=2 && scale!=4) || cfg.value("space",1)!=work.space || cfg.value("depth",1)!=work.depth ||
                   cfg.at("width")!=scene_data.width || cfg.at("height")!=scene_data.height) continue;
                CompBake b;
                b.folder=bake_directory()/token;
                b.scale=scale; b.width=(scene_data.width+scale-1)/scale; b.height=(scene_data.height+scale-1)/scale;
                b.fps=scene_data.frame_rate; b.start=c.composition_start; b.length=c.composition_length;
                b.master=cfg.at("master").get<bool>(); b.depth=work.depth; b.space=work.space;
                b.enabled=cfg.at("enabled").get<bool>();
                bakes.emplace(c.source_id,b);
            } catch(const std::exception&) { /* Optional proxy, keep source available. */ }
        }
        // Include automation samples, not project revision counters that reset on reopen.
        detail::HistoryKey curves;
        for(const auto& curve:prepared->automation) {
            curves.fields(curve.effect_id,curve.parameter_id,curve.first_frame,bool(curve.values));
            if(curve.values) {
                curves.add(curve.values->size());
                curves.bytes(curve.values->data(),curve.values->size()*sizeof(double));
            }
        }
        scene_data.automation_key=curves.str();
        prepared->preview_float=float_reader(bakes,true);
        prepared->export_float=float_reader(bakes,false);
        prepared->preview_bake=bake_reader(bakes,true);
        prepared->export_bake=bake_reader(bakes,false);
        // A track-only native undo may bypass project-config callbacks.
        // Detect a restored foreign lane as part of the existing scene scan.
        if(inspect && (foreignLane || (refresh_media && missingLane)))
            session->second.restore=true;
        prepared->isolate_unavailable_media();
        if (!prepared->export_error.empty()) worker->error(project, prepared->export_error);
    } catch (const std::exception& error) {
        prepared->error = error.what();
        worker->error(project, prepared->error);
    }
    log_media_layout(project,*prepared,mp4_candidates,sound_items);
    worker->publish(project, prepared);
    watches_dirty = true;
    observed_changes[project] = GetProjectStateChangeCount(project);
}

bool ready_for_render(const std::shared_ptr<const PreparedProject>& snapshot) {
    return snapshot && snapshot->ready();
}

void begin_render_preparation(ReaProject* project, int command, int flag) {
    worker->clear_error(project);
    capture_project(project, true, true);
    pending_render = PendingRender{project, command, flag};
}


const Clip& lookup_clip(const Scene& scene, const std::string& id) {
    for (const auto& track : scene.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == id) return clip;
    throw std::runtime_error("Select visible video sources or generated layers");
}

// Preflight against the same canonical mapping used by the renderer. This
// includes native playrate, stretch markers, SECTION, reverse, association
// offsets, source loops and the split/move reconciliation.
void add_time_remap(ReaProject* project) {
    std::vector<MediaItem*> items;
    for (int i=0; i<CountSelectedMediaItems(project); ++i) {
        auto* item = GetSelectedMediaItem(project,i);
        auto* take = GetActiveTake(item);
        if (!take || !video_track(GetMediaItemTrack(item))) continue;
        const auto layer = take_text(take,layer_key);
        if (!layer.empty() && read_json(layer).value("kind",std::string{}) != "composition") continue;
        items.push_back(item);
    }
    if (items.empty()) throw std::runtime_error("Select video media or a composition first");

    auto existing = [](MediaItem_Take* take) {
        for (int fx=0; fx<TakeFX_GetCount(take); ++fx)
            if (remap_control(take,fx)) return fx;
        return -1;
    };
    // Opening an existing control must never rewrite the user's keys.
    if (std::all_of(items.begin(),items.end(),[&](auto* item) {
            return existing(GetActiveTake(item)) >= 0;
        })) {
        for (auto* item : items) {
            auto* take=GetActiveTake(item);
            TakeFX_Show(take,existing(take),3);
        }
        return;
    }
    capture_project(project);
    const auto prepared = worker->snapshot(project);
    if (!prepared || !prepared->error.empty())
        throw std::runtime_error("Cannot project native video timing: " +
                                 (prepared ? prepared->error : std::string("project snapshot unavailable")));

    struct Plan {
        MediaItem_Take* take;
        std::vector<std::pair<double,double>> points; // take-local seconds, source seconds
    };
    std::vector<Plan> plans;
    std::size_t samples = 0;
    for (const auto& curve : prepared->automation)
        if (curve.values) samples += curve.values->size();
    const auto fps = prepared->scene.frame_rate;
    for (auto* item : items) {
        auto* take = GetActiveTake(item);
        if (!take) throw std::runtime_error("The selected take disappeared");
        if (existing(take) >= 0) continue;
        const auto& clip = lookup_clip(prepared->scene,item_text(item,"GUID"));
        if (clip.source_id.rfind("unavailable:",0)==0)
            throw std::runtime_error("Cannot project an invalid video reference");
        const double start = GetMediaItemInfo_Value(item,"D_POSITION");
        const double duration = GetMediaItemInfo_Value(item,"D_LENGTH");
        const double rate = GetMediaItemTakeInfo_Value(take,"D_PLAYRATE");
        const double span = duration * rate;
        if (!(std::isfinite(span) && span > 0))
            throw std::runtime_error("Time Remap requires a positive take duration");
        const auto window = automation_window(start,start+duration,fps.to_double());
        samples += static_cast<std::size_t>(window.second-window.first+1);
        if (samples > maximum_automation_samples)
            throw std::runtime_error("Time Remap would exceed the project automation sample budget");
        const auto keys = project_time_remap(clip,fps);
        Plan plan{take,{}};
        plan.points.reserve(keys.size());
        for (const auto& key : keys) {
            const double local = key.timeline == clip.range.start ? 0. :
                key.timeline == clip.range.end ? span : (key.timeline.to_double()-start)*rate;
            if (!std::isfinite(local) || local < 0 || local > span ||
                (!plan.points.empty() && local <= plan.points.back().first))
                throw std::runtime_error("Cannot represent the projected key times in the native take envelope");
            plan.points.emplace_back(local,key.source.to_double());
        }
        plans.push_back(std::move(plan));
    }

    struct Added { MediaItem_Take* take; int index; std::string previous; };
    std::vector<Added> added;
    added.reserve(plans.size());
    try {
        for (const auto& plan : plans) {
            int fx = TakeFX_AddByName(plan.take,REAMIER_PLUGIN_CONTROL,-1);
            if (fx < 0) fx = TakeFX_AddByName(plan.take,"JS: ReaMier Video Control",-1);
            if (fx < 0) throw std::runtime_error("Install the ReaMier Video Control JSFX");
            added.push_back({plan.take,fx,take_text(plan.take,remap_key)});
            set_take_text(plan.take,remap_key,guid(TakeFX_GetFXGUID(plan.take,fx)));
            if(!remap_control(plan.take,fx)) throw std::runtime_error("Could not bind Time Remap");
            auto* env = TakeFX_GetEnvelope(plan.take,fx,seconds_slot,true);
            double low=0, high=0;
            TakeFX_GetParam(plan.take,fx,seconds_slot,&low,&high);
            if (!env || !(high > low) ||
                !DeleteEnvelopePointRange(env,-1.,plan.points.back().first+1.))
                throw std::runtime_error("Could not initialize Time Remap envelope");
            const int scaling = GetEnvelopeScalingMode(env);
            bool no_sort = true;
            for (const auto& point : plan.points) {
                const double raw = low + (high-low)*(point.second/time_remap_max_seconds);
                const double value = ScaleToEnvelopeMode(scaling,raw);
                if (!InsertEnvelopePoint(env,point.first,value,0,0,false,&no_sort))
                    throw std::runtime_error("Could not insert a projected Time Remap key");
            }
            if (!Envelope_SortPoints(env))
                throw std::runtime_error("Could not sort projected Time Remap keys");
        }
    } catch (...) {
        bool restored = true;
        for (auto it=added.rbegin(); it!=added.rend(); ++it) {
            set_take_text(it->take,remap_key,it->previous);
            if (!TakeFX_Delete(it->take,it->index) || take_text(it->take,remap_key)!=it->previous) restored = false;
        }
        if (!restored) throw std::runtime_error("Time Remap rollback failed; undo the action");
        throw;
    }
}

void update_parent(ReaProject* project, bool attach, bool bake) {
    auto items = video_selection(project);
    if (items.size() < (attach ? 2u : 1u)) throw std::runtime_error("Select Video items first");
    capture_project(project);
    auto prepared = worker->snapshot(project);
    if (!prepared || !prepared->error.empty()) throw std::runtime_error("Cannot read project transforms");
    Scene scene = prepared->scene;
    const auto fps = scene.frame_rate.to_double();
    scene.animation = [&](const std::string& id,const std::string& key,Time at) -> std::optional<double> {
        for (const auto& sample : prepared->automation)
            if (sample.effect_id == id && sample.parameter_id == key) return sample.sample(at.to_double()*fps);
        return std::nullopt;
    };
    std::string parent;
    if (attach) {
        auto candidate = items.begin();
        int nulls = 0;
        for (auto it=items.begin(); it!=items.end(); ++it) {
            if (lookup_clip(scene,item_text(*it,"GUID")).kind == LayerKind::controller) {
                ++nulls;
                candidate = it;
            }
        }
        if (nulls != 1) candidate = items.begin();
        parent = item_text(*candidate,"GUID");
        items.erase(candidate);
    }
    const auto cursor = Time::from_seconds(GetCursorPositionEx(project));
    std::vector<std::string> changes;
    for (auto* item : items) {
        auto clip = lookup_clip(scene,item_text(item,"GUID"));
        if (attach && lookup_clip(scene,parent).owner != clip.owner)
            throw std::runtime_error("Select items in one composition");
        for (auto id=parent; !id.empty(); id=lookup_clip(scene,id).parent)
            if (id==clip.id) throw std::runtime_error("Parent cycle");
        Json keys = Json::array();
        auto save = [&](Time at, const Affine& matrix) {
            keys.push_back({parent_key_time(clip,at),matrix});
        };
        if (bake) {
            const auto start = (clip.range.start*scene.frame_rate).floor();
            const auto end = (clip.range.end*scene.frame_rate).floor();
            if (end-start > 200000) throw std::runtime_error("Split this item before baking more than 200000 frames");
            save(clip.range.start,parent_matrix(scene,clip,clip.range.start));
            for (auto i=start+1; i<=end; ++i) {
                const auto at = frame_time(i,scene.frame_rate);
                if (at < clip.range.end) save(at,parent_matrix(scene,clip,at));
            }
            save(clip.range.end,parent_matrix(scene,clip,clip.range.end));
        } else {
            const auto prior_keys = clip.parent_keys;
            clip.parent_keys.clear();
            const auto old = parent_matrix(scene,clip,cursor);
            clip.parent = parent;
            const auto compensation = compose(old,inverse(parent_matrix(scene,clip,cursor)));
            if (prior_keys.empty()) save(cursor,compensation);
            for (const auto& key : prior_keys) keys.push_back({key.first,compose(key.second,compensation)});
        }
        changes.push_back(keys.dump());
    }
    for (std::size_t i=0; i<items.size(); ++i) {
        set_item_text(items[i],keys_key,changes[i]);
        set_item_text(items[i],parent_key,parent);
    }
}
std::string new_id() {
    GUID value{};
    genGuid(&value);
    return guid(&value);
}

std::string item_chunk(MediaItem* item) {
    std::vector<char> buffer(65536);
    while (buffer.size() <= 32*1024*1024) {
        if (GetItemStateChunk(item,buffer.data(),static_cast<int>(buffer.size()),false) &&
            buffer[0] && std::strlen(buffer.data())+1 < buffer.size()) return buffer.data();
        buffer.resize(buffer.size()*2);
    }
    throw std::runtime_error("Item too large for the native state API");
}

std::vector<MediaItem*> members_of(ReaProject* project,const std::string& source) {
    std::vector<MediaItem*> result;
    for (int t=0; t<CountTracks(project); ++t) {
        auto* track = GetTrack(project,t);
        if (!video_track(track)) continue;
        for (int i=0; i<CountTrackMediaItems(track); ++i) {
            auto* item = GetTrackMediaItem(track,i);
            if (item_text(item,owner_key)==source) result.push_back(item);
        }
    }
    return result;
}

// Follow nested references once even when several items share a child.
std::vector<MediaItem*> composition_tree(ReaProject* project, const std::string& root) {
    std::vector<MediaItem*> tree;
    std::vector<std::string> pending{root};
    std::set<std::string> visited;
    while (!pending.empty()) {
        auto source=pending.back();
        pending.pop_back();
        if (!visited.insert(source).second) continue;
        auto items=members_of(project,source);
        for (auto* item : items) {
            tree.push_back(item);
            for (int i=0; i<CountTakes(item); ++i) {
                auto data=read_json(take_text(GetTake(item,i),layer_key));
                if (data.value("kind","")=="composition") pending.push_back(data.at("source").get<std::string>());
            }
        }
    }
    return tree;
}

using TrackMap = std::map<MediaTrack*,MediaTrack*>;

// Allocate the complete copy before switching any existing references.
struct Copies {
    std::vector<MediaItem*> staged;
    bool committed = false;
    ~Copies() {
        if (!committed) for (auto* item : staged) DeleteTrackMediaItem(GetMediaItemTrack(item),item);
    }
    void clone(const std::vector<MediaItem*>& members,const std::string& from,const std::string& owner,const TrackMap& tracks,bool fork=false) {
        std::map<std::string,std::string> remap;
        for (auto* item : members) {
            const auto scope=item_text(item,owner_key);
            if (fork && scope!=from) remap.emplace(scope,new_id());
            remap.emplace(item_text(item,"GUID"),new_id());
            for (int i=0; i<CountTakes(item); ++i) remap[take_text(GetTake(item,i),"GUID")]=new_id();
        }
        remap.erase("");
        for (auto* item : members) {
            auto chunk = item_chunk(item);
            for (const auto& entry : remap) {
                std::size_t pos=0;
                while ((pos=chunk.find(entry.first,pos))!=std::string::npos) {
                    chunk.replace(pos,entry.first.size(),entry.second);
                    pos+=entry.second.size();
                }
            }
            auto* dest = tracks.at(GetMediaItemTrack(item));
            auto* copy = AddMediaItemToTrack(dest);
            if (!copy) throw std::runtime_error("Cannot create item copy");
            staged.push_back(copy);
            if (!SetItemStateChunk(copy,chunk.c_str(),false) ||
                item_text(copy,"GUID")!=remap.at(item_text(item,"GUID")))
                throw std::runtime_error("Failed to restore item identity");
            const auto scope=item_text(item,owner_key);
            set_item_text(copy,owner_key,scope==from ? owner : fork ? remap.at(scope) : scope);
            // Legacy source IDs may coincide with the original item GUID.
            if (!fork) for (int i=0;i<CountTakes(item);++i) {
                auto raw=take_text(GetTake(item,i),layer_key);
                if (!raw.empty()) set_take_text(GetTake(copy,i),layer_key,raw);
            }
            SetMediaItemSelected(copy,false);
        }
    }
};

bool project_open(ReaProject* project) {
    for (int i=0;; ++i) {
        auto* candidate=EnumProjects(i,nullptr,0);
        if (!candidate) return false;
        if (candidate==project) return true;
    }
}

int ui_scale=100;
const char* appearance_state();
#include "host_theme.inc"
void cancel_scope_gestures();
#include "workspace.inc"
#include "native_tabs.inc"
namespace native_toolbar { unsigned refresh(); }
#include "project_commands.inc"

// Only the native Viewer sees a scrub. The worker owns the temporary scene.
rv::ViewerInput viewer_input;

template<class SceneType>
auto scrub_effects(SceneType& scene,const rv::ScrubRequest& r) -> decltype(&scene.tracks.front().effects) {
    for(auto& track:scene.tracks) {
        if(r.type=="track" && track.id==r.id && r.owner==track.id) return &track.effects;
        if(r.type=="clip") for(auto& clip:track.clips)
            if(clip.owner==scene.bake_owner && clip.id==r.id && clip.take_id==r.owner) return &clip.effects;
    }
    return nullptr;
}

struct ScrubTarget {
    double low,high;
    std::optional<Effect> insert;
};
std::optional<ScrubTarget> scrub_target(const Scene& scene,const rv::ScrubRequest& r,bool direct) {
    std::string service;
    const auto defs=schema(r.plugin,service);
    const auto def=std::find_if(defs.begin(),defs.end(),[&](const auto& d){return r.key==d.key;});
    if(def==defs.end() || r.value<def->minimum || r.value>def->maximum ||
       (direct && (def->discrete || def->hold))) return {};
    const auto* effects=scrub_effects(scene,r);
    if(!effects) return {};
    const auto target=r.owner+"|"+r.instance;
    const auto found=std::find_if(effects->begin(),effects->end(),[&](const Effect& e){return e.id==target;});
    ScrubTarget result{def->minimum,def->maximum,{}};
    if(r.instance=="-") {
        if(found!=effects->end() || (r.plugin!="reamier.transform" && r.plugin!="reamier.opacity")) return {};
        auto& fx=result.insert.emplace();
        fx.id=target;
        fx.service=service;
        for(const auto& d:defs)
            fx.parameters[d.key]=d.minimum>0 || std::string_view(d.key)=="value" ? 1 : 0;
    } else if(found==effects->end() || found->service!=service ||
              !found->parameters.count(r.key)) return {};
    return result;
}

bool viewer_scrub(const char* wire) noexcept {
    // Empty input also revokes an outstanding worker immediately on Escape,
    // release or script shutdown, without waiting for the next host timer.
    auto reject=[] {viewer_input.clear();return false;};
    if(!wire || !*wire) {viewer_input.clear();return wire!=nullptr;}
    try {
        auto request=rv::parse_scrub(wire,true);
        auto* editor=EnumProjects(-1,nullptr,0);
        if(!request || !worker || !editor || !rv::active() || audio_workspace ||
           pending_render || in_native_render_command || GetCurrentProjectInLoadSave() ||
           request->state!=GetProjectStateChangeCount(editor)) return reject();
        const auto state=GetPlayStateEx(editor);
        if((state&5) && state!=1)return reject();
        request->playing=state==1;
        const auto route=std::atomic_load(&preview_route);
        if(route && route->editor==editor) return reject();
        if(viewer_input.renew(editor,*request)) return true;
        const auto source=viewer_source(editor);
        if(!source) return reject();
        auto target=scrub_target(source->scene,*request,true);
        if(!target) return reject();
        return viewer_input.update(editor,source,std::move(*request),target->low,target->high,
                                   std::move(target->insert));
    } catch(...) {return reject();}
}
void* viewer_scrub_vararg(void** args,int count) {
    return reinterpret_cast<void*>(intptr_t(count==1 && viewer_scrub(static_cast<const char*>(args[0]))));
}

// Discrete and middle-button ladder values arrive through ExtState.
// They share the same transient worker, without linear extrapolation or a
// whole-project clone on the REAPER timer.
std::shared_ptr<rv::Scrub> panel_scrub(ReaProject* editor,
    const std::shared_ptr<const PreparedProject>& source,bool safe,bool playing) {
    static rv::ViewerInput stepped;
    static std::string lastPulse;
    if(!safe || !source) {
        viewer_input.clear();stepped.clear();
        return {};
    }
    const auto state=GetProjectStateChangeCount(editor);
    if(auto direct=viewer_input.session(editor,state,source,playing)) {
        stepped.clear();
        return direct;
    }
    const auto* raw=GetExtState("ReaMier.Controls","scrub");
    auto request=rv::parse_scrub(raw,false);
    if(request && rm_workspace::show_scrub(safe,state==request->state,std::isfinite(request->value))) {
        // Only the Lua loop may extend the lease. A stopped script can
        // leave the last ExtState value readable by every host tick.
        std::string pulse=raw;
        if(const auto* beat=GetExtState("ReaMier.Controls","scrubPulse"))pulse+=std::string("|")+beat;
        request->playing=playing;
        auto current=stepped.session(editor,state,source,playing);
        if(pulse==lastPulse)return current;
        lastPulse=std::move(pulse);
        if(current && stepped.renew(editor,*request))return current;
        auto target=scrub_target(source->scene,*request,false);
        if(target && stepped.update(editor,source,std::move(*request),target->low,target->high,
                                    std::move(target->insert)))
            return stepped.session(editor,state,source,playing);
    }
    stepped.clear();lastPulse.clear();
    return {};
}

void update_notice(const std::string& text) {
    ShowMessageBox(text.c_str(),"ReaMier updates",0);
}
#ifdef _WIN32
reamier::update::Updater& release_updater() {
    static reamier::update::Updater updater;
    return updater;
}
#endif
struct ViewerPick { ReaProject* project; int revision; double cursor; std::string token; };
std::optional<ViewerPick> viewer_pick;
bool begin_viewer_pick(ReaProject* project,const char* token) {
    if(!project || project!=EnumProjects(-1,nullptr,0) || !rv::active() || audio_workspace ||
       (GetPlayStateEx(project)&5) || !token) return false;
    const std::string value(token);
    if(value.empty() || value.size()>64 || !std::all_of(value.begin(),value.end(),[](char c) {
        return (c>='0' && c<='9') || (c>='A' && c<='Z') || (c>='a' && c<='z') || c=='{' || c=='}' || c=='-' || c=='_';
    })) return false;
    const auto route=std::atomic_load(&preview_route);
    if(route && route->editor==project) return false;
    const double cursor=GetCursorPositionEx(project);
    if(!std::isfinite(cursor)) return false;
    viewer_pick=ViewerPick{project,GetProjectStateChangeCount(project),cursor,value};
    SetExtState("ReaMier.Controls","viewerPickReply","",false);
    SetExtState("ReaMier.Controls","viewerPick",value.c_str(),false);
    return true;
}
void finish_viewer_pick(const std::string& result) {
    if(!viewer_pick) return;
    const auto reply=viewer_pick->token+" "+result;
    SetExtState("ReaMier.Controls","viewerPickReply",reply.c_str(),false);
    SetExtState("ReaMier.Controls","viewerPick","",false);
    viewer_pick.reset();
}
ruler::Overlay ruler_bar;
bool show_ruler_bar=true;
void cancel_scope_gestures(){
    viewer_input.clear();
    if(viewer_pick)finish_viewer_pick("cancel");
    rv::interrupt_idle();
}
#include "thumbnail_overlay.inc"
void suspend_thumbnails() noexcept {item_pictures::overlay.suspend();}
void update_ruler() noexcept;
void timer() {
    if (in_update || !worker || !preparation) return;
    // A popup may pump messages. Resolve requests before taking any project
    // snapshots, so a nested timer can still service playback and the Viewer.
    try { native_tabs::dispatch(); }
    catch(const std::exception& e) {worker->error(EnumProjects(-1,nullptr,0),e.what());}
    in_update = true;
#ifdef _WIN32
    release_updater().poll([](const std::string& text) {
        return ShowMessageBox(text.c_str(),"ReaMier updates",4)==6;
    },update_notice);
#endif
    if(!rv::active()) {viewer_input.clear();rv::scoped_view(nullptr,"");}
    const auto generation = preparation->generation();
    // All REAPER observations stay on this timer. Background tabs can
    // continue playing or recording when the active editor is stopped.
    rv::IdleInput idle{};
    idle.busy=pending_render.has_value() || in_native_render_command || GetCurrentProjectInLoadSave();
    bool playback_safe=!idle.busy;
    if(idle.busy || GetCapture())suspend_thumbnails();
    auto* const foreground=EnumProjects(-1,nullptr,0);
    bool other_playing=false;
    const bool loading=GetCurrentProjectInLoadSave()!=nullptr;
    static std::set<ReaProject*> deferred;
    std::set<ReaProject*> live;
    for (int index = 0;; ++index) {
        auto* project = EnumProjects(index, nullptr, 0);
        if (!project) break;
        live.insert(project);
        const auto state=GetPlayStateEx(project);
        if(state&5){idle.busy=true;suspend_thumbnails();}
        if((state&5) && project!=foreground)other_playing=true;
        if(state&4)playback_safe=false;
        // The timer must not convert media or repair routing while recording.
        // Coalesce all project and preparation changes into one later capture.
        if(!rm_tabs::capture_allowed(loading,state&4)) {deferred.insert(project);continue;}
        const int changed = GetProjectStateChangeCount(project);
        if (deferred.erase(project) || observed_changes.find(project) == observed_changes.end() || observed_changes[project] != changed || generation != preparation_generation) {
            capture_project(project);
        }
    }
    for(auto it=deferred.begin();it!=deferred.end();)
        if(!live.count(*it))it=deferred.erase(it);else ++it;
    for (auto it = observed_changes.begin(); it != observed_changes.end();) {
        if (!live.count(it->first)) { watches_dirty = true; worker->forget(it->first); logged_media_layout.erase(it->first); it = observed_changes.erase(it); }
        else ++it;
    }
    try {
        if(!idle.busy && !GetCapture())refresh_theme(false);
        clean_workspaces(live);
        const unsigned checks=native_toolbar::refresh();
        if(!GetCurrentProjectInLoadSave())native_tabs::refresh(checks);
    } catch(const std::exception& error) {worker->error(EnumProjects(-1,nullptr,0),error.what());}
    if(viewer_pick) {
        auto* editor=EnumProjects(-1,nullptr,0);
        const auto* token=GetExtState("ReaMier.Controls","viewerPick");
        if(!token || viewer_pick->token!=token) viewer_pick.reset();
        else if(!rv::active() || audio_workspace || !editor || editor!=viewer_pick->project ||
                (GetPlayStateEx(editor)&5) || GetProjectStateChangeCount(editor)!=viewer_pick->revision ||
                GetCursorPositionEx(editor)!=viewer_pick->cursor) finish_viewer_pick("cancel");
    }
    // No subsequent Viewer tick runs while a tab is recording, loading or
    // rendering. Revoke live workers now instead of waiting for the timeout.
    if(!playback_safe) {viewer_input.clear();rv::interrupt_idle();}
    unsigned audio=0,media=0,now=0;
    if(!audio_workspace && playback_safe && (rv::active() || item_pictures::overlay.window))
        GetUnderrunTime(&audio,&media,&now);
    const bool underrun=(audio && now-audio<5000u) || (media && now-media<5000u);
    if(underrun)suspend_thumbnails();
    if(rv::active() && !loading && playback_safe) {
        auto* editor=EnumProjects(-1,nullptr,0);
        try {
            auto* root=project_root(editor);
            auto route=std::atomic_load(&preview_route);
            const auto state=GetPlayStateEx(editor);
            double t=(state&1)?GetPlayPositionEx(editor):GetCursorPositionEx(editor);
            idle.sampled=reamier::perf::ns();
            bool pinned=route && route->editor==editor;
            void* id=pinned?route->viewer:editor;
            std::string response;
            const auto* diagnostic=GetExtState("ReaMier.Controls","overlay");
            const std::string overlay=diagnostic ? diagnostic : "";
            auto snapshot=viewer_source(editor);
            const bool visible=editor && snapshot && !pinned && !audio_workspace;
            const bool eligible=visible && root && !viewer_pick && !underrun;
            idle.liveInput=reamier::scrub_policy::allow_playback_input(state==1,playback_safe,
                editor==foreground && !other_playing,eligible);
            const bool safe=idle.liveInput || (eligible && !idle.busy && !(state&5));
            idle.scrub=panel_scrub(editor,snapshot,safe,idle.liveInput);
            if(visible) {
                idle.end=snapshot->timeline_end;
                GetSet_LoopTimeRange2(editor,false,false,&idle.left,&idle.right,false);
                idle.busy=idle.busy || idle.scrub || underrun;
                if(state==1 && playback_safe && !underrun && !viewer_pick) {
                    idle.speed=Master_GetPlayRate(editor);
                    if(GetSetRepeatEx(editor,-1)>0)
                        GetSet_LoopTimeRange2(editor,false,true,&idle.loop_start,&idle.loop_end,false);
                }
            }
            const auto* rawGuide=GetExtState("ReaMier.Controls","guide");
            const std::string guide=rawGuide ? rawGuide : "";
            if(!guide.empty() && safe)
                if(const auto* binding=GetExtState("ReaMier.Controls","guideBinding"))
                    idle.guideBinding=binding;
            if(pinned || !root || !snapshot) finish_viewer_pick("cancel");
            rv::tick(root,id,snapshot,pinned?t*route->scale+route->offset:t,
                     worker->configuration(),pinned,audio_workspace,guide,&response,
                     (state&5)!=0,overlay,viewer_pick ? viewer_pick->token : "",idle);
            if(response.rfind("@pick ",0)==0) finish_viewer_pick(response.substr(6));
            else if(response.rfind("@rgb ",0)==0) SetExtState("ReaMier.Controls","sample",response.c_str()+5,false);
            else if(!response.empty()) SetExtState("ReaMier.Controls","commit",response.c_str(),false);
        } catch(const std::exception& e){viewer_input.clear();worker->error(editor,e.what());}
    }

    if (watches_dirty) {
        watches_dirty = false;
        std::set<std::string> sources;
        for (auto* project : live) if (const auto snapshot = worker->snapshot(project))
            sources.insert(snapshot->watched_sources.begin(), snapshot->watched_sources.end());
        preparation->retain(sources);
    }
    if (pending_render) {
        const auto request = *pending_render;
        if (!live.count(request.project) || EnumProjects(-1, nullptr, 0) != request.project) {
            pending_render.reset();
        } else {
            const auto snapshot = worker->snapshot(request.project);
            if (snapshot && (!snapshot->error.empty() || !snapshot->export_error.empty())) {
                pending_render.reset();
                const auto& message = snapshot->error.empty() ? snapshot->export_error : snapshot->error;
                ShowMessageBox(message.c_str(), "ReaMier: video preparation failed", 0);
            } else if (ready_for_render(snapshot)) {
                pending_render.reset();
                worker->clear_error(request.project);
                try {
                    audit_project(request.project, true);
                    in_native_render_command = true;
                    Main_OnCommandEx(request.command, request.flag, request.project);
                    in_native_render_command = false;
                } catch (const std::exception& error) {
                    worker->error(request.project, error.what());
                    ShowMessageBox(error.what(), "ReaMier: render setup is invalid", 0);
                }
            }
        }
    }
    preparation_generation = generation;
    for (auto it = curve_cache.begin(); it != curve_cache.end();) {
        if (it->second.values.expired()) it = curve_cache.erase(it); else ++it;
    }
    update_ruler();
    try {
        item_pictures::overlay.tick(foreground,idle.busy || loading || underrun,
            GetCapture() || idle.scrub || idle.liveInput || viewer_pick.has_value());
    } catch(...) {item_pictures::overlay.discard();}
    if(worker->take_refresh() && !(GetPlayStateEx(nullptr)&1)) UpdateArrange();
    in_update = false;
}

int32_t acquire_frame(void*, const ReaMierFrameRequestV1* request, ReaMierFrameV1* response) noexcept {
    BridgeCall call;
    auto* frame_worker = call.get();
    try {
        if (!frame_worker || !request || !response || request->struct_size < sizeof(*request) || response->struct_size < sizeof(*response))
            return REAMIER_FRAME_ERROR;
        auto* context=request->project_context;
        double preview_time=request->project_time;
        auto snapshot=frame_worker->snapshot(context);
        // The bridge is always Root. Viewer navigation is UI-local.
        if (!snapshot) return REAMIER_FRAME_NOT_READY;
        response->flags = snapshot->native_background ? REAMIER_FRAME_NATIVE_BACKGROUND : 0;
        response->width = static_cast<uint32_t>(snapshot->scene.width);
        response->height = static_cast<uint32_t>(snapshot->scene.height);
        response->revision = snapshot->revision;
        if (!snapshot->error.empty()) throw std::runtime_error(snapshot->error);
        if (snapshot->scene.tracks.empty() && snapshot->native_background) return REAMIER_FRAME_EMPTY;
        std::string warning;
        const bool offline = (request->flags & REAMIER_REQUEST_OFFLINE) != 0;
        std::shared_ptr<const Frame> frame;
        if(playback_route(offline,false,false)==0)
            frame=std::make_shared<const Frame>(frame_worker->render(snapshot,request->project_time,request->frame_rate,true,&warning));
        else frame=frame_worker->preview_now(context,snapshot,preview_time);
        if(!frame) return REAMIER_FRAME_EMPTY;
        response->width = static_cast<uint32_t>(frame->width);
        response->height = static_cast<uint32_t>(frame->height);
        response->stride_bytes = static_cast<uint32_t>(frame->stride());
        response->rgba = frame->rgba.data();
        response->lease = new std::shared_ptr<const Frame>(std::move(frame));
        return REAMIER_FRAME_OK;
    } catch (const std::exception& error) {
        if (frame_worker && request) frame_worker->error(request->project_context, error.what());
        return REAMIER_FRAME_ERROR;
    } catch (...) { return REAMIER_FRAME_ERROR; }
}
void release_frame(void*, ReaMierFrameV1* frame) noexcept {
    if (!frame) return;
    delete static_cast<std::shared_ptr<const Frame>*>(frame->lease);
    frame->lease = nullptr; frame->rgba = nullptr;
}
void report_error(void*, void* project, uint32_t code, const char* message) noexcept {
    // acquire_frame has already recorded a detailed failure for this request.
    if (code == REAMIER_ERROR_FRAME_RENDER && message && !std::strcmp(message, "Requested video frame failed")) return;
    try { BridgeCall call; if (auto* instance = call.get()) instance->error(project, message ? message : "Video Bridge failed"); } catch (...) {}
}
ReaMierBridgeApiV1 bridge_api{sizeof(ReaMierBridgeApiV1), REAMIER_BRIDGE_ABI_VERSION, nullptr,
                             acquire_frame, release_frame, report_error};
const ReaMierBridgeApiV1* get_bridge_api(uint32_t version) noexcept {
    std::lock_guard<std::mutex> lock(bridge_lifetime_mutex);
    return !bridge_closing && version == REAMIER_BRIDGE_ABI_VERSION ? &bridge_api : nullptr;
}

const char* get_version() { return REAMIER_VERSION; }
const char* backend_name(RenderBackend value) {
    if (value == RenderBackend::automatic) return "auto";
    if (value == RenderBackend::gpu) return "gpu";
    return "cpu";
}
std::optional<RenderBackend> parse_backend(const char* value) {
    if (!value) return std::nullopt;
    std::string normalized(value);
    const auto first = normalized.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::nullopt;
    normalized = normalized.substr(first, normalized.find_last_not_of(" \t\r\n") - first + 1);
    for (char& c : normalized) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    value = normalized.c_str();
    if (std::strcmp(value, "auto") == 0) return RenderBackend::automatic;
    if (std::strcmp(value, "cpu") == 0) return RenderBackend::cpu;
    if (std::strcmp(value, "gpu") == 0) return RenderBackend::gpu;
    return std::nullopt;
}
bool ram_env(const char* key){
    const auto* raw=std::getenv(key);
    return raw && std::string_view(raw)=="1";
}
void configure_preview_quota(RendererOptions& options) {
    // A host keeps the same owner after changing Auto to Manual. No owner
    // replacement or forgetting charges from a previously published frame.
    if(!options.heap_quota && ram_env("REAMIER_SHARED_VULKAN_BUDGET"))
        options.heap_quota=std::make_shared<gpu_memory::Pool>();
    if(options.heap_quota)options.heap_quota->configure(options.buffer_limit);
    // Viewer display history and Bridge always share the cap, including
    // manual zero and sessions with source read-ahead disabled.
    if(!options.preview_quota)options.preview_quota=std::make_shared<preview_ram::Quota>();
    options.preview_quota->configure(options.preview_bytes,options.auto_preview_ram);
}
RendererOptions initial_renderer_options() {
    const char* configured = std::getenv("REAMIER_RENDERER");
    if (!configured || !*configured) configured = GetExtState("ReaMier", "renderer");
    RendererOptions options;
    const auto root=std::filesystem::u8path(GetResourcePath())/"ReaMier";
    options.checkpoint_directory=(root/"Feedback").u8string();
    options.viewer_auto_bytes=host::viewer_auto_bytes(root,host::system_memory().total);
    options.backend = parse_backend(configured).value_or(RenderBackend::automatic);
    if(configured && std::strcmp(configured,"software")==0) {
        options.backend=RenderBackend::gpu;
        options.software_only=true;
    }
    const char* software = std::getenv("REAMIER_GPU_ALLOW_SOFTWARE");
    const auto saved=GetExtState("ReaMier","performance");
    if(saved && *saved)host::read_preview_performance(saved,options,{});
    else options.auto_viewer_disk=true; // preserve an explicit zero in existing profiles
    if(const auto* folder=GetExtState("ReaMier","viewer_cache_parent");folder && *folder)
        options.viewer_cache_parent=host::valid_cache_parent(folder)?folder:"Invalid path";
    configure_preview_quota(options);
    options.allow_software_vulkan = software && std::strcmp(software, "1") == 0;
    return options;
}
bool set_renderer_backend(const char* name) {
    const auto backend = parse_backend(name);
    if (!backend || !worker) return false;
    auto options = worker->configuration();
    options.backend = *backend;
    options.software_only=false;
    worker->configure(options);
    SetExtState("ReaMier", "renderer", backend_name(*backend), true);
    clog::emit(LogLevel::info,"render","backend configured",backend_name(*backend));
    UpdateArrange();
    return true;
}
const char* get_render_diagnostics() {
    static thread_local std::string output;
    const auto diagnostic = worker ? worker->diagnostics() : RendererDiagnostics{};
    const auto configured = worker ? worker->configuration() : RendererOptions{};
    const auto disk=rv::disk_stats();
    const auto quota=configured.preview_quota;
    const auto heaps=configured.heap_quota?configured.heap_quota->stats():gpu_memory::Pool::Stats{};
    const auto host=quota?quota->last_observation():preview_ram::HostRam{};
    const auto* why=!quota?"legacy":quota->pressured()?"pressure":!configured.auto_preview_ram?"manual":
        host.available==preview_ram::unknown?"auto-fallback":"auto-measured";
    output = Json{{"configured_backend", backend_name(configured.backend)},
                  {"last_requested_backend", backend_name(diagnostic.requested_backend)},
                  {"active_backend", diagnostic.active_backend},
                  {"gpu_available", diagnostic.gpu_available}, {"hardware_accelerated", diagnostic.hardware_accelerated},
                  {"software_vulkan", diagnostic.software_vulkan}, {"allow_software_vulkan", configured.allow_software_vulkan},
                  {"vk_vendor", diagnostic.vk_vendor}, {"vk_renderer", diagnostic.vk_renderer},
                  {"vk_version", diagnostic.vk_version}, {"fallback_reason", diagnostic.fallback_reason},
                  {"gpu_frames", diagnostic.gpu_frames}, {"cpu_frames", diagnostic.cpu_frames},
                  {"preview_hits",diagnostic.preview_hits},{"preview_drops",diagnostic.preview_drops},
                  {"preview_fallbacks",diagnostic.preview_fallbacks},{"archive_hits",diagnostic.archive_hits},
                  {"hot_bytes",diagnostic.hot_bytes},{"preview_divisor",configured.preview_divisor},
                  {"preview_budget",configured.preview_quota ? configured.preview_quota->configured_history() : configured.preview_bytes},
                  {"shared_preview_ram",bool(configured.preview_quota)},
                  {"preview_ram_auto",configured.auto_preview_ram},
                  {"preview_ram_policy",why},
                  {"preview_ram_detected_total",host.total?Json(host.total):Json(nullptr)},
                  {"preview_ram_detected_available",host.available!=preview_ram::unknown?Json(host.available):Json(nullptr)},
                  {"preview_history_limit",configured.preview_quota ? configured.preview_quota->limit(preview_ram::Tier::history):configured.preview_bytes},
                  {"preview_history_charged",configured.preview_quota ? configured.preview_quota->used(preview_ram::Tier::history):0},
                  {"preview_scratch_charged",configured.preview_quota ? configured.preview_quota->used(preview_ram::Tier::scratch):0},
                  {"preview_delivery_charged",configured.preview_quota ? configured.preview_quota->used(preview_ram::Tier::delivery):0},
                  {"shared_vulkan_heap_budget",bool(configured.heap_quota)},
                  {"tracked_vulkan_adapters",heaps.adapters},
                  {"tracked_vulkan_working_bytes",heaps.working},
                  {"tracked_vulkan_optional_bytes",heaps.optional},
                  {"host_backed_vulkan_working_bytes",quota?quota->used(preview_ram::Tier::gpu_working):0},
                  {"disk_budget",configured.disk_bytes},
                  {"viewer_disk_auto",configured.auto_viewer_disk},
                  {"viewer_disk_limit",rv::disk::limit(configured)},
                  {"viewer_disk_hits",disk.hits},{"viewer_disk_writes",disk.writes},
                  {"gpu_budget",configured.buffer_limit},{"compress_preview",configured.compress_preview},
                  {"parallel_jobs",diagnostic.scheduled},{"joined_requests",diagnostic.joined},
                  {"parallel_peak_bytes",diagnostic.parallel_peak},{"cancelled_jobs",diagnostic.cancelled_jobs},
                  {"original_decode_frames",diagnostic.original_decode_frames},{"gpu_decode_jobs",diagnostic.gpu_decode_jobs},{"gpu_timeline",diagnostic.gpu_timeline},
                  {"gpu_shared_device",diagnostic.gpu_shared_device},{"feedback_jobs",diagnostic.feedback_jobs},
                  {"checkpoint_hits",diagnostic.checkpoint_hits},{"checkpoint_writes",diagnostic.checkpoint_writes},
                  {"ahead_hits",diagnostic.ahead_hits},{"sample_hits",diagnostic.sample_hits},{"gpu_node_hits",diagnostic.gpu_node_hits},{"gpu_uploads",diagnostic.gpu_uploads},{"gpu_peak_bytes",diagnostic.gpu_peak_bytes},
                  {"gpu_spills",diagnostic.gpu_spills},{"gpu_retries",diagnostic.gpu_retries},
                  {"gpu_views",diagnostic.gpu_views},{"gpu_tiles",diagnostic.gpu_tiles},{"gpu_submissions",diagnostic.gpu_submissions},
                  {"gpu_fused",diagnostic.gpu_fused},{"gpu_specialized",diagnostic.gpu_specialized},
                  {"gpu_dispatches",diagnostic.gpu_dispatches},{"gpu_storage_mask",diagnostic.gpu_storage_mask},
                  {"software_only",configured.software_only},{"gpu_attempts", diagnostic.gpu_attempts}}.dump();
    return output.c_str();
}
const char* get_decoder_capabilities() {
    static thread_local std::string output;
    Json attempts = Json::array();
    for (const auto& attempt : ffmpeg_tools.attempts)
        attempts.push_back({{"source", attempt.source}, {"ffmpeg", attempt.ffmpeg}, {"ffprobe", attempt.ffprobe}, {"error", attempt.error}});
    Json libraries = Json::array();
    const auto runtime = windows_runtime ? windows_runtime->diagnostics() : WindowsRuntimeDiagnostics{
        "system", {}, "MLT uses the platform shared-library loader", {}};
    for (const auto& library : runtime.ffmpeg_libraries)
        libraries.push_back({{"name", library.name}, {"path", library.path}, {"version", library.version},
                             {"required_version", library.required_version}});
    output = Json{{"ffmpeg_cli", {{"available", ffmpeg_tools.available}, {"source", ffmpeg_tools.source},
                  {"ffmpeg", ffmpeg_tools.ffmpeg}, {"ffprobe", ffmpeg_tools.ffprobe}, {"version", ffmpeg_tools.version},
                  {"ffmpeg_version", ffmpeg_tools.ffmpeg_version}, {"ffprobe_version", ffmpeg_tools.ffprobe_version},
                  {"error", ffmpeg_tools.error}, {"attempts", attempts}}},
                  {"original_input", "FFmpeg libraries, on-demand presentation timestamps; no automatic conversion"},
                  {"native_source_inspection", native_media_probe && native_media_probe->available()},
                  {"native_timeline_video_processor", reaper_host && reaper_host->GetFunc("video_CreateVideoProcessor") != nullptr},
                  {"native_arbitrary_time_video_decode", false},
                  {"native_video_decode_limitation", "The public REAPER SDK exposes timeline inputs and untimed source images, not an independent file-and-time video decoder."},
                  {"cli_shares_reaper_loaded_libraries", false},
                  {"mlt_ffmpeg_runtime", {{"source", runtime.ffmpeg_source}, {"directory", runtime.ffmpeg_directory},
                      {"selection_reason", runtime.selection_reason}, {"libraries", libraries}}}}.dump();
    return output.c_str();
}
const char* get_native_media_info(const char* path) {
    static thread_local std::string output;
    const auto result = native_media_probe ? native_media_probe->inspect(path ? path : "") : NativeMediaInfo{};
    output = Json{{"source_created", result.source_created}, {"available", result.available}, {"source_type", result.source_type},
                  {"has_audio", result.has_audio}, {"length_seconds", result.length_seconds}, {"information", result.information},
                  {"source_image_available", result.source_image_available}, {"image_width", result.image_width},
                  {"image_height", result.image_height}, {"arbitrary_time_video_decode", result.arbitrary_time_video_decode},
                  {"error", native_media_probe ? result.error : "Native source-inspection APIs are unavailable"}}.dump();
    return output.c_str();
}
const char* get_last_error(ReaProject* project) {
    static thread_local std::string error;
    error = worker ? worker->last_error(project ? project : EnumProjects(-1, nullptr, 0)) : startup_error;
    return error.c_str();
}
bool prepare_project(ReaProject* project) {
    if (!project) project = EnumProjects(-1, nullptr, 0);
    try {
        worker->clear_error(project);
        capture_project(project, true, true);
        preparation->wait_until_idle();
        capture_project(project);
        restore_pending_scope(project);
        const auto snapshot = worker->snapshot(project);
        if (!ready_for_render(snapshot)) return false;
        audit_project(project, true);
        worker->clear_error(project);
        return true;
    } catch (const std::exception& error) { worker->error(project, error.what()); return false; }
}
bool render_frame_file(ReaProject* project, double time, const char* path) {
    rv::interrupt_idle();
    if (!project) project = EnumProjects(-1, nullptr, 0);
    try {
        if (!path || !*path) throw std::runtime_error("Choose a frame output file");
        const auto snapshot = worker->snapshot(project);
        if (!snapshot) throw std::runtime_error("Prepare the project before writing a frame");
        const auto frame = worker->render(snapshot, time, snapshot->scene.frame_rate.to_double());
        std::ofstream file(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(frame.rgba.data()), static_cast<std::streamsize>(frame.rgba.size()));
        file.close();
        if (!file) throw std::runtime_error(std::string("Cannot write RGBA frame: ") + path);
        return true;
    } catch (const std::exception& error) { worker->error(project, error.what()); return false; }
}

void bake_selected(ReaProject* project,bool toggle) {
    if(!active_scope(project).empty()) throw std::runtime_error("Select a composition in Root");
    auto items=video_selection(project);
    if(items.size()!=1) throw std::runtime_error("Select one composition");
    Clip c;
    read_layer(c,read_json(take_text(GetActiveTake(items.front()),layer_key)));
    if(c.kind!=LayerKind::composition || c.composition_length<=Time{})
        throw std::runtime_error("Select a composition with a positive duration");
    auto key="bake."+c.source_id;
    if(toggle) {
        char saved[4096]{};
        if(GetProjExtState(project,"ReaMier",key.c_str(),saved,sizeof(saved))<=0)
            throw std::runtime_error("Pre-render the composition first");
        auto cfg=read_json(saved);
        cfg["enabled"]=!cfg.at("enabled").get<bool>();
        SetProjExtState(project,"ReaMier",key.c_str(),cfg.dump().c_str());
    } else {
        if(GetPlayStateEx(project)&1) throw std::runtime_error("Stop playback before pre-rendering");
        char choice[32]="2";
        if(!GetUserInputs("Freeze shared composition (working precision)",1,
            "Preview 1/2/4 divisor or M for full + export",choice,sizeof(choice))) return;
        std::string mode(choice);
        bool master=mode=="M" || mode=="m";
        int scale=master || mode=="1" ? 1 : mode=="2" ? 2 : mode=="4" ? 4 : 0;
        if(!scale) throw std::runtime_error("Choose 1, 2, 4 or M");
        capture_project(project);
        auto original=worker->snapshot(project);
        if(!original || !original->ready()) throw std::runtime_error("Prepare media first");
        auto work=original->scene.profile(c.source_id);

        auto isolated=std::make_shared<PreparedProject>(*original);
        isolated->preview_float={}; isolated->export_float={};
        isolated->preview_bake={}; isolated->export_bake={};
        isolated->scene.bake_owner=c.source_id;
        isolated->scene.placebo_finish=false;
        CompBake b;
        b.depth=work.depth; b.space=work.space;
        auto pixels=std::make_shared<std::vector<float>>();
        if(b.high()) isolated->scene.capture=[pixels](std::vector<float> p){*pixels=std::move(p);};
        b.start=c.composition_start; b.length=c.composition_length; b.fps=isolated->scene.frame_rate;
        auto token=std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        b.folder=bake_directory()/token;
        if(!std::filesystem::create_directories(b.folder)) throw std::runtime_error("Proxy directory already exists");
        try {
            for(std::int64_t i=0;frame_time(i,b.fps)<b.length;++i) {
                auto f=worker->render(isolated,(b.start+frame_time(i,b.fps)).to_double(),b.fps.to_double(),true);
                b.width=(f.width+scale-1)/scale; b.height=(f.height+scale-1)/scale;
                b.scale=scale;
                if(b.high()) b.write_float(i,*pixels,f.width,f.height);
                else if(scale==1) b.write(i,f); else b.write(i,shrink_bake(f,scale));
            }
            Json cfg={{"depth",work.depth},{"space",work.space},{"folder",token},{"scale",scale},{"master",master},{"enabled",true},
                      {"width",isolated->scene.width},{"height",isolated->scene.height}};
            if(!SetProjExtState(project,"ReaMier",key.c_str(),cfg.dump().c_str()))
                throw std::runtime_error("Cannot save proxy reference");
        } catch(...) {
            std::error_code ec;
            std::filesystem::remove_all(b.folder,ec);
            throw;
        }
    }
    MarkProjectDirty(project);

}

enum class Command { ram_preview, trace_start, trace_save, command_log, ui_follow, ui_dark, ui_light, scale_ui, ruler_cache, backend_auto, backend_cpu, backend_gpu, status_overview, status_sources, status_rendering, status_environment, reset_workspace, check_updates, show_viewer, dock_viewer, viewer, audio, video, compositing, lock_viewer, tabs, workspace_layout, toolbar, feedback, bake, toggle_bake, root_profile, comp_profile, boundary_mode, ocio_settings, placebo_finish, openfx, time_remap, pick_solid, dissolve_mode, native_chain, set_raw, clear_raw, bypass_adjustment, project_panel, make_unique, open_composition, apply_composition, set_parent_keep_world, clear_parent_keep_world, bake_parent, reset_parent_offset, create_adjustment, create_solid, create_text, create_rectangle, create_ellipse, create_shape, create_stroke, cloner, create_null, parent_null, precompose, toggle_adjustment, set_solid_color, add_mask_transform, clear_parent, set_parent, select_children, select_members, reverse_comp, uncompose, create_video, mark_video, mark_sound, refresh, prepare_render, opacity, transform, brightness, effects, easing, solo, clear_solo, background, associate_video, detach, status, cancel_render, video_size, performance, render_backend };
struct Action { const char* id; const char* label; Command command; int numeric = 0; gaccel_register_t accelerator{}; };
Action actions[] = {
    {"REAMIER_CHECK_UPDATES","ReaMier: Check for updates",Command::check_updates},
    {"REAMIER_UI_SCALE","ReaMier: Set UI scale (75-200%)",Command::scale_ui},
    {"REAMIER_RULER_CACHE","ReaMier: Toggle cache bar on Arrange ruler",Command::ruler_cache},
    {"REAMIER_APPEARANCE_FOLLOW","ReaMier: Appearance: Follow REAPER theme",Command::ui_follow},
    {"REAMIER_APPEARANCE_DARK","ReaMier: Appearance: Studio Dark",Command::ui_dark},
    {"REAMIER_APPEARANCE_LIGHT","ReaMier: Appearance: Studio Light",Command::ui_light},
    {"REAMIER_RAM_PREVIEW","ReaMier: Toggle RAM preview of time selection",Command::ram_preview},
    {"REAMIER_VIEWER_TRACE_START","ReaMier: Start Viewer performance capture",Command::trace_start},
    {"REAMIER_VIEWER_TRACE_SAVE","ReaMier: Save Viewer performance capture",Command::trace_save},
    {"REAMIER_SHOW_COMMAND_LOG","ReaMier: Show Command Log",Command::command_log},
    {"REAMIER_SHOW_VIEWER","ReaMier: Show workspace Viewer",Command::show_viewer},
    {"REAMIER_DOCK_VIEWER","ReaMier: Dock or float Viewer",Command::dock_viewer},
    {"REAMIER_VIEWER","ReaMier: Toggle native Viewer",Command::viewer},
    {"REAMIER_AUDIO","ReaMier: Workspace - Audio",Command::audio},
    {"REAMIER_VIDEO","ReaMier: Workspace - Video",Command::video},
    {"REAMIER_COMPOSITING","ReaMier: Workspace - Video (legacy shortcut)",Command::compositing},
    {"REAMIER_RESET_WORKSPACE","ReaMier: Reset Workspace",Command::reset_workspace},
    {"REAMIER_TABS","ReaMier: Compositions and Viewer target",Command::tabs},
    {"REAMIER_LAYOUT","ReaMier: Workspace layout",Command::workspace_layout},
    {"REAMIER_TOOLBAR","ReaMier: Show native toolbar",Command::toolbar},
    {"REAMIER_LOCK_VIEWER","ReaMier: Toggle Viewer Lock",Command::lock_viewer},
    {"REAMIER_FEEDBACK","ReaMier: Set feedback decay on selected Video items",Command::feedback},
    {"REAMIER_BAKE_COMP","ReaMier: Pre-render selected composition proxy (freeze until rebuilt)",Command::bake},
    {"REAMIER_TOGGLE_BAKE","ReaMier: Toggle selected composition proxy",Command::toggle_bake},
    {"REAMIER_PROJECT_PROFILE","ReaMier: Set Root working precision and color space",Command::root_profile},
    {"REAMIER_COMP_PROFILE","ReaMier: Set selected composition working precision and color space",Command::comp_profile},
    {"REAMIER_INSTANCE_COLOR","ReaMier: Set selected instance color transform",Command::boundary_mode},
    {"REAMIER_OCIO","ReaMier: Configure Root OCIO display transform",Command::ocio_settings},
    {"REAMIER_PLACEBO","ReaMier: Toggle MLT placebo.render SDR finish",Command::placebo_finish},
    {"REAMIER_TOGGLE_AUTO_DISSOLVE", "ReaMier: Toggle automatic dissolves in Root", Command::dissolve_mode},
    {"REAMIER_SET_PARENT_RAW", "ReaMier: Set parent without compensation (track order)", Command::set_raw},
    {"REAMIER_CLEAR_PARENT_RAW", "ReaMier: Clear parent without compensation", Command::clear_raw},
    {"REAMIER_FX_CHAIN", "ReaMier: Show native FX Chain", Command::native_chain},
    {"REAMIER_BYPASS_ADJUSTMENT", "ReaMier: Bypass or enable adjustment", Command::bypass_adjustment},
    {"REAMIER_PROJECT_PANEL", "ReaMier: Show Project panel", Command::project_panel},
    {"REAMIER_MAKE_UNIQUE", "ReaMier: Make selected composition unique", Command::make_unique},
    {"REAMIER_OPEN_COMPOSITION", "ReaMier: Open composition in editing tab", Command::open_composition},
    {"REAMIER_APPLY_COMPOSITION", "ReaMier: Return to parent composition", Command::apply_composition},
    {"REAMIER_SET_PARENT_KEEP_WORLD", "ReaMier: Set parent and keep world transform", Command::set_parent_keep_world},
    {"REAMIER_CLEAR_PARENT_KEEP_WORLD", "ReaMier: Clear parent and keep world transform", Command::clear_parent_keep_world},
    {"REAMIER_BAKE_PARENT", "ReaMier: Bake parent transform to frame keys", Command::bake_parent},
    {"REAMIER_RESET_PARENT_OFFSET", "ReaMier: Reset parent offset and baked keys", Command::reset_parent_offset},

    {"REAMIER_CREATE_ADJUSTMENT", "ReaMier: Create Adjustment Layer", Command::create_adjustment},
    {"REAMIER_PICK_SOLID", "ReaMier: Create Solid with color picker", Command::pick_solid},
    {"REAMIER_CREATE_TEXT", "ReaMier: Create Text Layer...", Command::create_text},
    {"REAMIER_CREATE_RECTANGLE", "ReaMier: Create Rectangle Layer", Command::create_rectangle},
    {"REAMIER_CREATE_ELLIPSE", "ReaMier: Create Ellipse Layer", Command::create_ellipse},
    {"REAMIER_CREATE_SHAPE", "ReaMier: Create Polygon Layer", Command::create_shape},
    {"REAMIER_CREATE_STROKE", "ReaMier: Create Shape Stroke Layer", Command::create_stroke},
    {"REAMIER_ADD_CLONER", "ReaMier: Add Cloner", Command::cloner},
    {"REAMIER_CREATE_SOLID", "ReaMier: Create Solid", Command::create_solid},
    {"REAMIER_CREATE_NULL", "ReaMier: Create Null", Command::create_null},
    {"REAMIER_PARENT_NULL", "ReaMier: Create Null and parent selected items", Command::parent_null},
    {"REAMIER_PRECOMPOSE", "ReaMier: Pre-compose selected items", Command::precompose},
    {"REAMIER_TOGGLE_ADJUSTMENT", "ReaMier: Toggle Adjustment Layer", Command::toggle_adjustment},
    {"REAMIER_SET_SOLID_COLOR", "ReaMier: Set Solid color", Command::set_solid_color},
    {"REAMIER_ADD_MASK_TRANSFORM", "ReaMier: Add Adjustment mask Transform", Command::add_mask_transform},
    {"REAMIER_CLEAR_PARENT", "ReaMier: Clear parent (keep appearance)", Command::clear_parent},
    {"REAMIER_SET_PARENT", "ReaMier: Set parent (keep appearance, prefer single Null)", Command::set_parent},
    {"REAMIER_SELECT_CHILDREN", "ReaMier: Select children", Command::select_children},
    {"REAMIER_SELECT_MEMBERS", "ReaMier: Select composition contents", Command::select_members},
    {"REAMIER_REVERSE_COMP", "ReaMier: Reverse composition", Command::reverse_comp},
    {"REAMIER_UNCOMPOSE", "ReaMier: Uncompose selected item", Command::uncompose},

    {"REAMIER_CREATE_VIDEO_TRACK", "ReaMier: Create Video track", Command::create_video},
    {"REAMIER_MARK_VIDEO_TRACKS", "ReaMier: Set selected tracks to Video (park audio routing)", Command::mark_video},
    {"REAMIER_MARK_SOUND_TRACKS", "ReaMier: Return selected tracks to Sound (restore audio routing)", Command::mark_sound},
    {"REAMIER_REFRESH", "ReaMier: Refresh video", Command::refresh},
    {"REAMIER_PREPARE_RENDER", "ReaMier: Prepare video and open Render", Command::prepare_render},
    {"REAMIER_ADD_TIME_REMAP", "ReaMier: Add Time Remap to selected video items", Command::time_remap},
    {"REAMIER_ADD_OPACITY", "ReaMier: Add Opacity to selected items or tracks", Command::opacity},
    {"REAMIER_ADD_TRANSFORM", "ReaMier: Add Transform to selected items or tracks", Command::transform},
    {"REAMIER_ADD_BRIGHTNESS", "ReaMier: Add Brightness to selected items or tracks", Command::brightness},
    {"REAMIER_OPENFX", "ReaMier: Choose or remove OpenFX filter on selected Video takes", Command::openfx},
    {"REAMIER_SHOW_EASING", "ReaMier: Show Easing", Command::easing},
    {"REAMIER_SHOW_EFFECTS", "ReaMier: Show Effect Controls", Command::effects},
    {"REAMIER_TOGGLE_VIDEO_SOLO", "ReaMier: Toggle independent Video solo on selected tracks", Command::solo},
    {"REAMIER_CLEAR_VIDEO_SOLO", "ReaMier: Clear all Video solos", Command::clear_solo},
    {"REAMIER_TOGGLE_BACKGROUND", "ReaMier: Toggle Sound video background", Command::background},
    {"REAMIER_CLEAR_VIDEO_REFERENCE", "ReaMier: Clear original video association for selected items", Command::detach},
    {"REAMIER_ASSOCIATE_VIDEO", "ReaMier: Associate original video with selected items", Command::associate_video},
    {"REAMIER_STATUS", "ReaMier: Show video preparation status", Command::status},
    {"REAMIER_STATUS_OVERVIEW", "ReaMier: Status: Overview", Command::status_overview},
    {"REAMIER_STATUS_SOURCES", "ReaMier: Status: Media sources", Command::status_sources},
    {"REAMIER_STATUS_RENDERING", "ReaMier: Status: Rendering", Command::status_rendering},
    {"REAMIER_STATUS_ENVIRONMENT", "ReaMier: Status: Environment", Command::status_environment},
    {"REAMIER_BACKEND_AUTO", "ReaMier: Settings: Automatic rendering backend", Command::backend_auto},
    {"REAMIER_BACKEND_CPU", "ReaMier: Settings: CPU rendering backend (Experimental)", Command::backend_cpu},
    {"REAMIER_BACKEND_GPU", "ReaMier: Settings: GPU rendering backend (Vulkan)", Command::backend_gpu},
    {"REAMIER_CANCEL_RENDER_PREPARATION", "ReaMier: Cancel opening Render after preparation", Command::cancel_render},
    {"REAMIER_VIDEO_SIZE", "ReaMier: Set project video dimensions", Command::video_size},
    {"REAMIER_PERFORMANCE", "ReaMier: Preview and memory settings", Command::performance},
    {"REAMIER_RENDER_BACKEND", "ReaMier: Set rendering backend (auto, cpu [Experimental], gpu)", Command::render_backend},
};
std::optional<studio_status::View> studio_status_view(Command command) {
    using studio_status::View;
    switch(command) {
    case Command::status_overview: return View::overview;
    case Command::status_sources: return View::sources;
    case Command::status_rendering: return View::rendering;
    case Command::status_environment: return View::environment;
    default: return {};
    }
}
std::optional<RenderBackend> studio_backend_choice(Command command) {
    switch(command) {
    case Command::backend_auto: return RenderBackend::automatic;
    case Command::backend_cpu: return RenderBackend::cpu;
    case Command::backend_gpu: return RenderBackend::gpu;
    default: return {};
    }
}
studio_status::Readback studio_status_readback(ReaProject* project) {
    using studio_status::RenderWait;
    studio_status::Readback r;
    if (!worker) return r;
    if(pending_render) r.render_wait=pending_render->project==project ? RenderWait::this_project : RenderWait::other_project;
    const auto snapshot=worker->snapshot(project);
    r.has_snapshot=bool(snapshot);
    if (snapshot) {
        for(const auto& asset:snapshot->scene.media) {
            switch(asset.state) {
            case MediaState::ready: ++r.sources.ready;break;
            case MediaState::preparing: ++r.sources.preparing;break;
            case MediaState::missing: ++r.sources.missing;break;
            case MediaState::failed: ++r.sources.failed;break;
            case MediaState::unsupported: ++r.sources.unsupported;break;
            }
        }
        r.ensure_native_background=snapshot->native_background;
        r.proxy_count=snapshot->proxies.size();
        r.non_visual=snapshot->non_visual_items;
        r.export_error=snapshot->export_error;
        r.solo=std::any_of(snapshot->scene.tracks.begin(),snapshot->scene.tracks.end(),[](const auto& track){return track.solo;});
        for(const auto& entry:snapshot->media_errors) {
            if(entry.second.empty() || std::find(r.source_errors.begin(),r.source_errors.end(),entry.second)!=r.source_errors.end())continue;
            if(r.source_errors.size()>=studio_status::issue_limit){r.more_source_errors=true;break;}
            r.source_errors.push_back(entry.second);
        }
        char dissolves[16]{};
        if(auto* root=project_root(project))GetProjExtState(root,"ReaMier","auto_dissolve",dissolves,sizeof(dissolves));
        r.automatic_dissolves=std::strcmp(dissolves,"0")!=0;
    }
    const auto options=worker->configuration();
    const auto diagnostics=worker->diagnostics();
    r.backend=backend_name(options.backend);
    r.software_only=options.software_only;
    r.last_backend=diagnostics.active_backend;
    r.cpu_frames=diagnostics.cpu_frames;
    r.gpu_frames=diagnostics.gpu_frames;
    r.direct_frames=diagnostics.direct_presentations;
    r.fallback=diagnostics.fallback_reason;
    r.vulkan_device=diagnostics.vk_renderer;
    r.last_error=worker->last_error(project);
    r.preview_bytes=options.preview_quota?options.preview_quota->configured_history():options.preview_bytes;
    r.disk_bytes=options.disk_bytes;
    r.auto_viewer_disk=options.auto_viewer_disk;
    r.viewer_disk_limit=rv::disk::limit(options);
    r.viewer_directory=rv::disk::directory(options).u8string();
    if(r.viewer_directory.empty())r.viewer_directory="Invalid folder (cache unavailable)";
    r.gpu_bytes=options.buffer_limit;
    r.preview_divisor=options.preview_divisor;
    r.compress=options.compress_preview;
    r.tools_available=ffmpeg_tools.available;
    r.tools_description=ffmpeg_tools.source+" ("+ffmpeg_tools.version+")";
    r.ffmpeg=ffmpeg_tools.ffmpeg;
    r.ffprobe=ffmpeg_tools.ffprobe;
    r.preparation_error=ffmpeg_tools.error;
    if(windows_runtime){
        const auto libraries=windows_runtime->diagnostics();
        r.mlt_libraries=libraries.ffmpeg_source;
        r.mlt_directory=libraries.ffmpeg_directory;
    }
    return r;
}
// The SDK allows us to modify menus only in this callback. REAPER owns the
// tree once inserted; no HMENU is kept across a menu rebuild or plugin unload.
int action_id(Command command) {
    for(const auto& action:actions) if(action.command==command) return action.numeric;
    return 0;
}
#include "native_toolbar.inc"
const char* appearance_state() {
    const auto* raw=GetExtState(appearance::section,appearance::key);
    return raw ? raw : "";
}
constexpr char reamier_menu_id[]="ReaMier main menu";
bool reamier_top_menu=false;
void build_menu(const char* name,void* native,int phase,bool row_context) {
    if(!name || !native) return;
    const bool own=std::strcmp(name,reamier_menu_id)==0;
    const bool tcp=std::strcmp(name,"Track control panel context")==0;
    const bool item=std::strcmp(name,"Media item context")==0;
    if(!own && !tcp && !item && (reamier_top_menu || std::strcmp(name,"Main extensions"))) return;
    const auto menu=static_cast<HMENU>(native);
    constexpr Command workspace_commands[]={Command::audio,Command::video};
    constexpr Command backend_commands[]={Command::backend_auto,Command::backend_cpu,Command::backend_gpu};
    const auto backend=worker ? worker->configuration().backend : RenderBackend::automatic;
    const char* current=GetExtState("ReaMier.UI","mode");
    if(phase==1) {
        const int mode=rm_workspace::menu_workspace(current ? current : "");
        for(int n=0;n<2;++n) {
            if(const int id=action_id(workspace_commands[n]))
                CheckMenuItem(menu,id,MF_BYCOMMAND | (mode==n+1 ? MF_CHECKED : MF_UNCHECKED));
        }
        const auto check=[&](Command cmd,bool on) {
            if(const int id=action_id(cmd)) CheckMenuItem(menu,id,MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
        };
        const auto visible=[](const char* field) {
            const char* value=GetExtState("ReaMier.UI",field);
            return value && *value=='1';
        };
        check(Command::effects,visible("controls"));
        check(Command::easing,visible("running.easing"));
        check(Command::project_panel,visible("project"));
        check(Command::command_log,visible("log"));
        check(Command::viewer,native_toolbar::state(Command::viewer)==1);
        check(Command::ram_preview,!rv::ram_preview_status().empty());
        const auto theme=appearance::parse(appearance_state());
        check(Command::ui_follow,theme==appearance::Theme::follow);
        check(Command::ui_dark,theme==appearance::Theme::dark);
        check(Command::ui_light,theme==appearance::Theme::light);
        check(Command::ruler_cache,show_ruler_bar);
        for(const auto command:backend_commands)check(command,studio_backend_choice(command)==backend);
        check(Command::lock_viewer,native_toolbar::state(Command::lock_viewer)==1);
        return;
    }
    if(phase!=0) return;
    const auto root=own ? menu : CreatePopupMenu();
    if(!root) return;
    const auto add=[](HMENU dest,Command command,const char* label,bool marked=false) {
        if(const int id=action_id(command))
            InsertMenu(dest,GetMenuItemCount(dest),MF_BYPOSITION|MF_STRING|(marked?MF_CHECKED:0),
                       static_cast<UINT_PTR>(id),label);
    };
    const auto submenu=[&](const char* label,auto populate) {
        if(const auto sub=CreatePopupMenu()) {
            populate(sub);
            InsertMenu(root,GetMenuItemCount(root),MF_BYPOSITION|MF_POPUP,reinterpret_cast<UINT_PTR>(sub),label);
        }
    };
    // Context menus must also be usable from Audio, where the row is hidden.
    submenu("Workspace",[&](HMENU sub) {
        add(sub,workspace_commands[0],"Audio");
        add(sub,workspace_commands[1],"Video");
        add(sub,Command::toolbar,"Show ReaMier toolbar");
        add(sub,Command::workspace_layout,"Layout...");
        add(sub,Command::reset_workspace,"Reset Workspace");
    });
    submenu("Panels",[&](HMENU sub) {
        add(sub,Command::viewer,"Show / Hide Viewer");
        add(sub,Command::ram_preview,"RAM Preview of Time Selection");
        add(sub,Command::effects,"Show Effect Controls");
        add(sub,Command::easing,"Show Easing");
        add(sub,Command::project_panel,"Show Project panel");
        add(sub,Command::command_log,"Show Command Log");
        add(sub,Command::dock_viewer,"Dock / Float Viewer");
        add(sub,Command::lock_viewer,"Toggle Viewer Lock");
        add(sub,Command::tabs,"Compositions and Viewer target...");
    });
    submenu("Create",[&](HMENU sub) {
        add(sub,Command::create_video,"Video Track");
        add(sub,Command::create_text,"Text Layer...");
        add(sub,Command::create_rectangle,"Rectangle Layer");
        add(sub,Command::create_ellipse,"Ellipse Layer");
        add(sub,Command::create_shape,"Polygon Layer");
        add(sub,Command::create_stroke,"Shape Stroke Layer");
        add(sub,Command::cloner,"Add Cloner to selection");
        add(sub,Command::create_solid,"Solid");
        add(sub,Command::create_adjustment,"Adjustment Layer");
        add(sub,Command::create_null,"Null");
    });
    submenu("Composition",[&](HMENU sub) {
        add(sub,Command::precompose,"Pre-compose selected items");
        add(sub,Command::open_composition,"Open selected composition");
        add(sub,Command::make_unique,"Make selected composition unique");
        add(sub,Command::apply_composition,"Return to parent");
    });
    if(!tcp && !item) {
        submenu("Settings",[&](HMENU settings) {
            if(const auto themes=CreatePopupMenu()) {
                add(themes,Command::ui_follow,"Follow REAPER Theme");
                add(themes,Command::ui_dark,"Studio Dark");
                add(themes,Command::ui_light,"Studio Light");
                add(themes,Command::scale_ui,"UI scale...");
                add(themes,Command::ruler_cache,"Cache bar on Arrange ruler",show_ruler_bar);
                InsertMenu(settings,GetMenuItemCount(settings),MF_BYPOSITION|MF_POPUP,
                           reinterpret_cast<UINT_PTR>(themes),"Appearance");
            }
            add(settings,Command::performance,"Preview and Memory...");
            if(const auto backends=CreatePopupMenu()) {
                add(backends,Command::backend_auto,"Automatic",backend==RenderBackend::automatic);
                add(backends,Command::backend_cpu,"CPU (Experimental)",backend==RenderBackend::cpu);
                add(backends,Command::backend_gpu,"GPU (Vulkan)",backend==RenderBackend::gpu);
                InsertMenu(settings,GetMenuItemCount(settings),MF_BYPOSITION|MF_POPUP,
                           reinterpret_cast<UINT_PTR>(backends),"Rendering Backend");
            }
        });
        submenu("Status",[&](HMENU status) {
            add(status,Command::status_overview,"Overview...");
            add(status,Command::status_sources,"Media Sources...");
            add(status,Command::status_rendering,"Rendering...");
            add(status,Command::status_environment,"Environment...");
            add(status,Command::status,"Full Diagnostics...");
        });
    }
    if(!row_context && !item) {
        add(root,Command::mark_video,"Mark selected tracks as Video (parks audio)");
        add(root,Command::mark_sound,"Return selected tracks to Sound (restores audio)");
        if(!tcp)add(root,Command::check_updates,"Check for Updates...");
    }
    if(!own)
        InsertMenu(menu,GetMenuItemCount(menu),MF_BYPOSITION|MF_POPUP,reinterpret_cast<UINT_PTR>(root),"ReaMier");
}
void on_custom_menu(const char* name,void* native,int phase) {
    build_menu(name,native,phase,false);
}
#include "tab_commands.inc"
void prepare_workspace(const std::string& mode,bool reset) {
    if(mode=="Audio") return;
    int sides[16];
    for(int i=0;i<16;++i) sides[i]=DockGetPosition(i);
    const char* saved=GetExtState("ReaMier.UI","Video.slot");
    const auto slots=rm_workspace::plan(sides,!reset && saved && *saved>='1' && *saved<='3' && !saved[1]);
    const std::string prefix="layout2."+mode+".";
    auto put=[&](const std::string& key,const std::string& value,bool persist=false) {
        SetExtState("ReaMier.UI",key.c_str(),value.c_str(),persist);
    };
    put(prefix+"default.project",std::to_string(slots.project));
    put(prefix+"default.controls",std::to_string(slots.controls));
    put(prefix+"default.viewer",std::to_string(slots.viewer));
    put(prefix+"default.log",std::to_string(slots.log));
    if(reset) {
        for(const char* role:{"project","controls","viewer","floating","log","log.hidden","easing","easing.hidden"})
            put(prefix+role,"",true);
        put(mode+".slot","0",true);
        // Invalidate outstanding saves before the next deferred UI callback.
        static unsigned long long generation=0;
        put(prefix+"epoch",std::to_string(++generation));
    }
}

struct GraphicPreset { Command command; const char *request,*title,*plugin; };
constexpr GraphicPreset graphics_presets[]={
    {Command::create_text,"text","Text","reamier.readout"},
    {Command::create_rectangle,"rectangle","Rectangle","reamier.shape_fill"},
    {Command::create_ellipse,"ellipse","Ellipse","reamier.ellipse"},
    {Command::create_shape,"polygon","Polygon","reamier.shape_fill"},
    {Command::create_stroke,"stroke","Stroke","reamier.shape_stroke"}
};
// No host pointers cross the synchronous Lua call. The caption prompt and
// glyph generation finish before Undo_BeginBlock2 and PreventUIRefresh.
std::string prepare_graphic(const GraphicPreset& preset,ReaProject* project) {
    static int script=0;
    if(!script) {
        const auto path=std::filesystem::u8path(GetResourcePath())/"UserPlugins"/"ReaMier"/"motion_layer.lua";
        script=AddRemoveReaScript(true,0,path.u8string().c_str(),true);
    }
    if(!script)throw std::runtime_error("Install the matching ReaMier layer scripts.");
    constexpr auto section="ReaMier.Motion";
    SetExtState(section,"result","",false);
    SetExtState(section,"request",preset.request,false);
    Main_OnCommandEx(script,0,project);
    SetExtState(section,"request","",false);
    const auto* raw=GetExtState(section,"result");
    const std::string result=raw ? raw : "";
    SetExtState(section,"result","",false);
    if(result.empty())return {};
    const auto entries=video::parse(result);
    if(entries.size()!=1 || entries.front().plugin!=preset.plugin ||
       (preset.command==Command::create_text && entries.front().maskHex.empty()))
        throw std::runtime_error("Invalid motion layer recipe");
    return result;
}

bool on_action(KbdSectionInfo*, int command, int, int, int, HWND) {
    Action* action = nullptr;
    for (auto& candidate : actions) if (candidate.numeric == command) action = &candidate;
    if (!action) return false;
    auto* project = EnumProjects(-1, nullptr, 0);
    // Retain old keymaps, native toolbar presets and ReaScripts.
    auto cmd=action->command==Command::compositing ? Command::video : action->command;
    rv::interrupt_idle();
    clog::emit(LogLevel::info,"command","invoked",std::string_view(action->id).substr(8));
    if(cmd==Command::ram_preview) {
        try {
            if(!rv::ram_preview_status().empty()) {
                rv::toggle_ram_preview(0,0);
                return true;
            }
            const auto pinned=std::atomic_load(&preview_route);
            if(!project || audio_workspace || (GetPlayStateEx(project)&5) || (pinned && pinned->editor==project))
                throw std::runtime_error("Stop playback and use the unlocked Viewer in Video.");
            double left=0,right=0;
            GetSet_LoopTimeRange2(project,false,false,&left,&right,false);
            if(!(0<=left && left<right))throw std::runtime_error("Select a time range in REAPER first.");
            rv::show();
            if(!rv::toggle_ram_preview(left,right,project,viewer_source(project)))
                throw std::runtime_error("RAM preview could not start. Check the Viewer and time selection.");
        } catch(const std::exception& e) {ShowMessageBox(e.what(),"ReaMier RAM preview",0);}
        return true;
    }
    if(cmd==Command::trace_start || cmd==Command::trace_save) {
        try {
            if(cmd==Command::trace_start) {
                rv::start_performance_capture();
                clog::emit(LogLevel::info,"viewer","performance capture started","8 seconds; Status > Save Viewer performance capture");
            } else {
                const auto result=rv::save_performance_capture(GetResourcePath());
                ShowMessageBox(result.c_str(),"ReaMier Viewer performance capture",0);
            }
        } catch(const std::exception& error) {ShowMessageBox(error.what(),"ReaMier Viewer performance capture",0);}
        return true;
    }
    if(cmd==Command::command_log) {
        const auto* mode=GetExtState("ReaMier.UI","mode");
        if(mode && std::strcmp(mode,"Audio")==0) {
            ShowMessageBox("The Command Log is available in Video.","ReaMier Command Log",0);
            return true;
        }
        const auto* shown=GetExtState("ReaMier.UI","running.log");
        if(shown && shown[0]=='1') return true;
        static int script=0;
        if(!script) {
            const auto path=std::filesystem::u8path(GetResourcePath())/"UserPlugins"/"ReaMier"/"command_log.lua";
            script=AddRemoveReaScript(true,0,path.u8string().c_str(),true);
        }
        if(script) Main_OnCommandEx(script,0,project);
        else clog::emit(LogLevel::error,"log","panel missing","Install the matching ReaMier panel scripts");
        return true;
    }
    // Status reports and a no-op selection never enter the project Undo/capture path.
    if(const auto view=studio_status_view(cmd)){
        if(!worker){ShowMessageBox("ReaMier is not initialized.",studio_status::title(*view),0);return true;}
        const auto text=studio_status::message(*view,studio_status_readback(project));
        ShowMessageBox(text.c_str(),studio_status::title(*view),0);
        return true;
    }
    if(const auto choice=studio_backend_choice(cmd)){
        if(!worker || (studio_status::changes_backend(worker->configuration().backend,*choice) &&
                       !set_renderer_backend(backend_name(*choice))))
            ShowMessageBox("Cannot apply the rendering backend.","ReaMier Settings",0);
        return true;
    }
    if(cmd==Command::scale_ui) {
        char input[32]{};
        std::snprintf(input,sizeof(input),"%d",ui_scale);
        if(!GetUserInputs("ReaMier UI scale",1,"Percent of system scale (75-200)",input,sizeof(input)))return true;
        const int next=appearance::parse_percent(input);
        if(!next) {
            ShowMessageBox("Enter a whole number from 75 to 200. Use 100 for the system scale.","ReaMier UI scale",0);
        } else if(next!=ui_scale) {
            const std::string wire="1:"+std::to_string(next);
            SetExtState(appearance::section,appearance::ui_scale_key,wire.c_str(),true);
            ui_scale=next;
            rv::set_ui_scale(next);
        }
        return true;
    }
    if(cmd==Command::ruler_cache) {
        show_ruler_bar=!show_ruler_bar;
        SetExtState(appearance::section,"rulerCache",show_ruler_bar?"1:on":"1:off",true);
        if(!show_ruler_bar)ruler_bar.clear();
        return true;
    }
    if(cmd==Command::ui_follow || cmd==Command::ui_dark || cmd==Command::ui_light) {
        const auto theme=cmd==Command::ui_follow ? appearance::Theme::follow :
                         cmd==Command::ui_light ? appearance::Theme::light : appearance::Theme::dark;
        if(appearance::should_write(appearance_state(),theme))
            SetExtState(appearance::section,appearance::key,appearance::wire(theme),true);
        refresh_theme(true);
        return true; // Profile chrome only: no project Undo, capture or renderer reset.
    }
    if(cmd==Command::check_updates) {
#ifdef _WIN32
        release_updater().check(REAMIER_VERSION,GetResourcePath(),update_notice);
#else
        update_notice("In-app installer updates are available on Windows only.\n"
                      "Official releases: https://github.com/zkamiyama/ReaMier/releases");
#endif
        return true;
    }
    if(cmd==Command::toolbar) {
        try { native_toolbar::show(project); }
        catch(const std::exception& e) { ShowMessageBox(e.what(),"ReaMier",0); }
        return true;
    }
    const bool reset=cmd==Command::reset_workspace;
    if(reset) {
        const char* raw=GetExtState("ReaMier.UI","mode");
        const int mode=rm_workspace::menu_workspace(raw?raw:"");
        if(mode<2) {
            ShowMessageBox("Choose Video first.","ReaMier",0);
            return true;
        }
        cmd=Command::video;
    }
    if(cmd==Command::viewer || cmd==Command::show_viewer || cmd==Command::dock_viewer) {
        try {
            if(cmd==Command::viewer) rv::toggle();
            else rv::show(cmd==Command::dock_viewer);
        }
        catch(const std::exception& e) { ShowMessageBox(e.what(),"ReaMier Viewer",0); }
        return true;
    }
    if(cmd==Command::lock_viewer) { toggle_viewer(project); return true; }
    if(cmd==Command::audio || cmd==Command::video) {
        try {
            switch_workspace(project,cmd==Command::audio);
            project=EnumProjects(-1,nullptr,0);
            const char* mode=cmd==Command::audio?"Audio":"Video";
            prepare_workspace(mode,reset);
            SetExtState("ReaMier.UI","mode",mode,false);
        } catch(const std::exception& e) { ShowMessageBox(e.what(),"ReaMier",0); return true; }
    }
    if (cmd==Command::project_panel || cmd==Command::effects || cmd==Command::easing || cmd==Command::tabs || cmd==Command::workspace_layout ||
        cmd==Command::audio || cmd==Command::video) {
        static int panels[4]{};
        const bool easePanel=cmd==Command::easing;
        const bool controls=action->command==Command::effects;
        const bool workspace=!controls && !easePanel && cmd!=Command::project_panel;
        int& panel=panels[easePanel ? 3 : workspace ? 2 : controls ? 1 : 0];
        if (!panel) {
            const auto path=std::filesystem::u8path(GetResourcePath())/"UserPlugins"/"ReaMier"/(easePanel ? "easing.lua" : workspace ? "workspace.lua" : controls ? "effect_controls.lua" : "project_panel.lua");
            panel=AddRemoveReaScript(true,0,path.u8string().c_str(),true);
        }
        if (panel) {
            const char* request=cmd==Command::tabs?"tabs.request":cmd==Command::workspace_layout?"layout.request":nullptr;
            if(request)SetExtState("ReaMier.UI",request,"1",false);
            Main_OnCommandEx(panel,0,project);
            if(request)SetExtState("ReaMier.UI",request,"",false);
        }
        else ShowMessageBox("Install the ReaMier panel scripts","ReaMier",0);
        return true;
    }
    if (action->command == Command::open_composition || action->command == Command::apply_composition) {
        try {
            if (action->command == Command::open_composition) composition_action(project,true);
            else return_to_parent(project);
            TrackList_AdjustWindows(false);
            UpdateArrange();
        } catch (const std::exception& error) {
            worker->error(project,error.what());
            ShowMessageBox(error.what(),"ReaMier",0);
        }
        return true;
    }
    const auto* preset=std::find_if(std::begin(graphics_presets),std::end(graphics_presets),
        [cmd](const auto& p){return cmd==p.command;});
    const bool motion=preset!=std::end(graphics_presets);
    std::string recipe,kind;
    if(motion || cmd==Command::cloner) {
        if(!project || (GetPlayStateEx(project)&4) || pending_render || in_native_render_command ||
           GetCurrentProjectInLoadSave())return true;
        if(motion) {
            const auto before=native_tabs::load_generation;
            const auto scope=active_scope(project);
            const auto revision=GetProjectStateChangeCount(project);
            kind=cmd==Command::create_text ? "text" : "shape";
            try { recipe=prepare_graphic(*preset,project); }
            catch(const std::exception& e) { ShowMessageBox(e.what(),"ReaMier",0);return true; }
            if(project!=EnumProjects(-1,nullptr,0) || before!=native_tabs::load_generation)return true;
            const bool current=!GetCurrentProjectInLoadSave() && !pending_render && !in_native_render_command &&
                revision==GetProjectStateChangeCount(project) && scope==active_scope(project);
            if(!video::motion_insert(kind,current,!recipe.empty(),GetPlayStateEx(project)&4))return true;
        }
    }
    bool undo = action->command != Command::refresh && action->command != Command::prepare_render && action->command != Command::native_chain && action->command != Command::status && action->command != Command::cancel_render && action->command != Command::performance && action->command != Command::render_backend;
    if (undo) { Undo_BeginBlock2(project); PreventUIRefresh(1); }
    try {
        const auto op = action->command;
        if(motion)create_layer(project,kind,false,0,recipe,preset->title);
        else if(op==Command::feedback) {
            auto items=video_selection(project);
            if(items.empty()) throw std::runtime_error("Select a Video item");
            char value[64]="0.5";
            if(GetUserInputs("Feedback",1,"Decay 0 to 1 (0 removes)",value,sizeof(value))){
                auto d=read_json(value).get<double>();
                if(!std::isfinite(d) || d<0 || d>1) throw std::runtime_error("Decay must be 0 to 1");
                for(auto* item:items) set_take_text(GetActiveTake(item),"P_EXT:ReaMier.feedback",d?value:"");
            }
        } else if(op==Command::bake || op==Command::toggle_bake) bake_selected(project,op==Command::toggle_bake);
        else if (op == Command::openfx) {
            const auto items=video_selection(project);
            if (items.empty()) throw std::runtime_error("Select a Video item first");
            const char* key="P_EXT:ReaMier.openfx";
            auto current=take_text(GetActiveTake(items.front()),key);
            const auto services=Renderer().openfx_filters();
            for (std::size_t page=0;;) {
                std::string list="Current (first take): "+(current.empty() ? "None" : current)+"\n0   Remove filter\n";
                if (services.empty()) list+="No OpenFX filters registered. Check MLT OpenFX and OFX_PLUGIN_PATH, then restart REAPER.";
                for (auto i=page;i<services.size() && i<page+16;++i)
                    list+=std::to_string(i+1)+"   "+services[i].substr(7)+"\n";
                if (services.size()>16) list+="\nEnter + for next page.";
                ShowMessageBox(list.c_str(),"ReaMier OpenFX",0);
                char value[24]{};
                if (!GetUserInputs("OpenFX on selected takes",1,"Filter number (0 removes)",value,sizeof(value))) break;
                if (std::strcmp(value,"+")==0) {
                    page=page+16<services.size() ? page+16 : 0;
                    continue;
                }
                const std::string input=value;
                if (input.empty() || input.find_first_not_of("0123456789")!=std::string::npos)
                    throw std::runtime_error("Enter a filter number");
                const auto desired=std::stoull(input);
                const auto rejected=services.size()+1;
                const auto selected=select_plugin(rejected,desired,desired<=services.size());
                if (selected==rejected) throw std::runtime_error("OpenFX filter not found");
                for (auto* item:items)
                    set_take_text(GetActiveTake(item),key,selected ? services[selected-1] : "");
                break;
            }
        } else if (op==Command::boundary_mode) {
            const auto items=video_selection(project);
            if (items.empty()) throw std::runtime_error("Select composition instances");
            for (auto* item:items)
                if (read_json(take_text(GetActiveTake(item),layer_key)).value("kind","")!="composition")
                    throw std::runtime_error("Select composition instances only");
            char mode[16]="0";
            if (GetUserInputs("Instance color transform",1,"0 Auto / 1 Color / 2 View / 3 Bypass",mode,sizeof(mode))) {
                if (std::strlen(mode)!=1 || mode[0]<'0' || mode[0]>'3') throw std::runtime_error("Invalid transform");
                for (auto* item:items) set_item_text(item,"P_EXT:ReaMier.boundary",mode);
            }
        } else if (op==Command::root_profile || op==Command::comp_profile ||
                   op==Command::ocio_settings || op==Command::placebo_finish) {
            if (!active_scope(project).empty()) throw std::runtime_error("Edit these settings in Root");
            auto edit_field=[&](const std::string& key,const char* title,const char* label,std::string initial) {
                char buf[4096]{};
                if (GetProjExtState(project,"ReaMier",key.c_str(),buf,sizeof(buf))<=0)
                    std::strncpy(buf,initial.c_str(),sizeof(buf)-1);
                if (!GetUserInputs(title,1,label,buf,sizeof(buf))) throw std::runtime_error("Configuration cancelled");
                return std::string(buf);
            };
            if (op==Command::placebo_finish) {
                char old[8]{};
                GetProjExtState(project,"ReaMier","placebo_finish",old,sizeof(old));
                SetProjExtState(project,"ReaMier","placebo_finish",old[0]=='1' ? "0" : "1");
            } else if (op==Command::ocio_settings) {
                auto path=edit_field("ocio_config","OCIO","Config file","");
                auto display=edit_field("ocio_display","OCIO","sRGB display","sRGB");
                auto view=edit_field("ocio_view","OCIO","View","");
                SetProjExtState(project,"ReaMier","ocio_config",path.c_str());
                SetProjExtState(project,"ReaMier","ocio_display",display.c_str());
                SetProjExtState(project,"ReaMier","ocio_view",view.c_str());
            } else {
                const bool root=op==Command::root_profile;
                std::string key="working.";
                if (!root) {
                    const auto items=video_selection(project);
                    if (items.size()!=1) throw std::runtime_error("Select one composition in Root");
                    Clip selected;
                    read_layer(selected,read_json(take_text(GetActiveTake(items.front()),layer_key)));
                    if (selected.kind!=LayerKind::composition) throw std::runtime_error("Select a composition");
                    key+=selected.source_id;
                }
                char value[128]{};
                if (GetProjExtState(project,"ReaMier",key.c_str(),value,sizeof(value))<=0)
                    std::strncpy(value,root ? "8,srgb" : "inherit,inherit",sizeof(value)-1);
                if (GetUserInputs(root ? "Root working profile" : "Shared composition (inherit allowed)",2,
                    "8 / 16 / 16f / 32f,srgb / linear / rec709 / acescg",value,sizeof(value))) {
                    Working parsed;
                    if (!parse_working(value,parsed,root)) throw std::runtime_error("Invalid precision or color space");
                    SetProjExtState(project,"ReaMier",key.c_str(),parsed.depth || parsed.space ? value : "");
                }
            }
            MarkProjectDirty(project);

        } else if (op == Command::dissolve_mode) {
            if (!active_scope(project).empty()) throw std::runtime_error("Change transition settings in Root");
            char old[16]{};
            GetProjExtState(project,"ReaMier","auto_dissolve",old,sizeof(old));
            SetProjExtState(project,"ReaMier","auto_dissolve",std::strcmp(old,"0")==0 ? "1" : "0");
            MarkProjectDirty(project);

        } else if (op == Command::make_unique) composition_action(project,false);
        else if (op == Command::set_parent || op == Command::clear_parent || op == Command::set_parent_keep_world || op == Command::clear_parent_keep_world || op == Command::bake_parent)
            update_parent(project,op==Command::set_parent || op==Command::set_parent_keep_world,op==Command::bake_parent);
        else if (op == Command::reset_parent_offset) {
            for (auto* item : video_selection(project)) set_item_text(item,keys_key,"");
        }
        else if (op == Command::create_adjustment) create_layer(project,"adjustment",false);
        else if (op == Command::pick_solid) {
            int native=0xffffff;
            if (GR_SelectColor(nullptr,&native)) {
                int red=0,green=0,blue=0;
                ColorFromNative(native,&red,&green,&blue);
                create_layer(project,"solid",false,(red<<16)|(green<<8)|blue);
            }
        }
        else if (op == Command::create_solid) create_layer(project,"solid",false);
        else if (op == Command::create_null || op == Command::parent_null) create_layer(project,"null",op == Command::parent_null);
        else if (op == Command::precompose) create_layer(project,"composition",false);
        else if (op == Command::set_raw || op == Command::clear_raw) {
            const auto items = video_selection(project);
            const bool attach = op == Command::set_raw;
            if (items.size() < (attach ? 2u : 1u)) throw std::runtime_error("Select the parent first in track order, then its children");
            const auto id = attach ? item_text(items[0],"GUID") : "";
            if (attach) {
                for (auto* item : items)
                    if (item_text(item,owner_key)!=item_text(items.front(),owner_key))
                        throw std::runtime_error("Select items in one composition");
                std::set<std::string> children;
                for (std::size_t i=1; i<items.size(); ++i) children.insert(item_text(items[i],"GUID"));
                std::map<std::string,std::string> links;
                for (int i=0; i<CountTracks(project); ++i) {
                    auto* track = GetTrack(project,i);
                    for (int j=0; j<CountTrackMediaItems(track); ++j) {
                        auto* item = GetTrackMediaItem(track,j);
                        links[item_text(item,"GUID")] = item_text(item,parent_key);
                    }
                }
                std::set<std::string> visited;
                for (auto key = id; !key.empty(); key = links[key])
                    if (!visited.insert(key).second || children.count(key)) throw std::runtime_error("This parent would create a cycle");
            }
            for (std::size_t i=attach ? 1 : 0; i<items.size(); ++i) set_item_text(items[i],parent_key,id);
        } else if (op == Command::select_members || op == Command::select_children || op == Command::uncompose) {
            const auto items = video_selection(project);
            if (items.size()!=1) throw std::runtime_error("Select one Video item");
            auto* item = items.front();
            const auto data = read_json(take_text(GetActiveTake(item),layer_key));
            const bool children = op == Command::select_children;
            const auto id = children ? item_text(item,"GUID") : data.value("source",std::string{});
            if (id.empty()) throw std::runtime_error("Select a composition");
            std::vector<MediaItem*> members;
            for (int i=0; i<CountTracks(project); ++i) {
                auto* track = GetTrack(project,i);
                for (int j=0; j<CountTrackMediaItems(track); ++j) {
                    auto* candidate = GetTrackMediaItem(track,j);
                    if (item_text(candidate,children ? parent_key : owner_key)==id) members.push_back(candidate);
                    if (op != Command::uncompose) continue;
                    if (item_text(candidate,parent_key)==item_text(item,"GUID"))
                        throw std::runtime_error("Detach children before uncomposing");
                    for (int k=0; k<CountTakes(candidate); ++k) {
                        auto* take=GetTake(candidate,k);
                        if (!take || (candidate==item && take==GetActiveTake(item))) continue;
                        const auto raw=take_text(take,layer_key);
                        if (raw.empty()) continue;
                        const auto layer=read_json(raw);
                        if (layer.is_object() && layer.value("source",std::string{})==id)
                            throw std::runtime_error("Remove shared composition takes before uncomposing");
                    }
                }
            }
            if (op == Command::uncompose) {
                auto* take = GetActiveTake(item);
                if (std::abs(GetMediaItemInfo_Value(item,"D_POSITION") - data.at("start").get<double>()) > 1e-8 ||
                    std::abs(GetMediaItemInfo_Value(item,"D_LENGTH") - data.at("duration").get<double>()) > 1e-8 ||
                    std::abs(GetMediaItemTakeInfo_Value(take,"D_PLAYRATE") - 1) > 1e-8 ||
                    std::abs(GetMediaItemTakeInfo_Value(take,"D_STARTOFFS")) > 1e-8 ||
                    data.value("reverse",false) || TakeFX_GetCount(take) != 0)
                    throw std::runtime_error("Restore the original composition timing and remove its Take FX before uncomposing");
            }
            if (op==Command::uncompose && CountTakes(item)>1)
                throw std::runtime_error("Move alternate takes to another item before uncomposing");
            if (members.empty()) throw std::runtime_error("No linked items");
            clear_scope_selection(project);
            if(op==Command::uncompose) {
                const auto parent=item_text(item,owner_key);
                std::map<std::string,MediaTrack*> targets;
                for(int i=0;i<CountTracks(project);++i) {
                    auto* t=GetTrack(project,i);
                    if(video_track(t) && track_scope(t)==parent)targets[guid(GetTrackGUID(t))]=t;
                }
                std::vector<std::pair<MediaItem*,MediaTrack*>> moved;
                try {
                    for(auto* member:members) {
                        auto* src=GetMediaItemTrack(member);
                        auto dest=targets.find(track_text(src,"P_EXT:ReaMier.origin"));
                        auto* target=dest==targets.end()?GetMediaItemTrack(item):dest->second;
                        if(track_scope(src)==id && !MoveMediaItemToTrack(member,target))
                            throw std::runtime_error("Cannot restore composition track");
                        moved.emplace_back(member,src);
                        set_item_text(member,owner_key,parent);
                    }
                    if(!DeleteTrackMediaItem(GetMediaItemTrack(item),item))
                        throw std::runtime_error("Cannot remove composition item");
                } catch(...) {
                    for(auto [member,src]:moved) {
                        if(GetMediaItemTrack(member)!=src)MoveMediaItemToTrack(member,src);
                        set_item_text(member,owner_key,id);
                    }
                    throw;
                }
            }
            for(auto* member:members)SetMediaItemSelected(member,true);
        } else if (op == Command::bypass_adjustment || op == Command::toggle_adjustment || op == Command::set_solid_color ||
                   op == Command::add_mask_transform || op == Command::reverse_comp) {
            const auto items = video_selection(project);
            if (items.size()!=1) throw std::runtime_error("Select one Video item");
            auto* take = GetActiveTake(items.front());
            auto data = read_json(take_text(take,layer_key));
            const auto kind = data.value("kind",std::string{});
            if (op == Command::bypass_adjustment) {
                if (kind!="adjustment") throw std::runtime_error("Select an adjustment layer");
                data["bypass"] = !data.value("bypass",false);
            } else if (op == Command::toggle_adjustment) {
                if (kind=="adjustment" && data.value("converted",false)) data = nullptr;
                else if (kind=="adjustment") data["bypass"] = !data.value("bypass",false);
                else if (kind.empty()) data = Json{{"kind","adjustment"},{"converted",true}};
                else throw std::runtime_error("Select a media or adjustment item");
            } else if (op == Command::set_solid_color && kind=="solid") {
                char color[64]="FFFFFF";
                if (GetUserInputs("Solid color",1,"RGB hex",color,sizeof(color))) {
                    if (std::strlen(color)!=6 || std::strspn(color,"0123456789abcdefABCDEF")!=6)
                        throw std::runtime_error("Use six hex digits, for example FF8040");
                    data["rgb"]=std::stoul(color,nullptr,16);
                }
            } else if (op == Command::add_mask_transform && kind=="adjustment") {
                const auto mask = data.value("mask_fx",std::string{});
                bool found = false;
                for (int index=0; index<TakeFX_GetCount(take); ++index)
                    if (!mask.empty() && guid(TakeFX_GetFXGUID(take,index)) == mask) found = true;
                for(const auto& e:video::parse(take_text(take,stack_key)))
                    if(e.id==mask) found=true;
                if(!found) data["mask_fx"]=append_video(nullptr,take,REAMIER_SERVICE_TRANSFORM);
            } else if (op == Command::reverse_comp && kind=="composition") data["reverse"]=!data.value("reverse",false);
            else throw std::runtime_error("Select the corresponding layer type");
            set_take_text(take,layer_key,data.is_null() ? "" : data.dump());
        } else if (action->command == Command::create_video) {
            const int index = CountTracks(project);
            InsertTrackAtIndex(index, true);
            auto* track = GetTrack(project, index);
            set_track_text(track, "P_EXT:ReaMier.kind", "video");
            set_scope(track,active_scope(project));
            set_track_text(track, "P_NAME", "Video");
            SetOnlyTrackSelected(track);
        } else if (action->command == Command::mark_video || action->command == Command::mark_sound) {
            const bool video = action->command == Command::mark_video;
            if (!CountSelectedTracks(project)) throw std::runtime_error("Select one or more tracks first");
            for(int i=0;i<CountSelectedTracks(project);++i)
                if(track_scope(GetSelectedTrack(project,i))!=active_scope(project))
                    throw std::runtime_error("Select tracks in the current composition");
            if (video) {
                // Validate the entire selection before parking any audio.
                std::set<MediaTrack*> selected;
                for (int i = 0; i < CountSelectedTracks(project); ++i) {
                    auto* track = GetSelectedTrack(project, i);
                    selected.insert(track);
                    if (GetMediaTrackInfo_Value(track, "I_NCHAN") > 64)
                        throw std::runtime_error("Video tracks support at most 64 native audio channels");
                }
                for (int i = 0; i < CountTracks(project); ++i) {
                    auto* child = GetTrack(project, i);
                    if (selected.count(child) || video_track(child)) continue;
                    for (auto* parent = GetParentTrack(child); parent; parent = GetParentTrack(parent))
                        if (selected.count(parent))
                            throw std::runtime_error("Move Sound children outside this folder or select them for Video too");
                }
            }
            for (int i = 0; i < CountSelectedTracks(project); ++i) {
                auto* track = GetSelectedTrack(project, i);
                set_track_text(track, "P_EXT:ReaMier.kind", video ? "video" : "sound");
                if(video)set_scope(track,active_scope(project));
                if (!video) {
                    set_track_text(track, "P_EXT:ReaMier.solo", "");
                    park_native_fx(track, nullptr, false);
                    for (int fx = TrackFX_GetCount(track) - 1; fx >= 0; --fx)
                        if (is_plugin(fx_id(track, nullptr, fx), REAMIER_PLUGIN_AUDIO_GATE)) TrackFX_Delete(track, fx);
                }
            }
        } else if (action->command == Command::video_size) {
            const auto snapshot = worker->snapshot(project);
            const auto initial = std::to_string(snapshot ? snapshot->scene.width : 1920) + "," + std::to_string(snapshot ? snapshot->scene.height : 1080);
            char values[128]{};
            std::strncpy(values, initial.c_str(), sizeof(values) - 1);
            if (GetUserInputs("Project video dimensions", 2, "Width (pixels),Height (pixels)", values, sizeof(values))) {
                const std::string text(values);
                const auto comma = text.find(',');
                std::size_t width_end = 0, height_end = 0;
                if (comma == std::string::npos) throw std::runtime_error("Enter width and height in pixels");
                const int width = std::stoi(text.substr(0, comma), &width_end);
                const int height = std::stoi(text.substr(comma + 1), &height_end);
                if (width_end != comma || height_end != text.size() - comma - 1 || !set_video_size(project, width, height))
                    throw std::runtime_error("Canvas exceeds the selected renderer limit (CPU 4096 x 2304, Vulkan up to 8192 x 4608 pixels)");
            }
        } else if (action->command == Command::performance) {
            auto cfg=worker->configuration();
            char value[4096]{};
            const auto old=host::preview_dialog(cfg);
            std::strncpy(value,old.c_str(),sizeof(value)-1);
            const auto labels="Preview RAM (Auto or MiB),Viewer disk (GiB or Auto),"
                "LZ4 (0 off; 1 on),Preview divisor (1/2/3/4/8),GPU buffer (16-1024 MiB),"
                "Cache parent (+ViewerCache),extrawidth=220,separator=|";
            const auto title="ReaMier Preview and Memory - Auto disk limit "+studio_status::disk_size(cfg.viewer_auto_bytes);
            if(GetUserInputs(title.c_str(),6,labels,value,sizeof(value))){
                if(std::strlen(value)>=sizeof(value)-1 || !host::read_preview_dialog(value,cfg))
                    throw std::runtime_error("Check the preview settings. Use Auto, whole GiB or 0 (off) for Viewer disk. "
                                             "Enter an absolute parent folder or Default.");
                configure_preview_quota(cfg);
                worker->configure(cfg);
                const auto saved=host::preview_performance(cfg);
                SetExtState("ReaMier","performance",saved.c_str(),true);
                SetExtState("ReaMier","viewer_cache_parent",cfg.viewer_cache_parent.c_str(),true);
            }
        } else if (action->command == Command::render_backend) {
            char value[32]{};
            std::strncpy(value, backend_name(worker->configuration().backend), sizeof(value) - 1);
            if (GetUserInputs("ReaMier rendering backend", 1, "Backend (auto / cpu [Experimental] / gpu)", value, sizeof(value)))
                if (!set_renderer_backend(value)) throw std::runtime_error("Choose auto, cpu or gpu");
        } else if (action->command == Command::prepare_render) {
            begin_render_preparation(project, 40015, 0);
        } else if (action->command == Command::cancel_render) {
            pending_render.reset();
        } else if (action->command == Command::status) {
            const auto snapshot = worker->snapshot(project);
            std::size_t ready = 0, total = 0;
            if (snapshot) {
                total = snapshot->scene.media.size();
                for (const auto& asset : snapshot->scene.media) if (asset.state == MediaState::ready) ++ready;
            }
            std::string message = "Prepared video sources: " + std::to_string(ready) + " / " + std::to_string(total);
            char auto_state[16]{};
            if (auto* root=project_root(project)) GetProjExtState(root,"ReaMier","auto_dissolve",auto_state,sizeof(auto_state));
            message += std::strcmp(auto_state,"0")==0 ? "\nAutomatic dissolves: off" : "\nAutomatic dissolves: on";
            message += "\nVideo pipeline: 8-bit SDR, square pixels, progressive. HDR is tone mapped.";
            if (snapshot) {
                message += "\nActive preview proxies: " + std::to_string(snapshot->proxies.size());
                message += snapshot->native_background ? "\nSound video background: on" : "\nSound video background: off";
                for (const auto& track : snapshot->scene.tracks) if (track.solo) {
                    message += "\nVideo solo active. Use Clear all Video solos to restore other tracks.";
                    break;
                }
                if (!snapshot->export_error.empty())
                    message += "\n" + snapshot->export_error;
            }
            if (snapshot && snapshot->non_visual_items)
                message += "\nSkipped non-visual items: " + std::to_string(snapshot->non_visual_items)
                    + ". Use Associate original video for extracted audio, or move to Sound for playback.";
            if (snapshot) for (const auto& entry : snapshot->media_errors) {
                if (entry.second == snapshot->export_error) continue;
                if (message.size() > 4096) { message += "\n…"; break; }
                message += "\n" + entry.second;
            }
            message += "\n\nVideo input: original file, on-demand FFmpeg library decoding. No automatic intermediate.";
            message += "\n\nSound uses REAPER's own decoder path. Independent native video decoding is not exposed by the public REAPER SDK.";
            if (windows_runtime) {
                const auto libraries = windows_runtime->diagnostics();
                message += "\n\nMLT FFmpeg libraries: " + libraries.ffmpeg_source + "\n" + libraries.ffmpeg_directory;
            }
            const auto render = worker->diagnostics();
            message += "\n\nRendering: " + std::string(backend_name(worker->configuration().backend))
                + " (last frame: " + render.active_backend + ")";
            if (!render.vk_renderer.empty()) message += "\nVulkan: " + render.vk_renderer;
            if (!render.fallback_reason.empty()) message += "\n" + render.fallback_reason;
            if (pending_render) message += "\nRender preparation is in progress. You can continue editing or cancel preparation from Actions.";
            const auto error = worker->last_error(project);
            if (!error.empty() && (!snapshot || error != snapshot->export_error)) message += "\n\n" + error;
            ShowMessageBox(message.c_str(), "ReaMier", 0);
        } else if (action->command == Command::background) {
            char state[8]{};
            GetProjExtState(project, "ReaMier", "native_background", state, sizeof(state));
            SetProjExtState(project, "ReaMier", "native_background", !std::strcmp(state, "0") ? "1" : "0");
            MarkProjectDirty(project);
        } else if (action->command == Command::clear_solo) {
            for (int i = 0; i < CountTracks(project); ++i) {
                auto* track = GetTrack(project, i);
                if (video_track(track) && track_scope(track)==active_scope(project)) {
                    set_track_text(track, "P_EXT:ReaMier.solo", "");
                    SetMediaTrackInfo_Value(track, "I_SOLO", 0);
                }
            }
        } else if (action->command == Command::detach) {
            if (!CountSelectedMediaItems(project)) throw std::runtime_error("Select items to clear their video association");
            for (int i = 0; i < CountSelectedMediaItems(project); ++i)
                if (auto* take = GetActiveTake(GetSelectedMediaItem(project, i)))
                    set_take_text(take, "P_EXT:ReaMier.video_reference", "");
        } else if (action->command == Command::solo) {
            for (int i = 0; i < CountSelectedTracks(project); ++i) {
                auto* track = GetSelectedTrack(project, i);
                if (video_track(track) && track_scope(track)==active_scope(project))
                    set_track_text(track, "P_EXT:ReaMier.solo", track_text(track, "P_EXT:ReaMier.solo") == "1" ? "0" : "1");
            }
        } else if (action->command == Command::associate_video) {
            if (CountSelectedMediaItems(project) == 0)
                throw std::runtime_error("Select the extracted audio items to associate with their original video");
            char filename[4096]{};
            char source_origin[128] = "0";
            if (GetUserFileNameForRead(filename, "Choose the original video", "") &&
                GetUserInputs("Associated video timing", 1, "Video seconds at audio source zero:", source_origin, sizeof(source_origin))) {
                std::size_t consumed = 0;
                const double origin = std::stod(source_origin, &consumed);
                if (consumed != std::strlen(source_origin) || !std::isfinite(origin))
                    throw std::runtime_error("Enter a finite source origin in seconds");
                const auto reference = Json{{"schema", 1}, {"path", filename}, {"source_origin", origin}}.dump();
                for (int i = 0; i < CountSelectedMediaItems(project); ++i)
                    if (auto* take = GetActiveTake(GetSelectedMediaItem(project, i)))
                        set_take_text(take, "P_EXT:ReaMier.video_reference", reference);
            }
        } else if (action->command == Command::time_remap) {
            add_time_remap(project);
        } else if (action->command == Command::native_chain || action->command == Command::opacity ||
                   action->command == Command::transform || action->command == Command::brightness || action->command == Command::cloner) {
            const bool show = action->command == Command::native_chain;
            const char* plugin = action->command == Command::cloner ? "reamier.cloner" : action->command == Command::opacity ? REAMIER_SERVICE_OPACITY : action->command == Command::transform ? REAMIER_SERVICE_TRANSFORM : REAMIER_SERVICE_BRIGHTNESS;
            bool handled = false;
            for (int i = 0; i < CountSelectedMediaItems(project); ++i) {
                auto* item = GetSelectedMediaItem(project, i);
                auto* take = GetActiveTake(item);
                if (!take || !video_track(GetMediaItemTrack(item)) || item_text(item,owner_key)!=active_scope(project)) continue;
                handled = true;
                if (show) { TakeFX_Show(take, 0, 1); break; }
                append_video(nullptr,take,plugin);
            }
            if (!handled) for (int i = 0; i < CountSelectedTracks(project); ++i) {
                auto* track = GetSelectedTrack(project, i);
                if (!video_track(track) || track_scope(track)!=active_scope(project)) continue;
                handled = true;
                if (show) { TrackFX_Show(track, 0, 1); break; }
                append_video(track,nullptr,plugin);
            }
            if (!handled) throw std::runtime_error("Select a Video item or Video track first");
        }
        if (action->command == Command::refresh) {
            worker->clear_error(project);
            worker->reset_renderer();
        }
        if (action->command != Command::prepare_render && action->command != Command::status &&
            action->command != Command::cancel_render && action->command != Command::native_chain &&
            action->command != Command::performance && action->command != Command::render_backend)
            capture_project(project, true, action->command == Command::refresh);
    } catch (const std::exception& error) {
        worker->error(project, error.what());
        clog::emit(LogLevel::error,"command","failed",action->label);
        ShowMessageBox(error.what(), "ReaMier", 0);
    }
    if (undo) { PreventUIRefresh(-1); Undo_EndBlock2(project, action->label, UNDO_STATE_ALL); }
    TrackList_AdjustWindows(false); UpdateArrange();
    return true;
}
bool native_split_action(int command) {
    switch (command) {
    case 40012: case 40061: case 40186: case 40196: case 40732:
    case 40746: case 40748: case 40757: case 40759: case 40931:
    case 40932: case 41839: case 41840: case 42575: case 42577:
    case 43168: case 43169: case 43170: case 43171: case 43172:
    case 43173: case 43178: case 43179: case 43180: return true;
    default: return false;
    }
}
bool on_main_action(int command, int flag) {
    if (on_action(nullptr, command, 0, 0, 0, nullptr)) return true;
    const bool splitting = native_split_action(command);
    if ((splitting && in_native_split_command) || (!splitting &&
        (in_native_render_command || (command != 40015 && command != 41824)))) return false;
    auto* project = EnumProjects(-1, nullptr, 0);
    bool has_video = false;
    for (int i = 0; i < CountTracks(project); ++i) has_video = has_video || video_track(GetTrack(project, i));
    if (!has_video) return false;
    suspend_thumbnails();
    rv::interrupt_idle();
    if (splitting) {
        // Capture the full native curves before REAPER clips them at the split.
        // Keep the native operation and any required FX inheritance in one Undo.
        const char* native_label = kbd_getTextFromCmd(command, nullptr);
        const std::string label = native_label && *native_label ? native_label : "Split Video items";
        Undo_BeginBlock2(project);
        PreventUIRefresh(1);
        capture_project(project);
        const auto before = worker->snapshot(project);
        if (before && before->error.empty()) {
            in_native_split_command = true;
            Main_OnCommandEx(command, flag, project);
            in_native_split_command = false;
            capture_project(project);
        }
        PreventUIRefresh(-1);
        Undo_EndBlock2(project, label.c_str(), UNDO_STATE_ALL);
        const auto after = worker->snapshot(project);
        if (after && !after->error.empty()) ShowMessageBox(after->error.c_str(), "ReaMier: split preparation failed", 0);
        return true;
    }
    if (command == 40015) {
        begin_render_preparation(project, command, flag);
        return true;
    }
    // The immediate-render action is synchronous for scripts. The interactive
    // Render dialog uses the cancellable, nonblocking preparation above.
    if (!prepare_project(project)) {
        if(std::getenv("REAMIER_CLI_STATUS")) return true;
        ShowMessageBox(get_last_error(project), "ReaMier: video preparation failed", 0);
        return true;
    }
    in_native_render_command = true;
    Main_OnCommandEx(command, flag, project);
    in_native_render_command = false;
    const auto error = worker->last_error(project);
    if (!error.empty() && !std::getenv("REAMIER_CLI_STATUS")) ShowMessageBox(error.c_str(), "ReaMier: export contains a video error", 0);
    return true;
}
bool on_keyboard_action(KbdSectionInfo* section, int command, int, int, int, HWND) {
    if (section && section->uniqueID != 0) return false;
    return on_main_action(command, 0);
}

void* version_vararg(void**, int) { return const_cast<char*>(get_version()); }
void* decoder_capabilities_vararg(void**, int) { return const_cast<char*>(get_decoder_capabilities()); }
void* render_diagnostics_vararg(void**, int) { return const_cast<char*>(get_render_diagnostics()); }
void* set_renderer_vararg(void** args, int count) {
    return reinterpret_cast<void*>(static_cast<intptr_t>(count == 1 && set_renderer_backend(static_cast<const char*>(args[0]))));
}
void* native_media_info_vararg(void** args, int count) { return const_cast<char*>(get_native_media_info(count ? static_cast<const char*>(args[0]) : nullptr)); }
void* error_vararg(void** args, int count) { return const_cast<char*>(get_last_error(count ? static_cast<ReaProject*>(args[0]) : nullptr)); }
void* prepare_vararg(void** args, int count) { return reinterpret_cast<void*>(static_cast<intptr_t>(prepare_project(count ? static_cast<ReaProject*>(args[0]) : nullptr))); }
void* size_vararg(void** args, int count) {
    if (count != 3) return nullptr;
    return reinterpret_cast<void*>(static_cast<intptr_t>(set_video_size(static_cast<ReaProject*>(args[0]),
        static_cast<int>(reinterpret_cast<intptr_t>(args[1])), static_cast<int>(reinterpret_cast<intptr_t>(args[2])))));
}
void* render_vararg(void** args, int count) {
    if (count != 3 || !args[1]) return nullptr;
    return reinterpret_cast<void*>(static_cast<intptr_t>(render_frame_file(static_cast<ReaProject*>(args[0]), *static_cast<double*>(args[1]), static_cast<const char*>(args[2]))));
}
const char* color_ramp_preview(ReaProject* project,const char* packed,int count,double position) {
    static std::string result;
    result.clear();
    try {
        if(!project || project!=EnumProjects(-1,nullptr,0) || !packed ||
           std::strlen(packed)>65536 || count<1 || count>512 || !(position>=0 && position<=1)) return "";
        auto* root=project_root(project);
        if(!root) return "";
        const auto owner=active_scope(project);
        auto load=[&](const std::string& id,Working& w) {
            char raw[4096]{};
            return GetProjExtState(root,"ReaMier",("working."+id).c_str(),raw,sizeof(raw))<=0 ||
                parse_working(raw,w,id.empty());
        };
        Working root_work{1,1},local_work;
        if(!load("",root_work) || (!owner.empty() && !load(owner,local_work))) return "";
        const auto space=resolve_working(root_work,local_work).space;
        std::istringstream in(packed);
        in.imbue(std::locale::classic());
        Effect e;
        int mode=0,n=0;
        if(!(in>>e.service>>mode>>n) || !video::ramp::supported(e.service) || mode<0 || mode>1 ||
           n<2 || n>video::ramp::max_points) return "";
        e.parameters["ramp_mode"]=mode;
        for(int i=0;i<n;++i) {
            std::string id;
            double x,r,g,b;
            int basis,u,v;
            if(!(in>>id>>x>>r>>g>>b>>basis>>u>>v) || id.size()>80 || !video::ramp::tick(u) ||
               !video::ramp::tick(v)) return "";
            const auto key="ramp_"+std::to_string(i)+"_";
            e.parameters[key+"x"]=x/video::ramp::unit;
            e.parameters[key+"r"]=r; e.parameters[key+"g"]=g; e.parameters[key+"b"]=b;
            e.parameters[key+"basis"]=basis;
            e.parameters[key+"u"]=u/double(video::ramp::unit);
            e.parameters[key+"v"]=v/double(video::ramp::unit);
        }
        std::string trailing;
        if(in>>trailing) return "";
        std::vector<float> x;
        for(int i=0;i<count;++i) x.push_back(count==1 ? float(position) : float(i)/float(count-1));
        auto rgb=preview_color_ramp(e,space,x,count!=1);
        if(count==1) {
            std::ostringstream out;
            out.imbue(std::locale::classic());
            out<<std::setprecision(9)<<"RGB "<<rgb[0][0]<<" "<<rgb[0][1]<<" "<<rgb[0][2];
            result=out.str();
        } else {
            static constexpr char hex[]="0123456789abcdef";
            for(const auto& c:rgb) for(float v:c) {
                if(!std::isfinite(v)) return "";
                const auto b=unsigned(std::lround(std::clamp(v,0.f,1.f)*255.f));
                result.push_back(hex[b>>4]); result.push_back(hex[b&15]);
            }
        }
        return result.c_str();
    } catch(...) { return ""; }
}
void* ramp_preview_vararg(void** args,int count) {
    if(count!=4 || !args[3]) return const_cast<char*>("");
    return const_cast<char*>(color_ramp_preview(static_cast<ReaProject*>(args[0]),static_cast<const char*>(args[1]),
        int(reinterpret_cast<intptr_t>(args[2])),*static_cast<const double*>(args[3])));
}
std::string timeline_coverage(ReaProject* project,double left,double right,int pixels,const char* known,
                              ruler::Ranges* ranges) {
    try {
        if(!project || audio_workspace || project!=EnumProjects(-1,nullptr,0))return "unavailable";
        const auto route=std::atomic_load(&preview_route);
        if(route && route->editor==project && (route->different || route->scale!=1 || route->offset!=0))
            return "locked";
        const auto seen=observed_changes.find(project);
        if(seen==observed_changes.end() || seen->second!=GetProjectStateChangeCount(project) ||
           !preparation || preparation->generation()!=preparation_generation)return "waiting";
        return rv::native_history_coverage(project,left,right,pixels,known,ranges);
    } catch(...) {return "unavailable";}
}
const char* native_timeline_coverage(ReaProject* project,double left,double right,int pixels,const char* known) {
    static thread_local std::string result;
    result=timeline_coverage(project,left,right,pixels,known,nullptr);
    return result.c_str();
}
void update_ruler() noexcept {
    try {
        if(!show_ruler_bar || !rv::active() || audio_workspace || !reaper_host){ruler_bar.clear();return;}
        auto* project=EnumProjects(-1,nullptr,0);
        if(!project){ruler_bar.clear();return;}
        ruler_bar.tick(reaper_host->hwnd_main,project,GetProjectStateChangeCount(project),
            ui_scale,appearance::parse(appearance_state())==appearance::Theme::light ? appearance::Theme::light : appearance::Theme::dark,
            [project](int x0,int x1,double* left,double* right){
                GetSet_ArrangeView2(project,false,x0,x1,left,right);
            },
            [project](double left,double right,int columns,const char* token,ruler::Ranges* ranges){
                return timeline_coverage(project,left,right,columns,token,ranges);
            });
    } catch(...) {ruler_bar.clear();}
}
void* native_timeline_coverage_vararg(void** args,int count) {
    if(count!=5 || !args[1] || !args[2])return const_cast<char*>("unavailable");
    return const_cast<char*>(native_timeline_coverage(static_cast<ReaProject*>(args[0]),
        *static_cast<const double*>(args[1]),*static_cast<const double*>(args[2]),
        int(reinterpret_cast<intptr_t>(args[3])),static_cast<const char*>(args[4])));
}
const char* get_composition_size(ReaProject* project) {
    static char dimensions[32]{};
    try {
        if(!project || project!=EnumProjects(-1,nullptr,0) || !project_root(project)) return "";
        const auto [width,height]=composition_canvas(project);
        // Report valid configured render geometry even when the active
        // backend may need to fall back for a large supported canvas.
        if(!canvas_fits(width,height,true)) return "";
        std::snprintf(dimensions,sizeof(dimensions),"%d %d",width,height);
        return dimensions;
    } catch(...) { return ""; }
}
void* composition_size_vararg(void** args,int count) {
    return const_cast<char*>(count==1 ? get_composition_size(static_cast<ReaProject*>(args[0])) : "");
}
const char* decode_viewer_sample(const char* sample) {
    static thread_local std::string result;
    std::size_t limit=0;
    if(sample) while(limit<192 && sample[limit]) ++limit;
    if(limit==0 || limit==192) return "";
    std::istringstream input(std::string(sample,limit));
    input.imbue(std::locale::classic());
    std::string name,extra;
    float rgb[3]{};
    if(!(input>>name>>rgb[0]>>rgb[1]>>rgb[2]) || input>>extra) return "";
    int space=0;
    for(int i=1;i<=4;++i) if(name==spaces[i]) space=i;
    if(!space) return "";
    const int destination=rv::scene_linear_space(space);
    convert_rgb(rgb,space,destination); // Never apply or invert Viewer OCIO, EV or Gamma for a pick.
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text<<spaces[destination]<<std::setprecision(9);
    for(float v:rgb) {
        if(!std::isfinite(v)) return "";
        text<<" "<<v;
    }
    result=text.str();
    return result.c_str();
}
void* decode_viewer_sample_vararg(void** args,int count) {
    return count==1?const_cast<char*>(decode_viewer_sample(static_cast<const char*>(args[0]))):nullptr;
}
const char* hdr_color_chips(ReaProject* project,const char* working) {
    static thread_local std::string result;
    if(!project || project!=EnumProjects(-1,nullptr,0) || audio_workspace) return "viewer";
    if(GetPlayStateEx(project)&5) return "pending";
    std::size_t limit=0;
    if(working) while(limit<256 && working[limit]) ++limit;
    if(limit==0 || limit==256) return "error";
    std::istringstream input(std::string(working,limit));
    input.imbue(std::locale::classic());
    std::array<double,6> values{};
    for(auto& value:values) if(!(input>>value)) return "error";
    std::string extra;
    if(input>>extra) return "error";
    result=rv::hdr_color_chips(project,values);
    return result.c_str();
}
void* hdr_chips_vararg(void** args,int count) {
    return count==2?const_cast<char*>(hdr_color_chips(static_cast<ReaProject*>(args[0]),
                                                     static_cast<const char*>(args[1]))):nullptr;
}
void* viewer_pick_vararg(void** args,int count) {
    return reinterpret_cast<void*>(static_cast<intptr_t>(count==2 &&
        begin_viewer_pick(static_cast<ReaProject*>(args[0]),static_cast<const char*>(args[1]))));
}
const char* read_command_log(int cursor) {
    static thread_local std::string result;
    try { result=clog::journal.read(cursor); }
    catch(...) { result.clear(); }
    return result.c_str();
}
void* read_command_log_vararg(void** args,int count) {
    return count==1 ? const_cast<char*>(read_command_log(int(reinterpret_cast<intptr_t>(args[0])))) : nullptr;
}
bool copy_command_log(const char* ascii) {
    if(!ascii || !reaper_host) return false;
    std::size_t n=0;
    for(;n<65536 && ascii[n];++n) {
        const auto c=static_cast<unsigned char>(ascii[n]);
        if((c<32 && c!='\n' && c!='\t' && c!='\r') || c>=127) return false;
    }
    if(!n || n>=65536) return false;
    auto main_window=reinterpret_cast<HWND(*)()>(reaper_host->GetFunc("GetMainHwnd"));
    if(!main_window || !OpenClipboard(main_window())) return false;
#ifdef _WIN32
    auto memory=GlobalAlloc(GMEM_MOVEABLE,n+1);
#else
    auto memory=GlobalAlloc(0,int(n+1));
#endif
    bool ok=false;
    if(memory) {
        if(void* bytes=GlobalLock(memory)) {
            std::memcpy(bytes,ascii,n+1);
            GlobalUnlock(memory);
            EmptyClipboard();
#ifdef _WIN32
            ok=SetClipboardData(CF_TEXT,memory)!=nullptr;
#else
            SetClipboardData(CF_TEXT,memory);
            ok=true;
#endif
        }
        if(!ok) GlobalFree(memory);
    }
    CloseClipboard();
    return ok;
}
void* copy_command_log_vararg(void** args,int count) {
    return reinterpret_cast<void*>(intptr_t(count==1 && copy_command_log(static_cast<const char*>(args[0]))));
}
bool record_panel_event(int code) {
    static constexpr const char* names[]={"","effect transaction completed","effect transaction rejected",
        "project footage placed","A-V group or sync changed","footage label applied","preview proxy changed",
        "project footage added","effect stack persisted","footage placement rejected"};
    if(code<1 || unsigned(code)>=sizeof(names)/sizeof(names[0]))return false;
    clog::emit(code==2 || code==9 ? LogLevel::warning:LogLevel::info,"panel",names[code]);
    return true;
}
void* record_panel_event_vararg(void** args,int count) {
    return reinterpret_cast<void*>(intptr_t(count==1 && record_panel_event(int(reinterpret_cast<intptr_t>(args[0])))));
}
struct ApiRegistration { const char* name; void* pointer; void* wrapper; const char* definition; };
ApiRegistration apis[] = {
    {"ReaMier_ViewerScrub",reinterpret_cast<void*>(viewer_scrub),reinterpret_cast<void*>(viewer_scrub_vararg),
        "bool\0const char*\0request\0Preview a continuous Effect Controls drag. Empty cancels. Main thread only."},
    {"ReaMier_ReadCommandLog",reinterpret_cast<void*>(read_command_log),reinterpret_cast<void*>(read_command_log_vararg),
        "const char*\0int\0afterSequence\0Read up to 96 sanitized session diagnostics after a sequence. Main thread only."},
    {"ReaMier_CopyCommandLogText",reinterpret_cast<void*>(copy_command_log),reinterpret_cast<void*>(copy_command_log_vararg),
        "bool\0const char*\0ascii\0Copy an explicit selection of ASCII Command Log diagnostics. Main thread only."},
    {"ReaMier_RecordPanelEvent",reinterpret_cast<void*>(record_panel_event),reinterpret_cast<void*>(record_panel_event_vararg),
        "bool\0int\0eventCode\0Record a predefined, path-free panel action. Main thread only."},
    {"ReaMier_GetNativeViewerCoverage",reinterpret_cast<void*>(native_timeline_coverage),reinterpret_cast<void*>(native_timeline_coverage_vararg),
        "const char*\0ReaProject*,double,double,int,const char*\0project,visibleStart,visibleEnd,pixels,knownToken\0Read bounded current native GPU/RAM coverage, not Bridge RAM. Clear knownToken when the viewport changes. Main thread only."},
    {"ReaMier_GetCompositionSize",reinterpret_cast<void*>(get_composition_size),reinterpret_cast<void*>(composition_size_vararg),
        "const char*\0ReaProject*\0project\0Read the current active composition's render width and height, or an empty string if unavailable."},
    {"ReaMier_RampPreview",reinterpret_cast<void*>(color_ramp_preview),reinterpret_cast<void*>(ramp_preview_vararg),
        "const char*\0ReaProject*,const char*,int,double\0project,points,samples,position\0Sample a bounded Color Ramp using the active owner's working profile. Read-only; sRGB reference strip or one raw RGB sample."},
    {"ReaMier_ProjectRoot",reinterpret_cast<void*>(project_root),reinterpret_cast<void*>(root_vararg),"ReaProject*\0ReaProject*\0project\0Root of this composition editor."},
    {"ReaMier_ProjectCommand",reinterpret_cast<void*>(project_command),reinterpret_cast<void*>(project_vararg),"const char*\0const char*,const char*,int,double\0operation,source,trackIndex,time\0List, open or insert a composition. Track is one-based, zero selects automatically."},
    {"ReaMier_DecodeViewerSample",reinterpret_cast<void*>(decode_viewer_sample),reinterpret_cast<void*>(decode_viewer_sample_vararg),"const char*\0const char*\0sample\0Decode the sampled project RGB to scene-linear values in the same primaries."},
    {"ReaMier_HdrColorChips",reinterpret_cast<void*>(hdr_color_chips),reinterpret_cast<void*>(hdr_chips_vararg),"const char*\0ReaProject*,const char*\0project,working\0Preview two scene-linear RGB triples using the active Viewer. Read-only; working values are not transformed or saved."},
    {"ReaMier_BeginViewerPick",reinterpret_cast<void*>(begin_viewer_pick),reinterpret_cast<void*>(viewer_pick_vararg),"bool\0ReaProject*,const char*\0project,token\0Arm a single RGB pick in the current stopped Viewer. Main thread only."},
    {"ReaMier_GetVersion", reinterpret_cast<void*>(get_version), reinterpret_cast<void*>(version_vararg), "const char*\0\0\0ReaMier version."},
    {"ReaMier_GetDecoderCapabilities", reinterpret_cast<void*>(get_decoder_capabilities), reinterpret_cast<void*>(decoder_capabilities_vararg), "const char*\0\0\0JSON describing validated CLI tools and public native API limits. Main thread only."},
    {"ReaMier_GetRenderDiagnostics", reinterpret_cast<void*>(get_render_diagnostics), reinterpret_cast<void*>(render_diagnostics_vararg), "const char*\0\0\0JSON identifying the last completed render backend, Vulkan device and CPU fallback. Main thread only."},
    {"ReaMier_SetRenderingBackend", reinterpret_cast<void*>(set_renderer_backend), reinterpret_cast<void*>(set_renderer_vararg), "bool\0const char*\0backend\0Select auto, cpu or gpu for subsequent frames and persist the application setting. Main thread only."},
    {"ReaMier_GetNativeMediaInfo", reinterpret_cast<void*>(get_native_media_info), reinterpret_cast<void*>(native_media_info_vararg), "const char*\0const char*\0path\0Inspect an independent native source without changing the project. Returns JSON; source images are not time-addressable video. Main thread only."},
    {"ReaMier_GetLastError", reinterpret_cast<void*>(get_last_error), reinterpret_cast<void*>(error_vararg), "const char*\0ReaProject*\0project\0Latest ReaMier preparation or video error."},
    {"ReaMier_PrepareProject", reinterpret_cast<void*>(prepare_project), reinterpret_cast<void*>(prepare_vararg), "bool\0ReaProject*\0project\0Prepare media and video-time envelope samples. Main thread only."},
    {"ReaMier_SetVideoSize", reinterpret_cast<void*>(set_video_size), reinterpret_cast<void*>(size_vararg), "bool\0ReaProject*,int,int\0project,width,height\0Set the native project video canvas dimensions. Main thread only; wrap edits in a native Undo block."},
    {"ReaMier_RenderFrame", reinterpret_cast<void*>(render_frame_file), reinterpret_cast<void*>(render_vararg), "bool\0ReaProject*,double,const char*\0project,time,path\0Write one prepared premultiplied RGBA frame. Main thread only."},
};
void register_apis(bool add) {
    for (auto& api : apis) {
        const std::string prefix = add ? "" : "-";
        reaper_host->Register((prefix + "API_" + api.name).c_str(), api.pointer);
        reaper_host->Register((prefix + "APIvararg_" + api.name).c_str(), api.wrapper);
        reaper_host->Register((prefix + "APIdef_" + api.name).c_str(), const_cast<char*>(api.definition));
    }
}
std::string environment_or(const char* name, const char* fallback) {
    const char* value = std::getenv(name);
    return value && *value ? value : fallback;
}
} // namespace

#include "viewer_dock.inc"
void rv::lock(){ toggle_viewer(EnumProjects(-1,nullptr,0)); }
bool rv::edit(Settings& settings,char field){
    auto s=settings;
    auto ask=[](const char* title,const char* label,std::string& value){
        char buffer[4096]{};
        std::snprintf(buffer,sizeof(buffer),"%s",value.c_str());
        if(!GetUserInputs(title,1,label,buffer,sizeof(buffer)))return false;
        value=buffer;return true;
    };
    if(field=='o'){
        if(!ask("Viewer OCIO","Config path (blank for sRGB),extrawidth=360",s.path))return false;
        if(!s.path.empty() && (!ask("Viewer OCIO","Display",s.display) ||
            !ask("Viewer OCIO","View",s.view) ||
            !ask("Viewer OCIO","Look (blank for default)",s.look)))return false;
        s.raw=false;++s.colorRevision;
    }else{
        bool ev=field=='e';
        std::string value=std::to_string(ev?s.exposure:s.gamma);
        if(!ask("Viewer",ev?"Exposure (-24 to 24 stops)":"Gamma (0.05 to 10)",value))return false;
        char* end=nullptr;
        float v=std::strtof(value.c_str(),&end);
        if(end==value.c_str() || *end || !std::isfinite(v) || (ev?(v< -24 || v>24):(v<.05f || v>10))){
            ShowMessageBox("Value outside the supported range","ReaMier Viewer",0);return false;
        }
        (ev?s.exposure:s.gamma)=v;
    }
    settings=std::move(s);return true;
}

extern "C" REAPER_PLUGIN_DLL_EXPORT int REAPER_PLUGIN_ENTRYPOINT(REAPER_PLUGIN_HINSTANCE module, reaper_plugin_info_t* info) {
    if (!info) {
        {
            std::lock_guard<std::mutex> lock(bridge_lifetime_mutex);
            bridge_closing = true;
        }
        if (reaper_host) {
            reaper_host->Register("-timer", reinterpret_cast<void*>(timer));
            viewer_input.clear();
            ruler_bar.clear();
            native_tabs::strip.clear();
            rv::scoped_view(nullptr,"");
            reaper_host->Register("-toggleaction",reinterpret_cast<void*>(native_toolbar::toggle));
#ifdef _WIN32
            release_updater().stop();
#endif
            reaper_host->Register("-projectconfig", &document_events);
            reaper_host->Register("-hookcustommenu", reinterpret_cast<void*>(on_custom_menu));
            reaper_host->Register("-hookcommand2", reinterpret_cast<void*>(on_keyboard_action));
            reaper_host->Register("-hookcommand", reinterpret_cast<void*>(on_main_action));
            reaper_host->Register("-API_ReaMier_GetBridgeApi", reinterpret_cast<void*>(get_bridge_api));
            register_apis(false);
            for (auto& action : actions) reaper_host->Register("-gaccel", &action.accelerator);
            unregister_video_source(reaper_host);
        }
        {
            std::unique_lock<std::mutex> lock(bridge_lifetime_mutex);
            bridge_idle.wait(lock, [] { return bridge_calls == 0; });
        }
        rv::shutdown();
        item_pictures::overlay.shutdown();
        preparation.reset(); worker.reset(); native_media_probe.reset(); original::set_resolver({});
        windows_runtime.reset(); reaper_host = nullptr;
        return 0;
    }
    if (info->caller_version != REAPER_PLUGIN_VERSION || !info->GetFunc || REAPERAPI_LoadAPI(info->GetFunc)) return 0;
    reaper_host = info;
    clog::emit(LogLevel::info,"setup","extension loading",
#ifdef _WIN32
        "Windows"
#else
        "Unix"
#endif
    );
    try {
        refresh_theme(true);
        const char* scale=GetExtState(appearance::section,appearance::ui_scale_key);
        ui_scale=appearance::read_percent(scale?scale:"");
        rv::set_ui_scale(ui_scale);
        const char* bar=GetExtState(appearance::section,"rulerCache");
        show_ruler_bar=!bar || std::strcmp(bar,"1:off")!=0;
        const auto resource = std::filesystem::u8path(GetResourcePath());
        // Only this startup phase precedes the host's load of reaper-menu.ini.
        // Avoid registration in a running session with an active transport.
        bool idle = !GetCurrentProjectInLoadSave();
        for(int i=0;idle;++i) {
            auto* project=EnumProjects(i,nullptr,0);
            if(!project)break;
            if(GetPlayStateEx(project)&5)idle=false;
        }
        rm_toolbar::setup_profile(resource,idle);
#ifdef _WIN32
        std::vector<std::string> reaper_directories;
        if(const auto* path=GetExePath();path && *path) {
            const auto executable=std::filesystem::u8path(path);
            reaper_directories={executable.u8string(),(executable/"Plugins").u8string(),
                                (executable/"UserPlugins").u8string()};
        }
        reaper_directories.push_back((resource/"UserPlugins").u8string());
        windows_runtime=std::make_unique<WindowsRuntime>(WindowsRuntime::bundled_root(module),reaper_directories);
        original::set_resolver([](const char* library,const char* symbol) {
            return windows_runtime->ffmpeg_symbol(library,symbol);
        });
#else
        (void)module; (void)resource;
#endif
        ffmpeg_tools={};
        ffmpeg_tools.error="CLI not used: playback reads original files via FFmpeg libraries.";
        clog::emit(LogLevel::info,"setup","original input","on-demand presentation timestamps; no automatic intermediate");
        native_media_probe = std::make_unique<NativeMediaProbe>(NativeMediaApi{PCM_Source_CreateFromFile, PCM_Source_Destroy});
        worker = std::make_unique<RenderWorker>(initial_renderer_options());
        preparation=std::make_unique<MediaPreparation>([](const std::string& path,int ordinal,const std::atomic<bool>& cancel) {
            auto opened=original::inspect(path,ordinal,[&]{return cancel.load(std::memory_order_acquire);});
            PreparationResult result;
            result.asset=std::move(opened.asset);
            result.audio_only=opened.audio_only;
            if(result.audio_only) result.asset.state=MediaState::unsupported;
            return result;
        },original::file_identity);
        if (!register_video_source(reaper_host)) throw std::runtime_error("Cannot register Video media source");
        reaper_host->Register("API_ReaMier_GetBridgeApi", reinterpret_cast<void*>(get_bridge_api));
        register_apis(true);
        for (auto& action : actions) {
            action.numeric = reaper_host->Register("command_id", const_cast<char*>(action.id));
            action.accelerator.accel.cmd = static_cast<WORD>(action.numeric);
            action.accelerator.desc = action.label;
            reaper_host->Register("gaccel", &action.accelerator);
        }
        reaper_host->Register("toggleaction",reinterpret_cast<void*>(native_toolbar::toggle));
        reaper_host->Register("hookcommand2", reinterpret_cast<void*>(on_keyboard_action));
        reaper_host->Register("hookcommand", reinterpret_cast<void*>(on_main_action));
        reaper_host->Register("projectconfig", &document_events);
        reaper_host->Register("timer", reinterpret_cast<void*>(timer));
        reaper_host->Register("hookcustommenu", reinterpret_cast<void*>(on_custom_menu));
        reamier_top_menu=false;
        if(const auto custom=reinterpret_cast<bool(*)(const char*,const char*,const char*,bool)>(
               info->GetFunc("AddCustomizableMenu"))) {
            reamier_top_menu=true;
            reamier_top_menu=custom(reamier_menu_id,"ReaMier",nullptr,true);
        }
        if(!reamier_top_menu) {
            if(const auto ext=reinterpret_cast<bool(*)()>(info->GetFunc("AddExtensionsMainMenu"))) ext();
        }
        clog::emit(LogLevel::info,"setup","extension ready");
        return 1;
    } catch (const std::exception& error) {
        startup_error = error.what();
        ShowConsoleMsg(("ReaMier load failed: " + startup_error + "\n").c_str());
        rv::shutdown();
        item_pictures::overlay.shutdown();
        preparation.reset(); worker.reset(); native_media_probe.reset(); original::set_resolver({});
        windows_runtime.reset(); reaper_host = nullptr;
        return 0;
    }
}

