#pragma once
#include "merge.hpp"
#include "working.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace reamier {
inline double frame_center_seconds(std::int64_t index,double fps) {
    return (static_cast<double>(index)+0.5)/fps;
}
inline bool reuse_graph(std::size_t old_count, std::size_t count, bool profile_matches) {
    return profile_matches && old_count==count;
}
inline std::size_t select_plugin(std::size_t prior, std::size_t desired, bool registered) {
    return !desired || registered ? desired : prior;
}

// Normalized exact fractions. Denominators are positive; overflowing arithmetic throws.
class Rational {
public:
    Rational(std::int64_t numerator = 0, std::int64_t denominator = 1);

    std::int64_t numerator() const noexcept { return numerator_; }
    std::int64_t denominator() const noexcept { return denominator_; }
    double to_double() const noexcept;
    std::int64_t floor() const noexcept;
    static Rational from_seconds(double value, std::int64_t ticks_per_second = 1000000000);

    friend Rational operator+(Rational lhs, Rational rhs);
    friend Rational operator-(Rational lhs, Rational rhs);
    friend Rational operator*(Rational lhs, Rational rhs);
    friend Rational operator/(Rational lhs, Rational rhs);
    friend bool operator==(Rational lhs, Rational rhs) noexcept;
    friend bool operator<(Rational lhs, Rational rhs) noexcept;

private:
    std::int64_t numerator_;
    std::int64_t denominator_;
};

inline bool operator!=(Rational lhs, Rational rhs) noexcept { return !(lhs == rhs); }
inline bool operator>(Rational lhs, Rational rhs) noexcept { return rhs < lhs; }
inline bool operator<=(Rational lhs, Rational rhs) noexcept { return !(rhs < lhs); }
inline bool operator>=(Rational lhs, Rational rhs) noexcept { return !(lhs < rhs); }

using Time = Rational;

struct TimeRange {
    Time start;
    Time end;

    bool contains(Time time) const noexcept;
    bool empty() const noexcept;
    Time duration() const;
};

bool operator==(const TimeRange& lhs, const TimeRange& rhs) noexcept;
bool operator!=(const TimeRange& lhs, const TimeRange& rhs) noexcept;
bool overlaps(const TimeRange& lhs, const TimeRange& rhs) noexcept;
Time frame_time(std::int64_t frame_index, Rational frame_rate, Time origin = {});

struct StretchMarker {
    Time timeline;
    Time source;
    double slope = 0; // Relative rate change over the following segment.
};

// A global mapping survives an Item split without restarting source time.
struct SourceMapping {
    Time timeline_origin;
    Time source_origin;
    Rational rate{1};
    std::optional<TimeRange> loop_range = std::nullopt;

    std::vector<StretchMarker> markers{};
    Time source_time(Time timeline_time) const;
};

enum class FitMode { contain, cover, stretch, original };
enum class MediaState { ready, missing, preparing, failed, unsupported };

struct MediaAsset {
    std::string id;
    std::string path;
    std::string content_hash;
    int video_stream_index = 0; // Absolute container stream index.
    int width = 0;
    int height = 0;
    Rational frame_rate{25};
    Time normalization_start; // Original source time of decoded frame zero.
    std::optional<TimeRange> logical_extent = std::nullopt; // Video time, excluding CFR padding; ignored for still images.
    MediaState state = MediaState::ready;
    bool is_still_image = false; // Verified image input: hold decoded frame zero for the entire Clip range.
    bool hold_first_frame_before_start = false; // Hold frame zero only for original source time [0, normalization_start).
    std::optional<Time> hold_last_frame_until = std::nullopt; // Exclusive original source end for a finite post-video hold.
    std::int64_t normalized_frame_count = 0; // Stored CFR frame count; required for a finite last-frame hold.
    std::optional<std::int64_t> verified_mtime = std::nullopt; // Ephemeral cache stamp, not persisted in RPP.
    std::string exr_path{};
    // Ordinary original input, sampled by presentation timestamp, not by
    // derivative frame count or nominal frame rate. Host observations only.
    bool direct_original = false;
    Time original_epoch{};
    Rational original_pts_base{1};
    int original_rotation = 0; // Counter-clockwise quarter-turns.
    std::optional<std::uintmax_t> verified_size{};
    std::string original_file_identity{};
};

Time normalized_source_time(const MediaAsset& asset, const SourceMapping& mapping, Time time);

using Affine = std::array<double,6>;
inline constexpr Affine identity_affine{1,0,0,0,1,0};

struct StructuredFrame {
    std::vector<std::string> ids;
    int columns=0,rows=0;
    std::map<std::string,double> values;
    bool compatible(const StructuredFrame& other) const {
        if(ids!=other.ids || columns!=other.columns || rows!=other.rows ||
           values.size()!=other.values.size()) return false;
        for(const auto& field:values) if(!other.values.count(field.first)) return false;
        return true;
    }
};
using StructuredFrames=std::map<double,StructuredFrame>;

struct TextMask {
    int width=0,height=0;
    std::vector<std::uint8_t> alpha;
    // Preserve the original label even when an older project only supplies
    // a baked fallback to the shader. Font lookup is renderer-side only.
    std::string text{},font{};
};

struct Effect {
    std::string id; // Owner Take/Track GUID + FX GUID. Independent of stack position.
    std::string service;
    bool enabled = true;
    std::map<std::string, double> parameters;
    std::map<std::string, std::string> properties;
    Affine affine = identity_affine;
    std::shared_ptr<const StructuredFrames> frames{};
    std::shared_ptr<const TextMask> caption{};
};

// The host owns curves. A missing value uses the persisted static parameter value.
using ParameterEvaluator = std::function<std::optional<double>(
    const std::string& effect_id, const std::string& parameter_id, Time time)>;
Effect evaluate_effect(const Effect& effect, Time time, const ParameterEvaluator& evaluator);

struct FadeCurve {
    double direction = 0;
    double s = 0;
    double evaluate(double phase) const;
};

// Keep existing numeric kinds stable in saved preview keys. A graphics
// source starts transparent and acquires pixels only through its effect stack.
enum class LayerKind { media, solid, adjustment, controller, composition, graphics };

struct Clip {
    std::string id;
    std::string take_id;
    std::string participant_id; // Split children retain this compositing identity.
    std::string source_id;
    TimeRange range;
    SourceMapping mapping;
    std::vector<Effect> effects;
    double opacity = 1.0;
    std::optional<TimeRange> fade_in = std::nullopt; // Absolute phase ranges survive a split.
    std::optional<TimeRange> fade_out = std::nullopt;
    std::int64_t stack_order = 0; // Higher values are in front.
    bool enabled = true;
    FitMode fit = FitMode::contain;
    FadeCurve in_curve{}, out_curve{};
    LayerKind kind = LayerKind::media;
    std::uint32_t rgb = 0xffffff;
    std::string parent{}, owner{};
    std::map<double,Affine> parent_keys{};
    bool mask_transform = false;
    bool bypass = false;
    Boundary boundary = automatic_view;
    bool reverse_composition = false;
    Time composition_start{}, composition_length{};
    Merge merge=Merge::over;
};

double clip_opacity_at(const Clip& clip, Time time);

struct Dissolve {
    std::string id;
    std::string outgoing_participant_id;
    std::string incoming_participant_id;
    TimeRange range;
    TimeRange phase_range; // Preserved across a pure split.
    std::int64_t stack_order = 0;
    bool enabled = true;
    bool automatic = true;

    double progress(Time time) const;
};

struct VideoTrack {
    std::string id;
    std::vector<Clip> clips;
    std::vector<Dissolve> dissolves;
    std::vector<Effect> effects;
    double opacity = 1.0;
    bool enabled = true;
    bool solo = false; // Applies only to Video tracks.
    std::string folder{};
};

namespace static_preview { struct Prefix; }
namespace raw { struct Graph; }

struct Scene {
    using Bake = std::function<std::vector<std::uint8_t>(const Clip&,Time,int&,int&)>;
    int width = 1920;
    int height = 1080;
    Rational frame_rate{25};
    std::vector<MediaAsset> media;
    std::vector<VideoTrack> tracks; // Front to back, matching Arrange order.
    ParameterEvaluator animation{};
    std::string viewed_source{};
    bool placebo_finish = false;
    std::string ocio_config{}, ocio_display{}, ocio_view{};
    std::map<std::string,Working> working{}; // Empty key holds project defaults.
    std::string bake_owner{};
    using FloatBake=std::function<std::vector<float>(const Clip&,Time,int&,int&)>;
    FloatBake float_baked{};
    std::function<void(std::vector<float>)> capture{};
    Bake baked{}; // Straight RGBA8 in sRGB, empty on cache miss.
    // Only callers with immutable, versioned inputs may opt into replay reuse.
    std::shared_ptr<const void> snapshot{};
    bool preview_history=false;
    std::uint64_t preview_coverage_epoch=0; // Native history metadata only; never serialized.
    // Only the native playback worker sets these. Source workers never retain
    // a Scene, a project pointer or a borrowed REAPER callback.
    std::shared_ptr<const std::atomic<std::uint64_t>> playback_clock{};
    std::uint64_t playback_epoch=0;
    // Transient display requests. Never part of serialized effect state.
    std::string preview_overlay_id{};
    int preview_overlay_mode=0;
    bool speculative=false;
    std::uint64_t available_bytes=UINT64_MAX; // headroom after reserving host memory
    std::function<bool()> cancelled{};
    // Set by the host for immutable sampled curves. Unknown evaluators disable disk reuse.
    std::string automation_key{};
    // Transient capability for a certified bottom-to-top working-space group.
    std::shared_ptr<const static_preview::Prefix> static_prefix{};
    // Exact input identities for optional cross-frame working-space reuse.
    std::shared_ptr<const raw::Graph> raw_graph{};
    Working profile(const std::string& id) const {
        auto root=working.find("");
        auto local=working.find(id.empty() ? viewed_source : id);
        return resolve_working(root==working.end() ? Working{1,1} : root->second,
                               local==working.end() ? Working{} : local->second);
    }
};

VideoTrack scoped_track(const VideoTrack&, const std::string&);

bool ordered_stretch_pair(Rational rate, Time left, Time right);
Time native_video_source_time(const Clip& clip, Time timeline);
Time video_source_time(const Scene& scene, const Clip& clip, Time timeline);

inline constexpr int time_remap_max_seconds = 86400;
struct TimeRemapKey {
    Time timeline;
    Time source;
};
// Seed editable linear keys at the item boundaries and native markers.
// Add frame-grid samples wherever a linear interval would change source time.
// The native mapping is never modified.
std::vector<TimeRemapKey> project_time_remap(const Clip& clip, Rational fps);

// Throws std::invalid_argument for an inconsistent snapshot. Does not access files.
std::vector<std::size_t> render_stack(const Scene&, const std::string& folder);
bool visible_track(const Scene& scene, const VideoTrack& track);
void validate_scene(const Scene& scene);
const MediaAsset& find_media(const Scene& scene, const std::string& source_id);

struct SplitIdentity {
    std::string clip_id;
    std::string take_id;
    // New owner's GUID + each native FX GUID. REAPER may retain FX GUIDs on split.
    std::vector<std::string> effect_ids;
};

struct SplitResult {
    Clip left;
    Clip right;
};

SplitResult split_clip(const Clip& clip, Time split_time, const SplitIdentity& right_identity);

// Existing transitions retain phase when participant bounds are unchanged.
// A moved, disconnected split piece must receive a new participant_id from the host.
void reconcile_automatic_dissolves(VideoTrack& track);

struct Layer {
    const Clip* outgoing = nullptr;
    const Clip* incoming = nullptr;
    const Dissolve* dissolve = nullptr;
    std::int64_t stack_order = 0;
    std::string stable_id;
};

// Returned pointers borrow track. The order is back to front.
// A one-sided layer uses its surviving input at full weight.
std::vector<Layer> layers_at(const VideoTrack& track, Time time, const std::string* owner=nullptr);

struct PremultipliedRgba {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    double a = 0.0;
};

PremultipliedRgba premultiply(double r, double g, double b, double alpha) noexcept;
PremultipliedRgba with_opacity(PremultipliedRgba color, double opacity) noexcept;
PremultipliedRgba source_over(PremultipliedRgba foreground, PremultipliedRgba background) noexcept;
PremultipliedRgba cross_dissolve(PremultipliedRgba outgoing, PremultipliedRgba incoming,
                               double progress) noexcept;

} // namespace reamier

