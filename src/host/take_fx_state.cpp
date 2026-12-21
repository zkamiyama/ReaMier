#include "take_fx_state.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "host_api.hpp"
#include "reamier/bridge_api.h"

#include <nlohmann/json.hpp>

#include <cerrno>
#include <cstdlib>
#include <exception>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace reamier::host {
namespace {
using Json = nlohmann::json;
constexpr const char* state_key = "P_EXT:ReaMier.take_fx_state";
constexpr std::size_t maximum_chunk_size = 16 * 1024 * 1024;
constexpr std::size_t maximum_state_size = 64 * 1024 * 1024;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
std::string read_state(MediaItem* item) {
    const auto* text = static_cast<const char*>(GetSetMediaItemInfo(item, state_key, nullptr));
    return text ? text : "";
}
void write_state(MediaItem* item, const std::string& text) {
    GetSetMediaItemInfo(item, state_key, const_cast<char*>(text.c_str()));
    require(read_state(item) == text, "Cannot save the native Take FX inheritance state");
}
std::string guid_string(const GUID* value) {
    char text[64]{};
    if (value) guidToString(value, text);
    return text;
}
std::string take_guid(MediaItem_Take* take) {
    char text[64]{};
    require(GetSetMediaItemTakeInfo_String(take, "GUID", text, false), "Cannot read native Take identity");
    return text;
}
std::string effect_identifier(MediaItem_Take* take, int index) {
    char text[2048]{};
    TakeFX_GetNamedConfigParm(take, index, "fx_ident", text, sizeof(text));
    return text;
}
bool parameter_effect(const std::string& id) {
    return id == REAMIER_PLUGIN_CONTROL;
}
struct NativeEffect { int index; std::string id; std::string identifier; };
std::vector<NativeEffect> effects(MediaItem_Take* take) {
    std::vector<NativeEffect> result;
    for (int index = 0; index < TakeFX_GetCount(take); ++index) {
        auto identifier = effect_identifier(take, index);
        if (!parameter_effect(identifier)) continue;
        auto id = guid_string(TakeFX_GetFXGUID(take, index));
        require(!id.empty(), "A native parameter effect has no identity");
        result.push_back({index, std::move(id), std::move(identifier)});
    }
    return result;
}
bool split_copy_is_explicitly_disabled() {
    char value[64]{};
    if (!get_config_var_string("relativeedges", value, sizeof(value))) return false;
    char* end = nullptr;
    errno = 0;
    const auto flags = std::strtoul(value, &end, 10);
    // Native REAPER 7.86 verified: preference bit 8 disables duplicate Take FX
    // on split. This is read-only; never change a user's preference here.
    return errno == 0 && end && end != value && *end == '\0' && (flags & 8u) != 0;
}

std::string envelope_chunk(TrackEnvelope* envelope) {
    for (std::size_t size = 65536; size <= maximum_chunk_size; size *= 2) {
        std::vector<char> buffer(size, '\0');
        if (GetEnvelopeStateChunk(envelope, buffer.data(), static_cast<int>(size), false) &&
            std::strlen(buffer.data()) + 1 < size) return buffer.data();
    }
    throw std::runtime_error("A native Take envelope exceeds the supported 16 MiB state size");
}
Json point_state(TrackEnvelope* envelope) {
    Json points = Json::array();
    for (int index = 0; index < CountEnvelopePoints(envelope); ++index) {
        double time = 0, value = 0, tension = 0;
        int shape = 0;
        bool selected = false;
        require(GetEnvelopePoint(envelope, index, &time, &value, &shape, &tension, &selected),
                "Cannot capture a native Take envelope point");
        require(std::isfinite(time) && std::isfinite(value) && std::isfinite(tension),
                "A native Take envelope point is not finite");
        points.push_back({time, value, shape, tension, selected});
    }
    return points;
}
Json parse_state(const std::string& text) {
    require(!text.empty(),
        "The pre-split Take FX state is missing. Undo the split, prepare the project, and split again; "
        "or enable REAPER's Duplicate Take FX when splitting preference before splitting");
    require(text.size() <= maximum_state_size, "The saved native Take FX state is too large");
    const auto state = Json::parse(text);
    require(state.at("version") == 1 && state.at("owner").is_string() && state.at("take").is_string() &&
            state.at("effects").is_array(), "Unsupported or invalid native Take FX state");
    std::set<std::string> identities;
    for (const auto& fx : state.at("effects")) {
        const auto id = fx.at("id").get<std::string>();
        require(!id.empty() && identities.insert(id).second && parameter_effect(fx.at("identifier").get<std::string>()),
                "The saved native Take FX identity is invalid");
        require(fx.at("envelopes").is_array(), "The saved native Take envelope list is invalid");
        std::set<int> parameters;
        for (const auto& envelope : fx.at("envelopes")) {
            const auto parameter = envelope.at("parameter").get<int>();
            require(parameter >= 0 && parameters.insert(parameter).second && envelope.at("chunk").is_string() &&
                    envelope.at("points").is_array(), "The saved native Take envelope is invalid");
            for (const auto& point : envelope.at("points")) {
                require(point.is_array() && point.size() == 5 && point[2].is_number_integer() && point[4].is_boolean(),
                        "The saved native Take envelope point is invalid");
                require(std::isfinite(point[0].get<double>()) && std::isfinite(point[1].get<double>()) &&
                        std::isfinite(point[3].get<double>()), "The saved native Take envelope point is not finite");
            }
        }
    }
    return state;
}
std::string capture_state(const std::string& owner, MediaItem_Take* take) {
    Json fx_states = Json::array();
    for (const auto& fx : effects(take)) {
        Json envelopes = Json::array();
        for (int parameter = 0; parameter < TakeFX_GetNumParams(take, fx.index); ++parameter) {
            auto* envelope = TakeFX_GetEnvelope(take, fx.index, parameter, false);
            if (!envelope) continue;
            require(CountAutomationItems(envelope) == 0, "Take automation items need an explicit inheritance mapping");
            envelopes.push_back({{"parameter", parameter}, {"chunk", envelope_chunk(envelope)},
                                 {"points", point_state(envelope)}});
        }
        fx_states.push_back({{"id", fx.id}, {"identifier", fx.identifier}, {"envelopes", std::move(envelopes)}});
    }
    auto text = Json({{"version", 1}, {"owner", owner}, {"take", take_guid(take)}, {"effects", std::move(fx_states)}}).dump();
    require(text.size() <= maximum_state_size, "The native Take FX state exceeds the supported 64 MiB item size");
    return text;
}
std::string target_envelope_identity(std::string chunk, TrackEnvelope* envelope) {
    char guid[64]{};
    require(GetSetEnvelopeInfo_String(envelope, "GUID", guid, false) && *guid,
            "Cannot read the new native envelope identity");
    std::size_t start = 0;
    while (start < chunk.size()) {
        const auto end = chunk.find('\n', start);
        const auto count = end == std::string::npos ? chunk.size() - start : end - start;
        const auto first = chunk.find_first_not_of(" \t", start);
        if (first != std::string::npos && first < start + count && chunk.compare(first, 6, "EGUID ") == 0) {
            chunk.replace(first, start + count - first, std::string("EGUID ") + guid);
            return chunk;
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    const auto header_end = chunk.find('\n');
    require(header_end != std::string::npos, "The saved native envelope chunk has no header");
    chunk.insert(header_end + 1, std::string("EGUID ") + guid + "\n");
    return chunk;
}
void restore_envelope(TrackEnvelope* envelope, const Json& saved, double delta) {
    const auto chunk = target_envelope_identity(saved.at("chunk").get<std::string>(), envelope);
    require(SetEnvelopeStateChunk(envelope, chunk.c_str(), false), "Cannot restore the full native Take envelope");
    const auto& points = saved.at("points");
    require(CountEnvelopePoints(envelope) == static_cast<int>(points.size()),
            "Native Take envelope restoration changed its point count");
    for (std::size_t index = 0; index < points.size(); ++index) {
        // The native chunk keeps all metadata; double-precision point values
        // avoid its text formatting rounding the original curve on repair.
        double time = points[index][0].get<double>() - delta;
        double value = points[index][1].get<double>();
        int shape = points[index][2].get<int>();
        double tension = points[index][3].get<double>();
        bool selected = points[index][4].get<bool>();
        bool no_sort = true;
        require(SetEnvelopePoint(envelope, static_cast<int>(index), &time, &value, &shape, &tension, &selected, &no_sort),
                "Cannot rebase a native Take envelope point");
    }
    require(Envelope_SortPoints(envelope), "Cannot sort the restored native Take envelope");
}

struct EffectRepair {
    MediaItem_Take* parent;
    MediaItem_Take* target;
    NativeEffect source;
    int target_index; // -1 creates a missing effect; otherwise only its curves change.
    double delta;
    Json snapshot;
};
struct EnvelopeRollback { TrackEnvelope* envelope; Json snapshot; };
const Json* find_saved_effect(const Json& state, const std::string& id) {
    for (const auto& effect : state.at("effects")) if (effect.at("id") == id) return &effect;
    return nullptr;
}
} // namespace

bool repair_split_take_fx(const std::vector<SplitInheritance>& splits,
                         const std::map<std::string, MediaItem*>& native_items,
                         SplitControls* copied) {
    SplitControls controls;
    if (splits.empty()) return false;
    const bool may_create_missing = split_copy_is_explicitly_disabled();
    std::vector<EffectRepair> repairs;
    std::map<std::string, std::string> parent_states;
    for (const auto& split : splits) {
        auto* parent = GetActiveTake(native_items.at(split.parent_item_id));
        auto* child = GetActiveTake(native_items.at(split.child_item_id));
        require(parent && child && take_guid(parent) == split.parent_take_id && take_guid(child) == split.child_take_id,
                "Native split ownership changed before Take FX inheritance");
        const auto parent_effects = effects(parent);
        const auto child_effects = effects(child);
        if (parent_effects.empty() && child_effects.empty()) continue;
        const auto saved_text = read_state(native_items.at(split.child_item_id));
        const auto saved = parse_state(saved_text);
        require(saved.at("owner") == split.parent_item_id && saved.at("take") == split.parent_take_id,
                "The saved Take FX state does not belong to this native split");
        const auto delta = split.envelope_time_delta.to_double();
        require(std::isfinite(delta) && delta > 0, "Invalid native split envelope time displacement");
        const auto parent_state = parent_states.emplace(split.parent_item_id, saved_text);
        require(parent_state.second || parent_state.first->second == saved_text,
                "Native split children contain conflicting pre-edit Take FX states");

        // The surviving left envelope is also truncated by native Split. Reusing
        // the original tension with a new endpoint changes Bezier geometry, so
        // preserve its entire phase, including points beyond the Item boundary.
        if (parent_state.second) for (const auto& fx : parent_effects) {
            const auto* snapshot = find_saved_effect(saved, fx.id);
            require(snapshot && snapshot->at("identifier") == fx.identifier,
                    "A parameter effect has no pre-split snapshot. Undo, prepare the project, and split again");
            repairs.push_back({parent, parent, fx, fx.index, 0, *snapshot});
        }

        for (const auto& fx : child_effects) {
            const auto* snapshot = find_saved_effect(saved, fx.id);
            if (!snapshot) continue; // A different/new effect was not inherited from this parent.
            require(snapshot->at("identifier") == fx.identifier, "Native split effect identity changed type");
            repairs.push_back({parent, child, fx, fx.index, delta, *snapshot});
        }
        // An empty child chain when copy is enabled has unknown intent. Restore
        // surviving curve phases above, but never resurrect its missing FX.
        if (may_create_missing && TakeFX_GetCount(child) == 0) for (const auto& fx : parent_effects) {
            const auto* snapshot = find_saved_effect(saved, fx.id);
            require(snapshot && snapshot->at("identifier") == fx.identifier,
                    "A parameter effect has no pre-split snapshot. Undo, prepare the project, and split again");
            repairs.push_back({parent, child, fx, -1, delta, *snapshot});
        }
    }

    // Validate every parameter and collect existing envelope states before any
    // mutation. Native-copied FX retain their GUID and static/bypass settings.
    std::vector<EnvelopeRollback> rollback;
    for (const auto& repair : repairs) {
        auto* parameter_take = repair.target_index < 0 ? repair.parent : repair.target;
        const auto parameter_fx = repair.target_index < 0 ? repair.source.index : repair.target_index;
        for (const auto& saved : repair.snapshot.at("envelopes")) {
            const auto parameter = saved.at("parameter").get<int>();
            require(parameter < TakeFX_GetNumParams(parameter_take, parameter_fx),
                    "The saved native envelope refers to an unavailable effect parameter");
            if (repair.target_index >= 0) {
                auto* envelope = TakeFX_GetEnvelope(repair.target, repair.target_index, parameter, false);
                if (!envelope) continue; // Do not resurrect a deliberately removed curve.
                rollback.push_back({envelope, {{"chunk", envelope_chunk(envelope)}, {"points", point_state(envelope)}}});
            }
        }
    }

    std::vector<std::pair<MediaItem_Take*, int>> inserted;
    bool changed = false;
    try {
        for (const auto& repair : repairs) {
            auto index = repair.target_index;
            if (index < 0) {
                index = TakeFX_GetCount(repair.target);
                TakeFX_CopyToTake(repair.parent, repair.source.index, repair.target, index, false);
                require(TakeFX_GetCount(repair.target) == index + 1, "Native Take FX copy failed");
                inserted.emplace_back(repair.target, index);
                const auto fresh=guid_string(TakeFX_GetFXGUID(repair.target,index));
                require(!fresh.empty(),"Missing copied control GUID");
                controls[take_guid(repair.target)].emplace(repair.source.id,fresh);
                require(effect_identifier(repair.target, index) == repair.source.identifier,
                        "Native Take FX copy produced a different effect");
                changed = true;
            }
            for (const auto& saved : repair.snapshot.at("envelopes")) {
                auto* envelope = TakeFX_GetEnvelope(repair.target, index, saved.at("parameter").get<int>(), repair.target_index < 0);
                if (!envelope && repair.target_index >= 0) continue;
                require(envelope != nullptr, "Cannot create the inherited native Take envelope");
                restore_envelope(envelope, saved, repair.delta);
                changed = true;
            }
        }
    } catch (...) {
        const auto failure = std::current_exception();
        bool rollback_failed = false;
        for (auto it = inserted.rbegin(); it != inserted.rend(); ++it)
            if (!TakeFX_Delete(it->first, it->second)) rollback_failed = true;
        for (auto it = rollback.rbegin(); it != rollback.rend(); ++it) {
            try { restore_envelope(it->envelope, it->snapshot, 0); }
            catch (...) { rollback_failed = true; }
        }
        if (rollback_failed) throw std::runtime_error("Native Take FX repair failed and could not fully roll back. Undo the edit before continuing");
        std::rethrow_exception(failure);
    }
    if(copied) *copied=std::move(controls);
    return changed;
}

void remember_take_fx(const std::map<std::string, MediaItem*>& native_items) {
    std::vector<std::pair<MediaItem*, std::string>> changed;
    for (const auto& entry : native_items) {
        auto* take = GetActiveTake(entry.second);
        if (!take) continue;
        const auto before = read_state(entry.second);
        if (!before.empty()) (void)parse_state(before); // Do not overwrite corrupt saved state silently.
        auto after = capture_state(entry.first, take);
        if (before != after) changed.emplace_back(entry.second, std::move(after));
    }
    for (const auto& state : changed) write_state(state.first, state.second);
}

void clear_take_fx_state(MediaItem* item) {
    if (!read_state(item).empty()) write_state(item, "");
}

} // namespace reamier::host
