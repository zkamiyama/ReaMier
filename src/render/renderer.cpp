// This is free and unencumbered software released into the public domain.

#include "reamier/renderer.hpp"
#include "render_parameters.hpp"
#if defined(REAMIER_BUILD_GPU)
#include "gpu_compositor.hpp"
#endif

extern "C" {
#include <framework/mlt_factory.h>
#include <framework/mlt_frame.h>
#include <framework/mlt_producer.h>
#include <framework/mlt_profile.h>
}

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <list>
#include <mutex>
#include <optional>
#include <set>
#include <utility>

namespace reamier {
namespace {

using detail::parameter;
using detail::check_parameters;

std::mutex mlt_mutex;
std::size_t runtime_users = 0;
std::string runtime_repository;

struct Pixel { float r = 0, g = 0, b = 0, a = 0; };
static_assert(sizeof(Pixel) == 16, "Working-buffer calculations require float4 pixels");
// During an incoming clip transform the output, track, outgoing, incoming and
// transform surfaces coexist. During fitting, four surfaces coexist with one
// owned source RGBA copy. Each path stays under the per-call CPU buffer budget.
static_assert(5 * sizeof(Pixel) * RendererLimits::max_canvas_pixels
                  < RendererLimits::max_working_buffer_bytes,
              "The compositor's five live surfaces must fit its memory budget");
static_assert(4 * sizeof(Pixel) * RendererLimits::max_canvas_pixels
                      + 4 * RendererLimits::max_source_pixels
                  < RendererLimits::max_working_buffer_bytes,
              "Fitting and the source RGBA copy must fit the memory budget");

std::size_t checked_canvas_pixels(int width, int height) {
    if (width <= 0 || height <= 0 || width > RendererLimits::max_canvas_dimension
        || height > RendererLimits::max_canvas_dimension
        || static_cast<std::uint64_t>(width) * height > RendererLimits::max_canvas_pixels)
        throw RenderError(RenderErrorCode::invalid_scene,
                          "CPU canvas exceeds 4096 pixels per side or 4096 x 2304 total pixels");
    return static_cast<std::size_t>(width) * height;
}

struct Surface {
    int width, height;
    std::vector<Pixel> pixels;
    Surface(int w, int h) : width(w), height(h), pixels(checked_canvas_pixels(w, h)) {}
};

std::size_t checked_source_bytes(int width, int height) {
    if (width <= 0 || height <= 0 || width > RendererLimits::max_source_dimension
        || height > RendererLimits::max_source_dimension
        || static_cast<std::uint64_t>(width) * height > RendererLimits::max_source_pixels)
        throw RenderError(RenderErrorCode::invalid_scene, "Unsupported source frame dimensions");
    return static_cast<std::size_t>(width) * height * 4;
}

Pixel mix(Pixel a, Pixel b, float amount) {
    const auto remain = 1.0f - amount;
    return {a.r * remain + b.r * amount, a.g * remain + b.g * amount,
            a.b * remain + b.b * amount, a.a * remain + b.a * amount};
}

Pixel over(Pixel foreground, Pixel background) {
    const auto remain = 1.0f - foreground.a;
    return {foreground.r + remain * background.r, foreground.g + remain * background.g,
            foreground.b + remain * background.b, foreground.a + remain * background.a};
}

template<class Fetch>
Pixel bilinear(double x, double y, const Fetch& fetch) {
    const int left = static_cast<int>(std::floor(x));
    const int top = static_cast<int>(std::floor(y));
    const auto fx = static_cast<float>(x - left);
    const auto fy = static_cast<float>(y - top);
    return mix(mix(fetch(left, top), fetch(left + 1, top), fx),
               mix(fetch(left, top + 1), fetch(left + 1, top + 1), fx), fy);
}

Surface fit_image(const DecodedFrame& straight, int width, int height, FitMode fit) {
    Surface result(width, height);
    double sx = static_cast<double>(width) / straight.width;
    double sy = static_cast<double>(height) / straight.height;
    if (fit == FitMode::contain) sx = sy = std::min(sx, sy);
    else if (fit == FitMode::cover) sx = sy = std::max(sx, sy);
    else if (fit == FitMode::original) sx = sy = 1;
    const auto fetch = [&](int x, int y) {
        x = std::clamp(x, 0, straight.width - 1);
        y = std::clamp(y, 0, straight.height - 1);
        const auto offset = (static_cast<std::size_t>(y) * straight.width + x) * 4;
        const float alpha = straight.rgba[offset + 3] / 255.0f;
        return Pixel{straight.rgba[offset] / 255.0f * alpha,
                     straight.rgba[offset + 1] / 255.0f * alpha,
                     straight.rgba[offset + 2] / 255.0f * alpha, alpha};
    };
    for (int y = 0; y < height; ++y) {
        const double source_y = (y + 0.5 - height * 0.5) / sy + straight.height * 0.5 - 0.5;
        for (int x = 0; x < width; ++x) {
            const double source_x = (x + 0.5 - width * 0.5) / sx + straight.width * 0.5 - 0.5;
            if (source_x >= -0.5 && source_x < straight.width - 0.5
                && source_y >= -0.5 && source_y < straight.height - 0.5)
                result.pixels[static_cast<std::size_t>(y) * width + x] = bilinear(source_x, source_y, fetch);
        }
    }
    return result;
}

void opacity(Surface& surface, double amount) {
    detail::validate_opacity(amount);
    const auto factor = static_cast<float>(amount);
    for (auto& p : surface.pixels) { p.r *= factor; p.g *= factor; p.b *= factor; p.a *= factor; }
}

void apply_effects(Surface& surface, const std::vector<Effect>& effects) {
    for (const auto& effect : effects) {
        if (!effect.enabled) continue;
        if (effect.service == "reamier.opacity") {
            check_parameters(effect, {"value"});
            opacity(surface, parameter(effect, "value", 1, 0, 1));
        } else if (effect.service == "reamier.brightness") {
            check_parameters(effect, {"gain"});
            const auto gain = static_cast<float>(parameter(effect, "gain", 1, 0, 4));
            for (auto& p : surface.pixels) {
                p.r = std::min(p.r * gain, p.a); p.g = std::min(p.g * gain, p.a); p.b = std::min(p.b * gain, p.a);
            }
        } else if (effect.service == "reamier.transform" || effect.service == "reamier.parent") {
            check_parameters(effect, {"translate_x", "translate_y", "scale_x", "scale_y", "rotation_degrees"});
            const double tx = parameter(effect, "translate_x", 0, -16384, 16384);
            const double ty = parameter(effect, "translate_y", 0, -16384, 16384);
            const double sx = parameter(effect, "scale_x", 1, 0.01, 16);
            const double sy = parameter(effect, "scale_y", 1, 0.01, 16);
            const double radians = parameter(effect, "rotation_degrees", 0, -3600, 3600) * 3.14159265358979323846 / 180;
            if (effect.service != "reamier.parent" && tx == 0 && ty == 0 && sx == 1 && sy == 1 && radians == 0) continue;
            const double cosine = std::cos(radians), sine = std::sin(radians);
            const auto matrix = effect.service == "reamier.parent" ? effect.affine :
                Affine{cosine/sx,sine/sx,0,-sine/sy,cosine/sy,0};
            Surface transformed(surface.width, surface.height);
            const auto fetch = [&](int x, int y) {
                return x >= 0 && y >= 0 && x < surface.width && y < surface.height
                    ? surface.pixels[static_cast<std::size_t>(y) * surface.width + x] : Pixel{};
            };
            for (int y = 0; y < surface.height; ++y) {
                for (int x = 0; x < surface.width; ++x) {
                    const double dx = x + 0.5 - surface.width * 0.5 - tx;
                    const double dy = y + 0.5 - surface.height * 0.5 - ty;
                    const double ix = matrix[0]*dx + matrix[1]*dy + matrix[2] + surface.width * 0.5 - 0.5;
                    const double iy = matrix[3]*dx + matrix[4]*dy + matrix[5] + surface.height * 0.5 - 0.5;
                    if (ix < -1 || iy < -1 || ix > surface.width || iy > surface.height) continue;
                    transformed.pixels[static_cast<std::size_t>(y) * surface.width + x] = bilinear(ix, iy, fetch);
                }
            }
            surface = std::move(transformed);
        } else {
            throw RenderError(RenderErrorCode::unsupported_effect, "Unsupported enabled effect: " + effect.service);
        }
    }
}

struct Decoder {
    mlt_profile profile = nullptr;
    mlt_producer producer = nullptr;
    std::string asset_id;
    std::string signature;
    std::filesystem::file_time_type modified;
    std::uintmax_t size = 0;
    std::uint64_t source_pixels = 0;
    ~Decoder() { if (producer) mlt_producer_close(producer); if (profile) mlt_profile_close(profile); }
};

struct FrameGuard {
    mlt_frame frame = nullptr;
    ~FrameGuard() { if (frame) mlt_frame_close(frame); }
};

} // namespace

RenderError::RenderError(RenderErrorCode code, std::string message)
    : std::runtime_error(std::move(message)), code_(code) {}

namespace {
struct SourceError : RenderError {
    std::string source;
    SourceError(const MediaAsset& asset, const RenderError& cause)
        : RenderError(cause.code(), asset.id + ": " + cause.what()), source(asset.id) {}
};
}

std::vector<Effect> evaluated(const Scene& scene, const std::vector<Effect>& effects, Time time) {
    auto result = effects;
    for (auto& effect : result) effect = evaluate_effect(effect,time,scene.animation);
    return result;
}

// Canvas-centred inverse affine transform, stored as two rows for sampling.
Affine compose(const Affine& a, const Affine& b) {
    return {a[0]*b[0]+a[1]*b[3],a[0]*b[1]+a[1]*b[4],a[0]*b[2]+a[1]*b[5]+a[2],
            a[3]*b[0]+a[4]*b[3],a[3]*b[1]+a[4]*b[4],a[3]*b[2]+a[4]*b[5]+a[5]};
}

Affine inverse(const Affine& a) {
    const double d = a[0]*a[4]-a[1]*a[3];
    if (!std::isfinite(d) || std::abs(d)<1e-14) throw std::invalid_argument("Parent transform is singular");
    return {a[4]/d,-a[1]/d,(a[1]*a[5]-a[4]*a[2])/d,
            -a[3]/d,a[0]/d,(a[3]*a[2]-a[0]*a[5])/d};
}

double parent_key_time(const Clip& clip, Time time) {
    // Take-local seconds stay monotone through loops and stretch markers.
    return clip.mapping.source_origin.to_double() +
        (time - clip.mapping.timeline_origin).to_double()*clip.mapping.rate.to_double();
}

static Affine offset_at(const Clip& clip, Time time) {
    const auto& keys = clip.parent_keys;
    if (keys.empty()) return identity_affine;
    if (keys.size()==1) return keys.begin()->second;
    const double t = parent_key_time(clip,time);
    auto upper = keys.lower_bound(t);
    if (upper == keys.begin()) return upper->second;
    if (upper == keys.end()) return keys.rbegin()->second;
    const auto lower = std::prev(upper);
    const auto fraction = (t-lower->first)/(upper->first-lower->first);
    auto value = lower->second;
    for (std::size_t i=0; i<value.size(); ++i)
        value[i] += fraction*(upper->second[i]-value[i]);
    return value;
}

Affine parent_matrix(const Scene& scene, const Clip& clip, Time time) {
    auto result = offset_at(clip,time);
    auto id = clip.parent;
    for (int depth=0; !id.empty(); ++depth) {
        if (depth>=64) throw std::invalid_argument("Parent cycle or excessive depth");
        const Clip* parent = nullptr;
        for (const auto& track : scene.tracks)
            for (const auto& candidate : track.clips)
                if (candidate.id == id) parent = &candidate;
        if (!parent) break;
        const auto sample = std::clamp(time,parent->range.start,parent->range.end);
        for (const auto& fx : parent->effects) {
            if (!fx.enabled || fx.service != "reamier.transform") continue;
            const auto e = evaluate_effect(fx,sample,scene.animation);
            const auto angle = parameter(e,"rotation_degrees",0,-3600,3600)*3.14159265358979323846/180;
            const auto x = parameter(e,"translate_x",0,-16384,16384);
            const auto y = parameter(e,"translate_y",0,-16384,16384);
            const auto sx = parameter(e,"scale_x",1,.01,16);
            const auto sy = parameter(e,"scale_y",1,.01,16);
            const auto c = std::cos(angle), s = std::sin(angle);
            result = compose(result,{c/sx,s/sx,(-c*x-s*y)/sx,-s/sy,c/sy,(s*x-c*y)/sy});
        }
        result = compose(result,offset_at(*parent,sample));
        id = parent->parent;
    }
    for (auto value : result)
        if (!std::isfinite(value) || std::abs(value)>1e10) throw std::invalid_argument("Parent transform out of range");
    return result;
}

std::vector<Effect> inherited(const Scene& scene, const Clip& clip, Time time) {
    const auto matrix = parent_matrix(scene,clip,time);
    if (matrix == identity_affine) return {};
    Effect effect;
    effect.service = "reamier.parent";
    effect.affine = matrix;
    return {effect};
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

class Renderer::Impl {
public:
    explicit Impl(std::string repository, RendererOptions selected) : options(selected) {
        diagnostic.requested_backend = options.backend;
        std::lock_guard<std::mutex> guard(mlt_mutex);
        if (repository.empty()) {
            if (const char* configured = std::getenv("MLT_REPOSITORY")) repository = configured;
        }
        if (runtime_users && !repository.empty() && repository != runtime_repository)
            throw RenderError(RenderErrorCode::decode_failed, "MLT is already initialized with a different repository");
        if (!runtime_users) {
            if (!mlt_factory_init(repository.empty() ? nullptr : repository.c_str()))
                throw RenderError(RenderErrorCode::decode_failed, "MLT factory initialization failed");
            runtime_repository = repository;
        }
        ++runtime_users;
    }

    ~Impl() {
        std::lock_guard<std::mutex> guard(mlt_mutex);
#if defined(REAMIER_BUILD_GPU)
        gpu.reset(); // Its worker releases only GL resources; it never takes the MLT lock.
#endif
        decoders.clear();
        if (--runtime_users == 0) { mlt_factory_close(); runtime_repository.clear(); }
    }

    DecodedFrame decode(const MediaAsset& asset, std::int64_t frame_index) {
        if (asset.state != MediaState::ready)
            throw RenderError(RenderErrorCode::media_not_ready, "Media is not ready: " + asset.id);
        std::error_code error;
        const auto media_path = std::filesystem::u8path(asset.path);
        if (!std::filesystem::is_regular_file(media_path, error) || error)
            throw RenderError(RenderErrorCode::missing_media, "Media file is missing: " + asset.path);
        const auto modified = std::filesystem::last_write_time(media_path, error);
        if (error) throw RenderError(RenderErrorCode::missing_media, "Cannot stat media: " + asset.path);
        if (asset.verified_mtime && *asset.verified_mtime != modified.time_since_epoch().count())
            throw RenderError(RenderErrorCode::media_changed, "Prepared media changed: " + asset.path);
        const auto size = std::filesystem::file_size(media_path, error);
        if (error) throw RenderError(RenderErrorCode::missing_media, "Cannot stat media: " + asset.path);
        const std::string signature = asset.path + "\n" + std::to_string(asset.width) + ":" + std::to_string(asset.height)
            + ":" + std::to_string(asset.video_stream_index) + ":" + std::to_string(asset.frame_rate.numerator())
            + "/" + std::to_string(asset.frame_rate.denominator()) + ":" + asset.content_hash + ":" + std::to_string(asset.verified_mtime.value_or(0));
        auto found = std::find_if(decoders.begin(), decoders.end(), [&](const auto& value) {
            return value->asset_id == asset.id;
        });
        if (found != decoders.end() && (*found)->signature != signature) {
            cached_source_pixels -= (*found)->source_pixels;
            decoders.erase(found);
            found = decoders.end();
        }
        if (found != decoders.end() && ((*found)->modified != modified || (*found)->size != size))
            throw RenderError(RenderErrorCode::media_changed, "Media changed after decoder creation: " + asset.path);
        if (found == decoders.end()) {
            const auto source_pixels = checked_source_bytes(asset.width, asset.height) / 4;
            if (asset.frame_rate <= Rational(0) || asset.frame_rate.numerator() > std::numeric_limits<int>::max()
                || asset.frame_rate.denominator() > std::numeric_limits<int>::max())
                throw RenderError(RenderErrorCode::invalid_scene, "Invalid source frame rate");
            // Evict before creating a replacement, so even the transient open
            // decoder count is bounded. Destruction still holds the MLT lock.
            while (!decoders.empty() && (decoders.size() >= RendererLimits::max_cached_decoders
                    || cached_source_pixels + source_pixels > RendererLimits::max_cached_source_pixels)) {
                cached_source_pixels -= decoders.back()->source_pixels;
                decoders.pop_back();
                ++evicted_decoders;
            }
            auto decoder = std::make_unique<Decoder>();
            decoder->asset_id = asset.id;
            decoder->signature = signature;
            decoder->modified = modified;
            decoder->size = size;
            decoder->source_pixels = source_pixels;
            decoder->profile = mlt_profile_init(nullptr);
            if (!decoder->profile) throw RenderError(RenderErrorCode::decode_failed, "Could not create MLT profile");
            auto profile = decoder->profile;
            profile->width = asset.width; profile->height = asset.height;
            profile->frame_rate_num = static_cast<int>(asset.frame_rate.numerator());
            profile->frame_rate_den = static_cast<int>(asset.frame_rate.denominator());
            profile->progressive = 1; profile->sample_aspect_num = profile->sample_aspect_den = 1;
            profile->display_aspect_num = asset.width; profile->display_aspect_den = asset.height;
            profile->colorspace = 709; profile->is_explicit = 1;
            decoder->producer = mlt_factory_producer(profile, "avformat", asset.path.c_str());
            if (!decoder->producer) throw RenderError(RenderErrorCode::decode_failed, "MLT could not open media: " + asset.path);
            auto properties = mlt_producer_properties(decoder->producer);
            mlt_properties_set_int(properties, "audio_index", -1);
            mlt_properties_set_int(properties, "video_index", asset.video_stream_index);
            mlt_properties_set_int(properties, "threads", 1);
            mlt_properties_set_int(properties, "autorotate", 0);
            mlt_properties_set_int(properties, "noimagecache", 1);
            mlt_producer_set_speed(decoder->producer, 0);
            decoders.push_front(std::move(decoder));
            cached_source_pixels += source_pixels;
            ++opened_decoders;
        } else {
            decoders.splice(decoders.begin(), decoders, found);
        }
        const auto& stored = decoders.front();
        if (frame_index < 0 || frame_index > std::numeric_limits<mlt_position>::max()
            || frame_index >= mlt_producer_get_length(stored->producer))
            throw RenderError(RenderErrorCode::decode_failed, "Requested source frame is outside decoded media");
        if (mlt_producer_seek(stored->producer, static_cast<mlt_position>(frame_index)))
            throw RenderError(RenderErrorCode::decode_failed, "MLT seek failed");
        FrameGuard frame;
        if (mlt_service_get_frame(mlt_producer_service(stored->producer), &frame.frame, 0) || !frame.frame)
            throw RenderError(RenderErrorCode::decode_failed, "MLT did not return a frame");
        auto format = mlt_image_rgba;
        int width = asset.width, height = asset.height;
        std::uint8_t* pixels = nullptr;
        // Decoding is lazy: get_image must finish while both frame and producer
        // are alive and while the serialized MLT lock is held.
        if (mlt_frame_get_image(frame.frame, &pixels, &format, &width, &height, 0)
            || !pixels || format != mlt_image_rgba || mlt_frame_is_test_card(frame.frame))
            throw RenderError(RenderErrorCode::decode_failed, "MLT image decoding failed");
        if (width != asset.width || height != asset.height)
            throw RenderError(RenderErrorCode::decode_failed, "Decoded dimensions disagree with prepared media metadata");
        const auto properties = mlt_producer_properties(stored->producer);
        const int source_rate_num = mlt_properties_get_int(properties, "meta.media.frame_rate_num");
        const int source_rate_den = mlt_properties_get_int(properties, "meta.media.frame_rate_den");
        if (source_rate_num <= 0 || source_rate_den <= 0
            || Rational(source_rate_num, source_rate_den) != asset.frame_rate)
            throw RenderError(RenderErrorCode::decode_failed, "Decoded frame rate disagrees with prepared CFR metadata");
        if (mlt_properties_get_int(properties, "video_index") != asset.video_stream_index)
            throw RenderError(RenderErrorCode::decode_failed, "Requested video stream was not selected");
        const auto byte_count = checked_source_bytes(width, height);
        DecodedFrame result{width, height, {}};
        result.rgba.assign(pixels, pixels + byte_count); // Owned before frame close.
        return result;
    }

    std::optional<DecodedFrame> decode_clip(const Scene& scene, const Clip& clip, Time time) {
        const auto& asset = find_media(scene, clip.source_id);
        if (asset.state != MediaState::ready)
            throw RenderError(RenderErrorCode::media_not_ready, "Media is not ready: " + asset.id);
        std::int64_t index = 0;
        if (!asset.is_still_image) {
            const auto source_time = clip.mapping.source_time(time);
            // Explicit native-compatible leading hold. The normalization
            // origin remains unchanged, so all later frame times stay intact.
            const bool hold_first = asset.hold_first_frame_before_start &&
                source_time >= Time(0) && source_time < asset.normalization_start;
            if (asset.hold_last_frame_until && (!asset.logical_extent || asset.normalized_frame_count <= 0
                    || *asset.hold_last_frame_until <= asset.logical_extent->end))
                throw RenderError(RenderErrorCode::invalid_scene, "Invalid finite last-frame hold metadata");
            const bool hold_last = asset.hold_last_frame_until &&
                source_time >= asset.logical_extent->end && source_time < *asset.hold_last_frame_until;
            if (hold_last) {
                index = asset.normalized_frame_count - 1;
            } else if (!hold_first) {
                if (asset.logical_extent && !asset.logical_extent->contains(source_time))
                    return std::nullopt;
                const auto local = normalized_source_time(asset, clip.mapping, time);
                if (local < Rational(0)) return std::nullopt;
                index = (local * asset.frame_rate).floor();
            }
        }
        try { return decode(asset, index); }
        catch (const RenderError& error) { throw SourceError(asset, error); }
    }

    Surface clip_image(const Scene& scene, const Clip& clip, Time time) {
        const auto image = decode_clip(scene, clip, time);
        if (!image) return Surface(scene.width, scene.height);
        auto surface = fit_image(*image, scene.width, scene.height, clip.fit);
        apply_effects(surface, clip.effects);
        opacity(surface, clip_opacity_at(clip, time));
        return surface;
    }

    static void composite(Surface& result, const Surface& foreground) {
        for (std::size_t i = 0; i < result.pixels.size(); ++i)
            result.pixels[i] = over(foreground.pixels[i],result.pixels[i]);
    }

    static void adjust(const Scene& scene, Surface& output, const Clip& clip, Time time) {
        const float weight = static_cast<float>(clip_opacity_at(clip,time));
        if (clip.bypass || !weight || clip.effects.empty()) return;
        auto effects = evaluated(scene,clip.effects,time);
        auto mask_fx = inherited(scene,clip,time);
        if (clip.mask_transform && !effects.empty() && effects.front().service == "reamier.transform") {
            mask_fx.insert(mask_fx.begin(),effects.front());
            effects.erase(effects.begin());
        }
        if (effects.empty()) return;
        auto filtered = output;
        apply_effects(filtered,effects);
        std::optional<Surface> mask;
        if (!mask_fx.empty()) {
            mask.emplace(scene.width,scene.height);
            for (auto& pixel : mask->pixels) pixel.a = 1;
            apply_effects(*mask,mask_fx);
        }
        for (std::size_t i = 0; i < output.pixels.size(); ++i)
            output.pixels[i] = mix(output.pixels[i],filtered.pixels[i],weight * (mask ? mask->pixels[i].a : 1));
    }

    Surface flat_scene(const Scene& scene, Time time) {
        Surface output(scene.width, scene.height);
        const bool solo = std::any_of(scene.tracks.begin(), scene.tracks.end(), [](const VideoTrack& t) { return t.enabled && t.solo; });
        for (auto track = scene.tracks.rbegin(); track != scene.tracks.rend(); ++track) {
            if (!track->enabled || (solo && !track->solo)) continue;
            Surface composed(scene.width, scene.height);
            for (const auto& layer : layers_at(*track, time)) {
                const Clip* first = layer.outgoing ? layer.outgoing : layer.incoming;
                if (!first) continue;
                auto foreground = clip_image(scene, *first, time);
                if (layer.outgoing && layer.incoming && layer.dissolve) {
                    auto incoming = clip_image(scene, *layer.incoming, time);
                    const auto progress = static_cast<float>(layer.dissolve->progress(time));
                    for (std::size_t i = 0; i < foreground.pixels.size(); ++i)
                        foreground.pixels[i] = mix(foreground.pixels[i], incoming.pixels[i], progress);
                }
                for (std::size_t i = 0; i < foreground.pixels.size(); ++i)
                    composed.pixels[i] = over(foreground.pixels[i], composed.pixels[i]);
            }
            apply_effects(composed, track->effects);
            opacity(composed, track->opacity);
            for (std::size_t i = 0; i < output.pixels.size(); ++i)
                output.pixels[i] = over(composed.pixels[i], output.pixels[i]);
        }
        return output;
    }

    Surface group(const Scene& scene, Time time, const std::string& owner,
                  const std::string& folder, int depth, int& visits) {
        if (depth > 48 || ++visits > 4096 || (depth + 5ULL) * sizeof(Pixel) * scene.width * scene.height >
            RendererLimits::max_working_buffer_bytes)
            throw RenderError(RenderErrorCode::invalid_scene,"Layer graph exceeds the rendering budget");
        Surface output(scene.width,scene.height);
        for (auto it = scene.tracks.rbegin(); it != scene.tracks.rend(); ++it) {
            if (!it->enabled || it->folder != folder || !visible_track(scene,*it)) continue;
            const bool children = std::any_of(scene.tracks.begin(),scene.tracks.end(),
                [&](const auto& t){return t.folder == it->id;});
            std::optional<Surface> local;
            if (children) local = group(scene,time,owner,it->id,depth+1,visits);
            auto track = scoped_track(*it,owner);
            const auto image = [&](const Clip& clip) {
                if (clip.kind == LayerKind::media) {
                    auto copy = clip;
                    copy.effects = evaluated(scene,clip.effects,time);
                    return clip_image(scene,copy,time);
                }
                auto generate = [&]() {
                    if (clip.kind == LayerKind::composition) {
                        auto offset = clip.mapping.source_time(time);
                        if (clip.reverse_composition) offset = clip.composition_length - offset - Time(1,1000000000);
                        return group(scene,clip.composition_start + offset,clip.source_id,"",depth+1,visits);
                    }
                    Surface fill(scene.width,scene.height);
                    Pixel color{float(clip.rgb >> 16 & 255)/255,float(clip.rgb >> 8 & 255)/255,float(clip.rgb & 255)/255,1};
                    std::fill(fill.pixels.begin(),fill.pixels.end(),color);
                    return fill;
                };
                auto surface = generate();
                apply_effects(surface,evaluated(scene,clip.effects,time));
                opacity(surface,clip_opacity_at(clip,time));
                return surface;
            };
            const auto flush = [&]() {
                if (!local) return;
                apply_effects(*local,evaluated(scene,it->effects,time));
                opacity(*local,it->opacity);
                composite(output,*local);
                local.reset();
            };
            for (const auto& layer : layers_at(track,time)) {
                const auto* first = layer.outgoing ? layer.outgoing : layer.incoming;
                if (first->kind == LayerKind::adjustment) {
                    flush();
                    adjust(scene,output,*first,time);
                    continue;
                }
                auto foreground = image(*first);
                apply_effects(foreground,inherited(scene,*first,time));
                if (layer.outgoing && layer.incoming && layer.dissolve) {
                    auto incoming = image(*layer.incoming);
                    apply_effects(incoming,inherited(scene,*layer.incoming,time));
                    const float progress = static_cast<float>(layer.dissolve->progress(time));
                    for (std::size_t i = 0; i < foreground.pixels.size(); ++i)
                        foreground.pixels[i] = mix(foreground.pixels[i],incoming.pixels[i],progress);
                }
                if (!local) local.emplace(std::move(foreground));
                else composite(*local,foreground);
            }
            flush();
        }
        return output;
    }

    Frame render(const Scene& scene, Time time) {
        std::lock_guard<std::mutex> guard(mlt_mutex);
        const auto canvas_pixels = checked_canvas_pixels(scene.width, scene.height);
        try { validate_scene(scene); }
        catch (const std::exception& error) { throw RenderError(RenderErrorCode::invalid_scene, error.what()); }
        const bool layered = std::any_of(scene.tracks.begin(),scene.tracks.end(),[](const auto& t) {
            return !t.folder.empty() || std::any_of(t.clips.begin(),t.clips.end(),[](const auto& c) {
                return c.kind != LayerKind::media || !c.parent.empty() || !c.parent_keys.empty() || !c.owner.empty();
            });
        });
        if (options.backend != RenderBackend::cpu && !gpu_disabled) {
#if defined(REAMIER_BUILD_GPU)
            try {
                if (!gpu) {
                    ++diagnostic.gpu_attempts;
                    gpu = std::make_unique<detail::GpuCompositor>(
                        options.backend == RenderBackend::gpu && options.allow_software_gl);
                    const auto& info = gpu->info();
                    diagnostic.gl_vendor = info.vendor; diagnostic.gl_renderer = info.renderer;
                    diagnostic.gl_version = info.version; diagnostic.software_gl = info.software;
                    diagnostic.gpu_available = info.available;
                    if (!info.available) throw detail::GpuError(info.error);
                }
                // This caller holds the sole MLT lock while synchronously
                // waiting for the GL worker. decode_clip does not re-lock it;
                // no other thread accesses the decoder cache until completion.
                auto frame = gpu->render(scene, time, [&](const Clip& clip, Time at) { return decode_clip(scene, clip, at); });
                diagnostic.hardware_accelerated = gpu->info().hardware;
                diagnostic.active_backend = diagnostic.hardware_accelerated ? "opengl-hardware" : "opengl-software";
                ++diagnostic.gpu_frames;
                return frame;
            } catch (const detail::GpuError& error) { disable_gpu(error.what()); }
              catch (const std::bad_alloc&) { disable_gpu("OpenGL allocation failed"); }
              catch (const std::system_error& error) { disable_gpu(std::string("OpenGL worker failed: ") + error.what()); }
#else
            disable_gpu("OpenGL compositor was disabled at build time");
#endif
        }
        // CPU fallback always resolves and renders this same immutable scene
        // at this same exact time. A previous frame is never substituted.
        int visits = 0;
        auto output = layered ? group(scene,time,"","",0,visits) : flat_scene(scene,time);
        Frame result{scene.width, scene.height, std::vector<std::uint8_t>(canvas_pixels * 4)};
        const auto quantize = [](float value) {
            return static_cast<std::uint8_t>(std::floor(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f));
        };
        for (std::size_t i = 0; i < output.pixels.size(); ++i) {
            const auto p = output.pixels[i];
            const auto alpha = quantize(p.a);
            result.rgba[i * 4] = std::min(quantize(p.r), alpha);
            result.rgba[i * 4 + 1] = std::min(quantize(p.g), alpha);
            result.rgba[i * 4 + 2] = std::min(quantize(p.b), alpha);
            result.rgba[i * 4 + 3] = alpha;
        }
        diagnostic.active_backend = "cpu";
        diagnostic.hardware_accelerated = false;
        ++diagnostic.cpu_frames;
        return result;
    }

    void disable_gpu(std::string reason) {
        gpu_disabled = true;
        diagnostic.gpu_available = false;
        diagnostic.hardware_accelerated = false;
        diagnostic.active_backend = "cpu";
        diagnostic.fallback_reason = std::move(reason);
#if defined(REAMIER_BUILD_GPU)
        gpu.reset(); // Release GPU allocations before allocating CPU surfaces.
#endif
    }

    RendererOptions options;
    RendererDiagnostics diagnostic;
    bool gpu_disabled = false;
#if defined(REAMIER_BUILD_GPU)
    std::unique_ptr<detail::GpuCompositor> gpu;
#endif

    std::list<std::unique_ptr<Decoder>> decoders; // Most recently used first.
    std::uint64_t cached_source_pixels = 0;
    std::uint64_t opened_decoders = 0;
    std::uint64_t evicted_decoders = 0;
};

Renderer::Renderer(std::string repository, RendererOptions options) : impl_(std::make_unique<Impl>(repository, options)) {}
Renderer::Renderer(RendererOptions options, std::string repository) : Renderer(std::move(repository), options) {}
Renderer::~Renderer() = default;
Frame Renderer::render(const Scene& scene, Time time) {
    try { return impl_->render(scene, time); }
    catch (const RenderError&) { throw; }
    catch (const std::exception& error) { throw RenderError(RenderErrorCode::invalid_scene, error.what()); }
}
Frame Renderer::preview(Scene& scene, Time time, std::string& warning) {
    warning.clear();
    for (;;) {
        try { return render(scene, time); }
        catch (const SourceError& error) {
            // Rebuild layers so the remaining side of a dissolve stays opaque.
            bool changed = false;
            for (auto& track : scene.tracks) for (auto& clip : track.clips) {
                if (clip.enabled && clip.source_id == error.source) {
                    clip.enabled = false;
                    changed = true;
                }
            }
            if (!changed) throw;
            if (warning.empty()) warning = error.what();
        }
    }
}
Frame Renderer::render_frame(const Scene& scene, std::int64_t index) {
    try { return render(scene, frame_time(index, scene.frame_rate)); }
    catch (const RenderError&) { throw; }
    catch (const std::exception& error) { throw RenderError(RenderErrorCode::invalid_scene, error.what()); }
}
void Renderer::clear_cache() {
    std::lock_guard<std::mutex> guard(mlt_mutex);
    impl_->decoders.clear();
    impl_->cached_source_pixels = 0;
}
DecoderCacheStats Renderer::decoder_cache_stats() const {
    std::lock_guard<std::mutex> guard(mlt_mutex);
    return {impl_->decoders.size(), impl_->cached_source_pixels,
            impl_->opened_decoders, impl_->evicted_decoders};
}
RendererDiagnostics Renderer::diagnostics() const {
    std::lock_guard<std::mutex> guard(mlt_mutex);
    return impl_->diagnostic;
}

} // namespace reamier
