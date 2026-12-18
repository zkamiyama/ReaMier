// SPDX-License-Identifier: GPL-3.0-or-later
// Earlier portions remain available under LICENSE.Unlicense.

#include "reamier/renderer.hpp"
#include "render_parameters.hpp"
#include "demand.hpp"
#include "checkpoints.hpp"
#include "mlt_scene.hpp"
#if defined(REAMIER_BUILD_GPU)
#include "gpu_compositor.hpp"
#endif

extern "C" {
#include <framework/mlt_factory.h>
#include <framework/mlt_version.h>
#include <framework/mlt_playlist.h>
#if LIBMLT_VERSION_MINOR >= 42
#include <framework/mlt_link.h>
#endif
#include <framework/mlt_frame.h>
#include <framework/mlt_producer.h>
#include <framework/mlt_profile.h>
}

#ifdef REAMIER_OCIO
#include <OpenColorIO/OpenColorIO.h>
#endif
#ifdef REAMIER_EXR
#include <OpenEXR/ImfInputFile.h>
#include <OpenEXR/ImfHeader.h>
#include <OpenEXR/ImfChannelList.h>
#include <OpenEXR/ImfFrameBuffer.h>
#endif
#include <algorithm>
#include <unordered_set>
#include <atomic>
#include <cmath>
#include <cstring>
#include "mlt_openfx_requests.h"
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <list>
#include <mutex>
#include <optional>
#include <set>
#include <utility>
#include <tuple>

namespace reamier {
namespace {

using detail::parameter;
using detail::check_parameters;

// Global state is only touched during factory lifetime and service discovery.
// Plugin code can synchronously request another prefix via the OFX C callback.
std::mutex mlt_mutex;
std::recursive_mutex plugin_mutex;
void check_current(const Scene& scene) {
    if(scene.cancelled && scene.cancelled())
        throw RenderError(RenderErrorCode::cancelled,"Render request was superseded");
}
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

void transfer(Surface& surface,const Scene& scene,int src,Working dst,Boundary mode=automatic_view) {
    const bool view=needs_view(src,dst.space,mode);
    if (view && dst.space!=1 && dst.space!=3)
        throw std::invalid_argument("Display transform requires an SDR destination");
#ifdef REAMIER_OCIO

    OCIO_NAMESPACE::ConstCPUProcessorRcPtr processor;
    if (view) {
        if (scene.ocio_config.empty() || scene.ocio_display.empty() || scene.ocio_view.empty())
            throw std::invalid_argument("Select an OCIO config, sRGB display and view in Root");
        auto config=OCIO_NAMESPACE::Config::CreateFromFile(scene.ocio_config.c_str());
        processor=config->getProcessor("ACEScg",scene.ocio_display.c_str(),scene.ocio_view.c_str(),
                                       OCIO_NAMESPACE::TRANSFORM_DIR_FORWARD)->getDefaultCPUProcessor();
    }
#else
    (void)scene;
    if (view) throw std::invalid_argument("Display transform requires an OpenColorIO build");
#endif
    for (auto& p:surface.pixels) {
        if (p.a<=0) { p={}; continue; }
        float rgb[]{p.r/p.a,p.g/p.a,p.b/p.a};
        if (mode!=bypass_color) {
            convert_rgb(rgb,src,view ? 4 : dst.space);
#ifdef REAMIER_OCIO
            if (view) {
                processor->applyRGB(rgb);
                convert_rgb(rgb,1,dst.space);
            }
#endif
        }
        p.a=sample_depth(p.a,dst.depth);
        p.r=sample_depth(rgb[0],dst.depth)*p.a;
        p.g=sample_depth(rgb[1],dst.depth)*p.a;
        p.b=sample_depth(rgb[2],dst.depth)*p.a;
    }
}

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

Surface fit_image(const DecodedFrame& straight, int width, int height, FitMode fit,detail::Region part={}) {
    if (!part.right) part={0,0,width,height};
    Surface result(part.right-part.x,part.bottom-part.y);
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
    for (int y = part.y; y < part.bottom; ++y) {
        const double source_y = (y + 0.5 - height * 0.5) / sy + straight.height * 0.5 - 0.5;
        for (int x = part.x; x < part.right; ++x) {
            const double source_x = (x + 0.5 - width * 0.5) / sx + straight.width * 0.5 - 0.5;
            if (source_x >= -0.5 && source_x < straight.width - 0.5
                && source_y >= -0.5 && source_y < straight.height - 0.5)
                result.pixels[static_cast<std::size_t>(y-part.y) * result.width + (x-part.x)] = bilinear(source_x, source_y, fetch);
        }
    }
    return result;
}

void opacity(Surface& surface, double amount) {
    detail::validate_opacity(amount);
    const auto factor = static_cast<float>(amount);
    for (auto& p : surface.pixels) { p.r *= factor; p.g *= factor; p.b *= factor; p.a *= factor; }
}

struct Decoder {
    std::mutex use;
    std::shared_ptr<const DecodedFrame> sample;
    std::int64_t last_index=-1;
    bool last_mapped=false;
    mlt_profile profile = nullptr;
    mlt_producer producer = nullptr;
    std::string asset_id;
    std::string signature;
    std::filesystem::file_time_type modified;
    std::uintmax_t size = 0;
    std::uint64_t source_pixels = 0;
#if LIBMLT_VERSION_MINOR >= 42
    mlt_link remap=nullptr;
#endif
    ~Decoder() {
#if LIBMLT_VERSION_MINOR >= 42
        if (remap) mlt_link_close(remap);
#endif
        if (producer) mlt_producer_close(producer);
        if (profile) mlt_profile_close(profile);
    }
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
    result.erase(std::remove_if(result.begin(),result.end(),[](const Effect& fx) {
        return fx.service == "reamier.time_remap";
    }), result.end());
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

class Renderer::Impl {
public:
    struct Native {
        std::string id, service;
        std::unique_ptr<mlt_profile_s,decltype(&mlt_profile_close)> profile{mlt_profile_init(nullptr),mlt_profile_close};
        using Filter=std::unique_ptr<mlt_filter_s,decltype(&mlt_filter_close)>;
        Filter convert{nullptr,mlt_filter_close}, filter{nullptr,mlt_filter_close};
        std::unique_ptr<mlt_playlist_s,decltype(&mlt_playlist_close)> playlist{nullptr,mlt_playlist_close};
        mlt_playlist fx_cut() {
            if (playlist) return playlist.get();
            decltype(playlist) list(mlt_playlist_init(),mlt_playlist_close);
            std::unique_ptr<mlt_producer_s,decltype(&mlt_producer_close)> source(
                mlt_factory_producer(profile.get(),"color","black"),mlt_producer_close);
            if (!source || !list) throw std::runtime_error("Cannot create adjustment cut");
            mlt_service_set_profile(mlt_playlist_service(list.get()),profile.get());
            mlt_properties_set_int(MLT_PRODUCER_PROPERTIES(source.get()),"meta.fx_cut",1);
            if (mlt_producer_attach(source.get(),filter.get()) ||
                mlt_playlist_append_io(list.get(),source.get(),0,0))
                throw std::runtime_error("Cannot attach adjustment filter");
            playlist=std::move(list);
            return playlist.get();
        }
        Native(const Scene& scene,const Effect& fx,const std::string& name):id(fx.id),service(name) {
            if (!profile) throw std::bad_alloc();
            profile->width=scene.width; profile->height=scene.height;
            profile->frame_rate_num=static_cast<int>(scene.frame_rate.numerator());
            profile->frame_rate_den=static_cast<int>(scene.frame_rate.denominator());
            convert.reset(mlt_factory_filter(profile.get(),"imageconvert",nullptr));
            filter.reset(mlt_factory_filter(profile.get(),name.c_str(),nullptr));
            if (!filter || !convert)
                throw RenderError(RenderErrorCode::unsupported_effect,"MLT filter unavailable: "+name);
        }
    };
    std::list<Native> filters;

    template<class Channel> struct Image {
        std::vector<Channel> data;
        FrameGuard guard;
        mlt_frame frame=nullptr;
        int w,h;
        uint8_t* bytes=nullptr;
        mlt_image_format format;
        Image(const Surface& surface,const Scene& scene,Time time,mlt_image_format fmt,mlt_service service,mlt_playlist cut=nullptr)
            :data(surface.pixels.size()*4),w(scene.width),h(scene.height),format(fmt) {

            auto q=[](float f){return static_cast<Channel>(std::clamp(f,0.f,1.f)*std::numeric_limits<Channel>::max()+.5f);};
            auto dst=data.data();
            for (auto p:surface.pixels) {
                float inv=p.a>0 ? 1.f/p.a : 0.f;
                *dst++=q(p.r*inv); *dst++=q(p.g*inv); *dst++=q(p.b*inv); *dst++=q(p.a);
            }
            if (cut) {
                if (mlt_producer_seek(mlt_playlist_producer(cut),0) ||
                    mlt_service_get_frame(mlt_playlist_service(cut),&guard.frame,0) || !guard.frame ||
                    !mlt_properties_get_int(MLT_FRAME_PROPERTIES(guard.frame),"fx_cut"))
                    throw std::runtime_error("Invalid MLT adjustment cut");
                frame=guard.frame;
            } else guard.frame=frame=mlt_frame_init(service);
            if (!frame) throw std::bad_alloc();
            auto fp=MLT_FRAME_PROPERTIES(frame);

            mlt_properties_set_int(fp,"width",w);
            mlt_properties_set_int(fp,"height",h);
            mlt_properties_set_int(fp,"format",format);
            mlt_properties_set_int(fp,"progressive",1);
            mlt_frame_set_position(frame,static_cast<mlt_position>((time*scene.frame_rate).floor()));
            bytes=reinterpret_cast<uint8_t*>(data.data());
            if (mlt_frame_set_image(frame,bytes,static_cast<int>(data.size()*sizeof(Channel)),nullptr))
                throw std::bad_alloc();
        }
        void read(Surface& surface,const Surface* incoming=nullptr,float weight=0) {
            constexpr float max_channel=std::numeric_limits<Channel>::max();
            auto requested=format;
            if (mlt_frame_get_image(frame,&bytes,&requested,&w,&h,1) || !bytes || requested!=format ||
                w!=surface.width || h!=surface.height || mlt_frame_is_test_card(frame))
                throw RenderError(RenderErrorCode::unsupported_effect,"MLT image processing failed");
            auto src=reinterpret_cast<const Channel*>(bytes);
            for (auto& p:surface.pixels) {
                // luma quantizes both straight RGB and alpha. When coverage
                // is partial, preserve the premultiplied result before it is
                // composited over another layer (including sub-LSB ties).
                const auto* other=incoming ? &incoming->pixels[static_cast<std::size_t>(&p-surface.pixels.data())] : nullptr;
                if (other && (p.a!=1.f || other->a!=1.f)) {
                    p=mix(p,*other,weight);
                } else {
                    const float a=src[3]/max_channel;
                    p={src[0]/max_channel*a,src[1]/max_channel*a,src[2]/max_channel*a,a};
                }
                src+=4;
            }
        }
    };
#if LIBMLT_VERSION_MINOR >= 42
    std::unique_ptr<mlt_profile_s,decltype(&mlt_profile_close)> luma_profile{nullptr,mlt_profile_close};
    std::unique_ptr<mlt_transition_s,decltype(&mlt_transition_close)> luma{nullptr,mlt_transition_close};
    void dissolve(Surface& a,Surface& b,const Scene& scene,Time time,float amount) {
        std::lock_guard<std::recursive_mutex> services(plugin_mutex);
        if (!luma_profile) luma_profile.reset(mlt_profile_init(nullptr));
        if (!luma_profile) throw std::bad_alloc();
        luma_profile->width=scene.width;
        luma_profile->height=scene.height;
        luma_profile->frame_rate_num=static_cast<int>(scene.frame_rate.numerator());
        luma_profile->frame_rate_den=static_cast<int>(scene.frame_rate.denominator());
        if (!luma) {
            std::lock_guard<std::mutex> factory(mlt_mutex);
            luma.reset(mlt_factory_transition(luma_profile.get(),"luma",nullptr));
        }
        if (!luma) throw RenderError(RenderErrorCode::unsupported_effect,"MLT luma unavailable");
        auto props=MLT_TRANSITION_PROPERTIES(luma.get());
        mlt_properties_set_int(props,"alpha_over",1);
        mlt_properties_set_double(props,"fixed",amount);
        auto service=MLT_TRANSITION_SERVICE(luma.get());
        Image<uint16_t> right(b,scene,time,mlt_image_rgba64,service);
        Image<uint16_t> left(a,scene,time,mlt_image_rgba64,service);
        if (mlt_transition_process(luma.get(),left.frame,right.frame)!=left.frame)
            throw RenderError(RenderErrorCode::unsupported_effect,"Invalid dissolve frame");
        left.read(a,&b,amount);
    }
#endif
    std::mutex frame_mutex,decoder_mutex;
    unsigned worker_count=0;
    std::uint64_t parallel_limit=0,decode_limit=0;
    std::atomic<std::uint64_t> sample_hits{0};
    detail::DemandGraph<Surface> demand;
    struct Generation {
        Impl& impl;
        explicit Generation(Impl& owner,const Scene& scene):impl(owner) {
            check_current(scene);
            const auto surface=std::uint64_t(scene.width)*scene.height*sizeof(Pixel);
            const auto headroom=trim_bytes(impl.options.parallel_bytes,RendererLimits::max_working_buffer_bytes,5*surface);
            impl.worker_count=std::min({impl.options.workers,16u,std::max(1u,std::thread::hardware_concurrency())});
            impl.parallel_limit=std::min(headroom,scene.available_bytes);
            // If the GPU path runs, its input queue shares the RAM allowance
            // with temporal effects which may reenter CPU prefix evaluation.
            impl.decode_limit=(impl.options.backend!=RenderBackend::cpu && !impl.gpu_disabled &&
                               (!scene.animation || !scene.automation_key.empty())) ? impl.parallel_limit/2 : 0;
            impl.demand.begin(impl.worker_count,impl.parallel_limit-impl.decode_limit);
        }
        ~Generation() {
            impl.demand.clear();
            impl.diagnostic.scheduled=impl.demand.scheduled();
            impl.diagnostic.joined=impl.demand.joined();
            impl.diagnostic.parallel_peak=impl.demand.peak();
            impl.diagnostic.sample_hits=impl.sample_hits.load();
        }
    };
    struct Checkpoint {
        std::weak_ptr<const void> snapshot;
        std::string key;
        std::int64_t index;
        Surface image;
    };
    std::optional<Checkpoint> checkpoint;
    std::size_t active_filters=0;
    struct TemporalInput {
        Impl* self;
        const Scene* scene;
        const Clip* clip;
        const Effect* consumer;
        std::map<int,std::vector<uint8_t>> samples;
        bool failed=false;
        static uint8_t* fetch(void* opaque,double t,const double* roi,int w,int h,
                              const char* components,const char* depth,size_t* size) noexcept {
            auto& ctx=*static_cast<TemporalInput*>(opaque);
            try {
                if (std::isfinite(t) && t>=0 && t<=2147483647 && t==std::floor(t)
                    && !std::strcmp(components,"OfxImageComponentRGBA")
                    && !std::strcmp(depth,"OfxBitDepthByte")
                    && w==ctx.scene->width && h==ctx.scene->height) {
                    const int index=static_cast<int>(t);
                    if (!roi) throw std::runtime_error("Missing OFX pixel bounds");
                    detail::Region request{int(roi[0]),h-int(roi[3]),int(roi[2]),h-int(roi[1])};
                    const auto at=Time(index)/ctx.scene->frame_rate;
                    const auto bytes=std::size_t(request.right-request.x)*(request.bottom-request.y)*4;
                    auto& storage=ctx.samples[index];
                    std::size_t remaining=ctx.self->options.buffer_limit;
                    for(const auto& sample:ctx.samples)
                        if(sample.first!=index) remaining-=std::min(remaining,sample.second.size());
                    if (!ofx_sample(ctx.clip!=nullptr,ctx.clip && ctx.clip->range.contains(at),
                                    (at*ctx.scene->frame_rate)==Time(index),bytes<=remaining))
                        throw std::runtime_error("unsupported OFX sample");
                    auto stages=evaluated(*ctx.scene,ctx.clip->effects,at);
                    auto edge=std::find_if(stages.begin(),stages.end(),[&](const Effect& e){return e.id==ctx.consumer->id;});
                    if(edge==stages.end()) throw std::runtime_error("Missing temporal edge");
                    auto src=ctx.self->pull(*ctx.scene,*ctx.clip,at,std::size_t(edge-stages.begin()),request);
                    storage.resize(bytes);
                    auto dst=storage.data();
                    auto q=[](float v){return static_cast<uint8_t>(std::clamp(v,0.f,1.f)*255.f+.5f);};
                    for(int y=request.y;y<request.bottom;++y) {
                        auto row=std::size_t(src->height==h?y:y-request.y)*src->width;
                        for(int x=request.x;x<request.right;++x) {
                            auto p=src->pixels[row+(src->width==w?x:x-request.x)];
                            float inv=p.a>0?1.f/p.a:0.f;
                            *dst++=q(p.r*inv); *dst++=q(p.g*inv); *dst++=q(p.b*inv); *dst++=q(p.a);
                        }
                    }
                    *size=storage.size();
                    return storage.data();
                }
            } catch (...) {
                // Never unwind through the C host.
            }
            ctx.failed=true;
            return nullptr;
        }
    };
    template<class Channel>
    void native(Surface& surface,const Scene& scene,Time time,const Effect& fx,
                const std::string& name,mlt_image_format format,double gain=1,double alpha=1,bool adjustment=false,const Clip* input=nullptr) {
        std::lock_guard<std::recursive_mutex> services(plugin_mutex);
        // Nested OFX fetches must never evict a suspended filter.
        struct Pin {
            Impl& owner;
            explicit Pin(Impl& value):owner(value){++owner.active_filters;}
            ~Pin(){if(!--owner.active_filters) while(owner.filters.size()>64) owner.filters.pop_back();}
        } pin(*this);
        auto it=std::find_if(filters.begin(),filters.end(),[&](const Native& f){
            return f.id==fx.id && f.service==name && f.profile->width==scene.width &&
                f.profile->height==scene.height && f.profile->frame_rate_num==scene.frame_rate.numerator() &&
                f.profile->frame_rate_den==scene.frame_rate.denominator();
        });
        if (it==filters.end()) {
            std::lock_guard<std::mutex> factory(mlt_mutex);
            filters.emplace_front(scene,fx,name);

        } else filters.splice(filters.begin(),filters,it);
        auto& entry=filters.front();
        auto filter=entry.filter.get();
        auto props=MLT_FILTER_PROPERTIES(filter);
        if (name=="placebo.render") {
            mlt_properties_set_int(props,"reamier.depth",1);
            mlt_properties_set(props,"preset","high_quality");
            mlt_properties_set_int(props,"deband",1);
            mlt_properties_set(props,"dithering","blue");
        }
        if (name=="brightness") {
            mlt_properties_set_double(props,"level",gain);
            mlt_properties_set_double(props,"alpha",alpha);
        }
        // An fx_cut supplies the filter stack only. Bind the lower composite
        // as its image, preserving the scene's independently evaluated mask.
        auto cut=adjustment ? entry.fx_cut() : nullptr;
        TemporalInput temporal{this,&scene,input,&fx,{}};
        mltofx_request request{options.tile_rows,&temporal,TemporalInput::fetch};
        Image<Channel> image(surface,scene,time,format,MLT_FILTER_SERVICE(filter),cut);
        if (name.rfind("openfx.",0)==0)
            mlt_properties_set_data(MLT_FRAME_PROPERTIES(image.frame),"mlt.openfx.request.v2",&request,0,nullptr,nullptr);
        if (name=="placebo.render") mlt_properties_set_int(MLT_FRAME_PROPERTIES(image.frame),"reamier.depth",1);
        if (mlt_filter_process(entry.convert.get(),image.frame)!=image.frame ||
            (!cut && mlt_filter_process(filter,image.frame)!=image.frame))
            throw RenderError(RenderErrorCode::unsupported_effect,"Cannot attach "+name);
        image.read(surface);
        if (temporal.failed)
            throw RenderError(RenderErrorCode::unsupported_effect,"Cannot resolve OpenFX source time");
    }
    void feedback(Surface& now,const Scene& scene,Time time,const Effect& fx,const Clip* input,bool gpu_sample=false) {
        if(!input) throw std::runtime_error("Feedback requires a clip");
        check_parameters(fx,{"decay"});
        auto stages=evaluated(scene,input->effects,time);
        auto pos=std::find_if(stages.begin(),stages.end(),[&](const auto& e){return e.id==fx.id;});
        if(pos==stages.end()) throw std::runtime_error("Missing feedback stage");
        auto prefix=std::size_t(pos-stages.begin());
        auto n=((time-input->range.start)*scene.frame_rate).floor();
        if(n<=0) return;
        // Preserve the subframe phase while replaying from the first sample.
        auto step=frame_time(1,scene.frame_rate);
        auto start=time-frame_time(n,scene.frame_rate);
        if(!demand_edge(start<time,false,true)) throw std::runtime_error("Invalid feedback time");
        const detail::Region full{0,0,scene.width,scene.height};
        const auto bytes=now.pixels.size()*sizeof(Pixel);
        const auto key=scene.snapshot ? detail::history_key(scene,*input,fx,start) : std::string{};
        const bool save=!key.empty() && bytes<=options.buffer_limit/8;
        const bool resume=save && checkpoint && checkpoint->snapshot.lock()==scene.snapshot &&
            resume_at(checkpoint->key==key,checkpoint->index,n);
        detail::CheckpointFiles files(options);
        std::int64_t prev=resume?checkpoint->index:-1;
        std::optional<Surface> saved;
        if(resume) saved=checkpoint->image;
        if(!key.empty() && files.enabled(bytes) && prev<n-1) {
            Surface disk(scene.width,scene.height);
            const auto index=files.read(key,n,disk.pixels.data(),bytes);
            if(index>prev) {
                prev=index;
                saved=std::move(disk);
            }
        }
        if(saved) ++diagnostic.checkpoint_hits;
        // Each prefix is independent of the recurrence. Keep a small window
        // in flight, then blend in time order with the original FP operations.
        auto enqueue=[&](std::int64_t i) {
            if(i>=0 && i<n) prefetch(scene,*input,start+step*Time(i),prefix,0,true);
        };
        auto window=std::int64_t(std::min(16u,options.workers));
        for(std::int64_t i=prev+1;i<n && i<=prev+window;++i) enqueue(i);
        Surface state=saved ? std::move(*saved) : *pull(scene,*input,start,prefix,full);
        if(!saved && window) enqueue(window);
        for(std::int64_t j=std::max<std::int64_t>(1,prev+1);j<=n;++j) {
            check_current(scene);
            auto t=start+step*Time(j);
            auto sample=j==n?std::shared_ptr<const Surface>{}:pull(scene,*input,t,prefix,full);
            if(window && j<n-window) enqueue(j+window);
            const auto& pixels=sample?sample->pixels:now.pixels;
            const auto stage=evaluated(scene,input->effects,t).at(prefix);
            float keep=static_cast<float>(parameter(stage,"decay",.5,0,1));
            for(std::size_t k=0;k<pixels.size();++k){
                auto& a=state.pixels[k]; auto b=pixels[k];
                a={a.r*keep+b.r*(1-keep),a.g*keep+b.g*(1-keep),
                   a.b*keep+b.b*(1-keep),a.a*keep+b.a*(1-keep)};
            }
            // A cold seek always reconstructs earlier samples on the CPU.
            // GPU rounding in the current sample must never enter that history.
            if(!canonical_state(gpu_sample,j==n)) continue;
            bool latest=j==n || (gpu_sample && j==n-1);
            if(save && latest) checkpoint=Checkpoint{scene.snapshot,key,j,state};
            if(!key.empty() && (latest || j%24==0) && files.enabled(bytes)) {
                check_current(scene);
                if(files.write(key,j,state.pixels.data(),bytes)) ++diagnostic.checkpoint_writes;
            }
        }
        now=std::move(state);
    }
    void apply_effects(const Scene& scene,Time time,Surface& surface, const std::vector<Effect>& effects, [[maybe_unused]] bool adjustment=false,Working profile={},const Clip* input=nullptr) {
        for (const auto& effect : effects) {
            if (!effect.enabled) continue;
            if(effect.service=="reamier.feedback") {
                feedback(surface,scene,time,effect,input);
            } else if (effect.service.rfind("openfx.",0)==0) {
                if (gpu_route(!scene.working.empty(),false,false,true,profile.depth>1)==incompatible_fx)
                    throw RenderError(RenderErrorCode::unsupported_effect,"OpenFX requires an explicit 8-bit composition");
                native<uint8_t>(surface,scene,time,effect,effect.service,mlt_image_rgba,1,1,false,
                                input);
            } else if (effect.service == "reamier.opacity") {
                check_parameters(effect, {"value"});
                const auto value=parameter(effect,"value",1,0,1);
#if LIBMLT_VERSION_MINOR >= 42
                if (!scene.working.empty()) opacity(surface,value);
                else if (value!=1) native<uint16_t>(surface,scene,time,effect,"brightness",mlt_image_rgba64,1,value,adjustment);
#else
                opacity(surface,value);
#endif
            } else if (effect.service == "reamier.brightness") {
                check_parameters(effect, {"gain"});
                const auto gain = static_cast<float>(parameter(effect, "gain", 1, 0, 4));
                if (!scene.working.empty()) {
                    for (auto& p:surface.pixels) { p.r*=gain; p.g*=gain; p.b*=gain; }
                    continue;
                }
#if LIBMLT_VERSION_MINOR >= 42
                if (gain!=1) native<uint16_t>(surface,scene,time,effect,"brightness",mlt_image_rgba64,gain,1,adjustment);
#else
                for (auto& p : surface.pixels) {
                    p.r = std::min(p.r * gain, p.a); p.g = std::min(p.g * gain, p.a); p.b = std::min(p.b * gain, p.a);
                }
#endif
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

    detail::GraphPool graphs;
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
        gpu.reset(); // Its worker releases only Vulkan resources; it never takes the MLT lock.
#endif
#if LIBMLT_VERSION_MINOR >= 42
        luma.reset();
        luma_profile.reset();
#endif
        filters.clear();
        graphs.entries.clear();
        decoders.clear();
        if (--runtime_users == 0) { mlt_factory_close(); runtime_repository.clear(); }
    }

    std::shared_ptr<const DecodedFrame> decode(const MediaAsset& asset, std::int64_t frame_index, [[maybe_unused]] bool mapped) {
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
        // Lock order is cache -> producer. Eviction waits for the producer
        // before unlinking it. A lease never reacquires the cache.
        std::unique_lock<std::mutex> cache_lock(decoder_mutex);
        auto found = std::find_if(decoders.begin(), decoders.end(), [&](const auto& value) {
            return value->asset_id == asset.id;
        });
        if (found != decoders.end() && (*found)->signature != signature) {
            cached_source_pixels -= (*found)->source_pixels;
            { std::lock_guard<std::mutex> drain((*found)->use); }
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
            // decoder count is bounded. An evicted producer has no active lease.
            while (!decoders.empty() && (decoders.size() >= RendererLimits::max_cached_decoders
                    || cached_source_pixels + source_pixels > RendererLimits::max_cached_source_pixels)) {
                cached_source_pixels -= decoders.back()->source_pixels;
                { std::lock_guard<std::mutex> drain(decoders.back()->use); }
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
            {
                std::lock_guard<std::mutex> factory(mlt_mutex);
                decoder->producer = mlt_factory_producer(profile, "avformat", asset.path.c_str());
            }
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
        auto* stored=decoders.front().get();
        std::unique_lock<std::mutex> lease(stored->use);
        cache_lock.unlock();
        if (frame_index < 0 || frame_index > std::numeric_limits<mlt_position>::max()
            || frame_index >= mlt_producer_get_length(stored->producer))
            throw RenderError(RenderErrorCode::decode_failed, "Requested source frame is outside decoded media");
        // Bound the extra sample cache by the existing decoder pixel budget.
        // Path, stream, hash, mtime and size were validated above.
        if(reuse_sample(bool(stored->sample),mapped,stored->last_mapped,frame_index,stored->last_index)){
            ++sample_hits;
            return stored->sample;
        }
        auto input=stored->producer;
        auto position=static_cast<mlt_position>(frame_index);
#if LIBMLT_VERSION_MINOR >= 42
        if (mapped) {
            if (!stored->remap) {
                std::lock_guard<std::mutex> factory(mlt_mutex);
                stored->remap=mlt_factory_link("timeremap",nullptr);
                if (!stored->remap || mlt_link_connect_next(stored->remap,input,stored->profile))
                    throw RenderError(RenderErrorCode::decode_failed,"MLT timeremap unavailable");
            }
            // The scene resolves rational sample boundaries, including nested
            // mappings. Supply one stable sample interval to MLT per video pull.
            const double fps=mlt_producer_get_fps(input);
            const auto center=frame_center_seconds(frame_index,fps);
            if (!(fps>0) || std::floor(center*fps)!=frame_index ||
                mlt_properties_set_double(MLT_LINK_PROPERTIES(stored->remap),"time_map",center))
                throw RenderError(RenderErrorCode::decode_failed,"Cannot map MLT frame");
            input=MLT_LINK_PRODUCER(stored->remap);
            position=0;
        }
#endif
        if (mlt_producer_seek(input,position))
            throw RenderError(RenderErrorCode::decode_failed, "MLT seek failed");
        FrameGuard frame;
        if (mlt_service_get_frame(mlt_producer_service(input), &frame.frame, 0) || !frame.frame)
            throw RenderError(RenderErrorCode::decode_failed, "MLT did not return a frame");
        auto format = mlt_image_rgba;
        int width = asset.width, height = asset.height;
        std::uint8_t* pixels = nullptr;
        // Decoding is lazy: get_image must finish while both frame and producer
        // are alive and under this producer’s exclusive lease.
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
        result.sample_token=std::make_shared<const int>(0);
        stored->sample=std::make_shared<const DecodedFrame>(std::move(result));
        stored->last_index=frame_index;
        stored->last_mapped=mapped;
        return stored->sample;
    }

    std::shared_ptr<const DecodedFrame> decode_clip(const Scene& scene, const Clip& clip, Time time) {
        const auto& asset = find_media(scene, clip.source_id);
        if (asset.state != MediaState::ready)
            throw RenderError(RenderErrorCode::media_not_ready, "Media is not ready: " + asset.id);
        std::int64_t index = 0;
        if (!asset.is_still_image) {
            const auto source_time = video_source_time(scene, clip, time);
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
                    return nullptr;
                const auto local = source_time - asset.normalization_start;
                if (local < Rational(0)) return nullptr;
                index = (local * asset.frame_rate).floor();
            }
        }
        const bool mapped=!asset.is_still_image && (clip.mapping.rate!=Rational(1) ||
            clip.mapping.loop_range || !clip.mapping.markers.empty() ||
            std::any_of(clip.effects.begin(),clip.effects.end(),[](const auto& fx) {
                return fx.enabled && fx.service=="reamier.time_remap";
            }));
        try { return decode(asset, index, mapped); }
        catch (const RenderError& error) { throw SourceError(asset, error); }
    }

#ifdef REAMIER_EXR
    std::vector<Pixel> exr_pixels(const MediaAsset& asset) {
        try {
            Imf::InputFile file(asset.exr_path.c_str());
            const auto box=file.header().dataWindow();
            const auto width=std::int64_t(box.max.x)-box.min.x+1;
            const auto height=std::int64_t(box.max.y)-box.min.y+1;
            if (width!=asset.width || height!=asset.height || width<1 || height<1 ||
                width>RendererLimits::max_source_dimension || height>RendererLimits::max_source_dimension ||
                width*height>RendererLimits::max_canvas_pixels)
                throw std::runtime_error("Unsupported EXR data window");
            std::vector<Pixel> data(std::size_t(width)*height);
            Imf::FrameBuffer buffer;
            const char* channels[]={"R","G","B","A"};
            for (int c=0;c<4;++c) {
                if (c<3 && !file.header().channels().findChannel(channels[c]))
                    throw std::runtime_error("EXR requires RGB channels");
                buffer.insert(channels[c],Imf::Slice::Make(Imf::FLOAT,
                    reinterpret_cast<char*>(data.data())+sizeof(float)*c,box,sizeof(Pixel),sizeof(Pixel)*width,1,1,1.0));
            }
            file.setFrameBuffer(buffer);
            file.readPixels(box.min.y,box.max.y);
            return data;
        } catch (const std::exception& e) {
            throw SourceError(asset,RenderError(RenderErrorCode::decode_failed,e.what()));
        }
    }
#endif
    Surface read_exr(const Scene& scene,const Clip& clip,const MediaAsset& asset,Time time) {
#ifdef REAMIER_EXR
        Surface surface(scene.width,scene.height);
        const auto profile=scene.profile(clip.owner);
        try {
            const int width=asset.width,height=asset.height;
            auto data=exr_pixels(asset);
            double sx=double(scene.width)/width,sy=double(scene.height)/height;
            if (clip.fit==FitMode::contain) sx=sy=std::min(sx,sy);
            if (clip.fit==FitMode::cover) sx=sy=std::max(sx,sy);
            if (clip.fit==FitMode::original) sx=sy=1;
            auto fetch=[&](int x,int y) {
                return data[std::size_t(std::clamp(y,0,int(height)-1))*width+std::clamp(x,0,int(width)-1)];
            };
            for (int y=0;y<scene.height;++y) for (int x=0;x<scene.width;++x) {
                double u=(x+.5-scene.width*.5)/sx+width*.5-.5;
                double v=(y+.5-scene.height*.5)/sy+height*.5-.5;
                if (u>=-.5 && v>=-.5 && u<width-.5 && v<height-.5)
                    surface.pixels[std::size_t(y)*scene.width+x]=bilinear(u,v,fetch);
            }
        } catch (const std::exception& e) {
            throw SourceError(asset,RenderError(RenderErrorCode::decode_failed,e.what()));
        }
        // Untagged RGB EXR is assumed premultiplied and in the composition's linear primaries.
        transfer(surface,scene,profile.space==4 ? 4 : 2,profile);

        return surface;
#else
        (void)scene; (void)clip; (void)asset; (void)time;
        throw RenderError(RenderErrorCode::decode_failed,"Managed EXR requires OpenEXR support");
#endif
    }

    Surface clip_image(const Scene& scene, const Clip& clip, Time time) {
        const auto& asset=find_media(scene,clip.source_id);
        if (direct_exr(!scene.working.empty(),asset.state==MediaState::ready,asset.is_still_image,!asset.exr_path.empty()))
            return read_exr(scene,clip,asset,time);
        const auto image = decode_clip(scene, clip, time);
        if (!image) return Surface(scene.width, scene.height);
        auto surface = fit_image(*image, scene.width, scene.height, clip.fit);
        if (!scene.working.empty()) transfer(surface,scene,1,scene.profile(clip.owner));

        return surface;
    }

    static void composite(Surface& result, const Surface& foreground) {
        for (std::size_t i = 0; i < result.pixels.size(); ++i)
            result.pixels[i] = over(foreground.pixels[i],result.pixels[i]);
    }

    void adjust(const Scene& scene, Surface& output, const Clip& clip, Time time) {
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
        apply_effects(scene,time,filtered,effects,true,scene.profile(clip.owner));
        std::optional<Surface> mask;
        if (!mask_fx.empty()) {
            mask.emplace(scene.width,scene.height);
            for (auto& pixel : mask->pixels) pixel.a = 1;
            apply_effects(scene,time,*mask,mask_fx);
        }
        for (std::size_t i = 0; i < output.pixels.size(); ++i)
            output.pixels[i] = mix(output.pixels[i],filtered.pixels[i],weight * (mask ? mask->pixels[i].a : 1));
    }

    struct FrameCache {
        using Key=std::tuple<std::string,Time,int,int>;
        std::map<Key,PackedChannels> frames;
        std::size_t used=0;
        // Independent precompositions cannot share mutable MLT tractor state.
        std::unique_ptr<detail::GraphPool> isolated;
        void reserve_work(std::size_t work) {
            if (work+used>RendererLimits::max_working_buffer_bytes) {
                frames.clear();
                used=0;
            }
        }
    };

    static detail::DemandKey key_for(const Scene& scene,const Clip& clip,Time at,
                                     std::size_t count,detail::Region region) {
        const auto w=scene.profile(clip.owner);
        return {clip.id,count,at,scene.width,scene.height,w.depth,w.space,
                region.x,region.y,region.right,region.bottom};
    }
    static bool independent(const Scene& scene,const Effect& fx) {
        if(!fx.enabled) return true;
        if(fx.service=="reamier.parent" || fx.service=="reamier.transform" ||
           fx.service=="reamier.time_remap") return true;
        return !scene.working.empty() && (fx.service=="reamier.brightness" || fx.service=="reamier.opacity");
    }
    bool prefetch(const Scene& scene,const Clip& clip,Time at,std::size_t count,int depth,
                  bool temporal=false) {
        if(!worker_count || !parallel_limit || clip.kind==LayerKind::adjustment ||
           clip.kind==LayerKind::controller || (scene.animation && scene.automation_key.empty())) return false;
        check_current(scene);
        auto stages=evaluated(scene,clip.effects,at);
        if(count>stages.size()) return false;
        stages.resize(count);
        auto pure=[&](const Effect& fx){return independent(scene,fx);};
        const auto cut=parallel_prefix(stages,pure);
        if(temporal && cut<count) return false;
        stages.resize(cut);
        count=cut;
        std::uint64_t pixels=std::uint64_t(scene.width)*scene.height;
        std::uint64_t cost=2*pixels*sizeof(Pixel);
        if(clip.kind==LayerKind::media) {
            const auto& asset=find_media(scene,clip.source_id);
            cost+=checked_source_bytes(asset.width,asset.height)*(asset.exr_path.empty()?1:4);
        } else if(clip.kind==LayerKind::composition) {
            if((scene.baked || scene.float_baked) && scene.automation_key.empty()) return false;
            // Only submit independent subtrees. External services run in the
            // ordered consumer. Charge the deepest possible live folder stack.
            std::vector<std::string> pending{clip.source_id};
            std::unordered_set<std::string> visited;
            while(!pending.empty()) {
                auto owner=std::move(pending.back());
                pending.pop_back();
                if(!visited.insert(owner).second) continue;
                for(const auto& t:scene.tracks) {
                    if(!std::all_of(t.effects.begin(),t.effects.end(),pure)) return false;
                    for(const auto& c:t.clips) if(c.owner==owner) {
                        if(!std::all_of(c.effects.begin(),c.effects.end(),pure)) return false;
                        if(c.kind==LayerKind::composition) pending.push_back(c.source_id);
                    }
                }
            }
            cost=(6+std::min<std::size_t>(48,scene.tracks.size()))*pixels*sizeof(Pixel);
        }
        const detail::Region full{0,0,scene.width,scene.height};
        auto key=key_for(scene,clip,at,count,full);
        const bool accepted=demand.prefetch(key,cost,job_priority(scene.speculative,scene.preview_history),
            [this,&scene,&clip,key,at,stages=std::move(stages),full,depth] {
                check_current(scene);
                return demand.pull(key,full,full,0,0,[&] {
                    FrameCache cache;
                    if(clip.kind==LayerKind::composition) {
                        cache.isolated=std::make_unique<detail::GraphPool>();
                        cache.isolated->begin_frame(scene);
                    }
                    int visits=0;
                    return compute_prefix(scene,clip,at,stages,depth,visits,cache);
                },clip.kind!=LayerKind::composition);
            });
        if(accepted && temporal) ++diagnostic.feedback_jobs;
        return accepted;
    }
    std::shared_ptr<const Surface> pull(const Scene& scene,const Clip& clip,Time at,
                                        std::size_t count,detail::Region roi) {
        auto profile=scene.profile(clip.owner);
        detail::Region actual{0,0,scene.width,scene.height};
        bool local=false;
        if (!count && clip.kind==LayerKind::media) {
            const auto& asset=find_media(scene,clip.source_id);
            local=!direct_exr(!scene.working.empty(),asset.state==MediaState::ready,
                              asset.is_still_image,!asset.exr_path.empty());
            if(local) actual=roi;
        }
        const int width=actual.right-actual.x,height=actual.bottom-actual.y;
        auto bytes=std::size_t(width)*height*sizeof(Pixel);
        const auto key=key_for(scene,clip,at,count,actual);
        if(auto async=demand.consume(key)) return async;
        auto stages=evaluated(scene,clip.effects,at);
        if(!demand_edge(false,count<stages.size(),false)) throw std::runtime_error("Invalid upstream stage");
        stages.resize(count);
        const bool terminal=clip.kind!=LayerKind::composition &&
            parallel_prefix(stages,[&](const auto& fx){return independent(scene,fx);})==count;
        return demand.pull(key,
            roi,actual,bytes,std::min<std::size_t>(options.buffer_limit/4,128ULL<<20),[&]{
                if(local) {
                    auto decoded=decode_clip(scene,clip,at);
                    if(!decoded) return Surface(width,height);
                    auto tile=fit_image(*decoded,scene.width,scene.height,clip.fit,actual);
                    if (!scene.working.empty()) transfer(tile,scene,1,profile);
                    return tile;
                }
                FrameCache cache;
                int visits=0;
                return compute_prefix(scene,clip,at,stages,0,visits,cache);
            },terminal);
    }
    Surface compute_prefix(const Scene& scene,const Clip& clip,Time time,const std::vector<Effect>& stages,
                           int depth,int& visits,FrameCache& cache) {
                auto generate = [&]() {
                    if(clip.kind==LayerKind::media) return clip_image(scene,clip,time);
                    if (clip.kind == LayerKind::composition) {
                        auto offset = video_source_time(scene, clip, time);
                        if(scene.float_baked) {
                            int w=0,h=0;
                            auto p=scene.float_baked(clip,offset,w,h);
                            if(w>0 && h>0 && p.size()==std::size_t(w)*h*4) {
                                Surface image(scene.width,scene.height);
                                auto fetch=[&](int x,int y){
                                    auto i=(std::size_t(std::clamp(y,0,h-1))*w+std::clamp(x,0,w-1))*4;
                                    return Pixel{p[i],p[i+1],p[i+2],p[i+3]};
                                };
                                for(int y=0;y<scene.height;++y) for(int x=0;x<scene.width;++x)
                                    image.pixels[std::size_t(y)*scene.width+x]=bilinear((x+.5)*w/scene.width-.5,(y+.5)*h/scene.height-.5,fetch);
                                transfer(image,scene,scene.profile(clip.source_id).space,scene.profile(clip.owner),clip.boundary);
                                return image;
                            }
                        }
                        if(scene.baked) {
                            DecodedFrame cached;
                            cached.rgba=scene.baked(clip,offset,cached.width,cached.height);
                            if(!cached.rgba.empty()) {
                                if(cached.width<=0 || cached.height<=0 || cached.rgba.size()!=std::size_t(cached.width)*cached.height*4)
                                    throw RenderError(RenderErrorCode::decode_failed,"Invalid composition proxy");
                                auto image=fit_image(cached,scene.width,scene.height,FitMode::stretch);
                                if(!scene.working.empty())
                                    transfer(image,scene,1,scene.profile(clip.owner),clip.boundary);
                                return image;
                            }
                        }
                        auto child=child_frame(scene,clip.composition_start + offset,clip,depth+1,visits,cache);
                        if (!scene.working.empty())
                            transfer(child,scene,scene.profile(clip.source_id).space,scene.profile(clip.owner),clip.boundary);
                        return child;
                    }
                    Surface fill(scene.width,scene.height);
                    Pixel color{float(clip.rgb >> 16 & 255)/255,float(clip.rgb >> 8 & 255)/255,float(clip.rgb & 255)/255,1};
                    std::fill(fill.pixels.begin(),fill.pixels.end(),color);
                    if (!scene.working.empty()) transfer(fill,scene,1,scene.profile(clip.owner));
                    return fill;
                };
        auto surface=generate();
        apply_effects(scene,time,surface,stages,false,scene.profile(clip.owner),&clip);
        return surface;
    }

    Surface child_frame(const Scene& scene,Time tick,const Clip& clip,int depth,int& visits,FrameCache& cache) {
        const auto profile=scene.profile(clip.source_id);
        FrameCache::Key key{clip.source_id,tick,profile.depth,profile.space};
        const auto pixels=std::size_t(scene.width)*scene.height;
        const auto live=(depth+5ULL)*sizeof(Pixel)*pixels;
        cache.reserve_work(live);
        auto found=cache.frames.find(key);
        if (found!=cache.frames.end()) {
            Surface out(scene.width,scene.height);
            const auto& packed=found->second;
            std::size_t i=0;
            for (auto& p:out.pixels) {
                float a=packed.get(i+3);
                p={packed.get(i)*a,packed.get(i+1)*a,packed.get(i+2)*a,a};
                i+=4;
            }
            return out;
        }
        const detail::Region full{0,0,scene.width,scene.height};
        // Distinct instances can share the pre-boundary working-space result.
        // Prefix keys have a nonnegative stage count below this sentinel.
        detail::DemandKey shared{clip.source_id,SIZE_MAX,tick,scene.width,scene.height,
                                  profile.depth,profile.space,0,0,scene.width,scene.height};
        auto render=[&]{ return group(scene,tick,clip.source_id,"",depth,visits,cache); };
        if(cache.isolated) {
            return *demand.pull(shared,full,full,pixels*sizeof(Pixel),
                                std::min<std::uint64_t>(options.parallel_bytes/4,64ULL<<20),render);
        }
        auto out=render();
        const auto bytes=pixels*4*PackedChannels::stride(profile.depth);
        if (scene.working.empty() || cache.used+bytes>128ULL*1024*1024 ||
            live+cache.used+bytes>RendererLimits::max_working_buffer_bytes) return out;
        int references=0;
        for (const auto& track:scene.tracks)
            for (const auto& inst:track.clips)
                if (inst.kind==LayerKind::composition && inst.source_id==clip.source_id) ++references;
        if (references<2) return out;
        PackedChannels packed(profile.depth,pixels*4);
        std::size_t i=0;
        for (const auto& p:out.pixels) {
            packed.set(i++,p.a ? p.r/p.a : 0);
            packed.set(i++,p.a ? p.g/p.a : 0);
            packed.set(i++,p.a ? p.b/p.a : 0);
            packed.set(i++,p.a);
        }
        cache.frames.emplace(std::move(key),std::move(packed));
        cache.used+=bytes;
        return out;
    }

    Surface group(const Scene& scene, Time time, const std::string& owner,
                  const std::string& folder, int depth, int& visits,FrameCache& cache) {
        cache.reserve_work((depth+5ULL)*sizeof(Pixel)*scene.width*scene.height);
        if (depth > 48 || ++visits > 4096 || (depth + 5ULL) * sizeof(Pixel) * scene.width * scene.height >
            RendererLimits::max_working_buffer_bytes)
            throw RenderError(RenderErrorCode::invalid_scene,"Layer graph exceeds the rendering budget");
        Surface output(scene.width,scene.height);
        std::optional<Surface> local;
        check_current(scene);
        auto& pool=cache.isolated?*cache.isolated:graphs;
        detail::pull_scene(pool,scene,time,owner,folder,[&](detail::MltTrack& node,bool children) {
            auto* it=node.track;
            // Setup runs before MLT asks for a single track. Queue both sides
            // of dissolves and independent layers; draw still folds in order.
            if(!cache.isolated) for(const auto& layer:node.layers) {
                for(const auto* c:{layer.outgoing,layer.incoming}) if(c) {
                    const auto count=std::count_if(c->effects.begin(),c->effects.end(),
                        [](const auto& fx){return fx.service!="reamier.time_remap";});
                    prefetch(scene,*c,time,std::size_t(count),depth);
                }
            }
            node.begin=[&,children,it] {
                if (children) local=group(scene,time,owner,it->id,depth+1,visits,cache);
            };
            const auto image = [&](const Clip& clip) {
                check_current(scene);
                auto stages=evaluated(scene,clip.effects,time);
                const auto cut=parallel_prefix(stages,[&](const auto& fx){return independent(scene,fx);});
                const auto key=key_for(scene,clip,time,cut,{0,0,scene.width,scene.height});
                auto async=cache.isolated?nullptr:demand.consume(key);
                auto surface=async?*async:compute_prefix(scene,clip,time,stages,depth,visits,cache);
                if(async && cut<stages.size()) {
                    stages.erase(stages.begin(),stages.begin()+cut);
                    apply_effects(scene,time,surface,stages,false,scene.profile(clip.owner),&clip);
                }
                opacity(surface,clip_opacity_at(clip,time));
                return surface;
            };
            const auto flush = [&,it]() {
                if (!local) return;
                apply_effects(scene,time,*local,evaluated(scene,it->effects,time),false,scene.profile(owner));
                opacity(*local,it->opacity);
                composite(output,*local);
                local.reset();
            };
            node.draw=[&,image,flush](const Layer& layer) {
                const auto* first = layer.outgoing ? layer.outgoing : layer.incoming;
                if (first->kind == LayerKind::adjustment) {
                    flush();
                    adjust(scene,output,*first,time);
                    return;
                }
                auto foreground = image(*first);
                apply_effects(scene,time,foreground,inherited(scene,*first,time));
                if (layer.outgoing && layer.incoming && layer.dissolve) {
                    auto incoming = image(*layer.incoming);
                    apply_effects(scene,time,incoming,inherited(scene,*layer.incoming,time));
                    const float progress = static_cast<float>(layer.dissolve->progress(time));
#if LIBMLT_VERSION_MINOR >= 42
                    if (scene.working.empty()) dissolve(foreground,incoming,scene,time,progress);
                    else
#endif
                    detail::transition(foreground,incoming,progress,[](Surface& a,Surface& b,float amount) {
                        for (std::size_t i=0; i<a.pixels.size(); ++i)
                            a.pixels[i]=mix(a.pixels[i],b.pixels[i],amount);
                    });
                }
                if (!local) local.emplace(std::move(foreground));
                else composite(*local,foreground);
            };
            node.finish=flush;
        });
        if (folder.empty() && !scene.working.empty())
            transfer(output,scene,scene.profile(owner).space,scene.profile(owner));
        return output;
    }

    // MLT owns the image request. The returned storage belongs to the
    // request until the MLT frame is released, then moves into the host.
    struct OutputRequest {
        Impl& renderer;
        const Scene& scene;
        Time time;
        std::size_t pixels;
        Frame output;
        std::exception_ptr failure;
        Time following{};
        Frame* next=nullptr;

        static int image(mlt_frame frame, uint8_t** bytes, mlt_image_format* format,
                         int* width, int* height, int) noexcept {
            auto* request=static_cast<OutputRequest*>(mlt_frame_pop_service(frame));
            if (!request) return 1;
            try {
                request->output=request->renderer.compose_frame(request->scene,request->time,request->pixels,{},request->following,request->next);
                auto& result=request->output;
                *format=mlt_image_rgba;
                *width=result.width;
                *height=result.height;
                *bytes=result.rgba.data();
                mlt_frame_set_image(frame,*bytes,static_cast<int>(result.rgba.size()),nullptr);
                return 0;
            } catch (...) {
                request->failure=std::current_exception();
                return 1;
            }
        }
    };

    Frame render(const Scene& scene, Time time,Time following={},Frame* next=nullptr) {
        std::lock_guard<std::mutex> guard(frame_mutex);
        const bool use_gpu=options.backend!=RenderBackend::cpu && !gpu_disabled;
        if(!canvas_fits(scene.width,scene.height,use_gpu))
            throw RenderError(RenderErrorCode::invalid_scene,"Unsupported render size");
        const auto canvas_pixels=std::size_t(scene.width)*scene.height;
        try { validate_scene(scene); }
        catch (const std::exception& error) { throw RenderError(RenderErrorCode::invalid_scene, error.what()); }
        Generation frame(*this,scene);
        if(scene.capture) {
            std::vector<float> pixels;
            auto result=compose_frame(scene,time,canvas_pixels,{},{},nullptr,&pixels);
            check_current(scene);
            scene.capture(std::move(pixels));
            return result;
        }
        OutputRequest request{*this,scene,time,canvas_pixels,{},{},following,next};
        FrameGuard output_frame;
        output_frame.frame=mlt_frame_init(nullptr);
        if (!output_frame.frame) throw std::bad_alloc();
        mlt_frame_push_service(output_frame.frame,&request);
        mlt_frame_push_get_image(output_frame.frame,OutputRequest::image);
        auto format=mlt_image_rgba;
        int width=scene.width, height=scene.height;
        uint8_t* bytes=nullptr;
        const auto error=mlt_frame_get_image(output_frame.frame,&bytes,&format,&width,&height,0);
        if (request.failure) std::rethrow_exception(request.failure);
        if (error || !bytes || format!=mlt_image_rgba || width!=scene.width || height!=scene.height ||
            bytes!=request.output.rgba.data() || request.output.rgba.size()!=canvas_pixels*4)
            throw RenderError(RenderErrorCode::invalid_scene,"Invalid MLT composition output");
        return std::move(request.output);
    }

    bool present(const Scene& scene,Time time,const PreviewSink& sink) {
        if (!sink || options.backend==RenderBackend::cpu) return false;
        std::lock_guard<std::mutex> guard(frame_mutex);
        const auto size=checked_canvas_pixels(scene.width,scene.height);
        validate_scene(scene);
        Generation frame(*this,scene);
        bool delivered=false;
        compose_frame(scene,time,size,[&](VulkanPreview texture,int w,int h) {
            sink(texture,w,h);
            delivered=true;
        });
        return delivered;
    }

    Frame compose_frame(const Scene& scene, Time time, std::size_t canvas_pixels,const PreviewSink& sink={},Time following={},Frame* next=nullptr,std::vector<float>* capture=nullptr) {
        const bool exr=std::any_of(scene.media.begin(),scene.media.end(),[](const auto& a){
            return direct_exr(true,a.state==MediaState::ready,a.is_still_image,!a.exr_path.empty());
        });
        const auto route=gpu_route(!scene.working.empty(),exr,scene.placebo_finish,false,false);
        if (route!=cpu_path && options.backend!=RenderBackend::cpu && !gpu_disabled) {
#if defined(REAMIER_BUILD_GPU)
            try {
                if (!gpu) {
                    ++diagnostic.gpu_attempts;
                    std::lock_guard<std::mutex> factory(mlt_mutex);
                    gpu = std::make_unique<detail::GpuCompositor>(
                        options.backend == RenderBackend::gpu && options.allow_software_vulkan,options.software_only,options.tile_rows,options.buffer_limit,options.viewer_surface);
                    const auto& info = gpu->info();
                    diagnostic.vk_vendor = info.vendor; diagnostic.vk_renderer = info.renderer;
                    diagnostic.vk_version = info.version; diagnostic.software_vulkan = info.software;
                    diagnostic.gpu_available = info.available;
                    if (!info.available) throw detail::GpuError(info.error);
                }
                // No factory lock is held while the GPU worker runs.
                auto bridge=[&](std::vector<float>& data,Time at,const Effect* fx,int src,Working dst,const Clip* input) {
                    Surface temp(scene.width,scene.height);
                    for (std::size_t i=0;i<temp.pixels.size();++i)
                        temp.pixels[i]={data[4*i],data[4*i+1],data[4*i+2],data[4*i+3]};
                    if(fx && fx->service=="reamier.feedback") {
                        feedback(temp,scene,at,*fx,input,true);
                    } else if (fx) {
                        if (gpu_route(!scene.working.empty(),false,false,true,dst.depth>1)==incompatible_fx)
                            throw RenderError(RenderErrorCode::unsupported_effect,"OpenFX requires an explicit 8-bit composition");
                        native<uint8_t>(temp,scene,at,*fx,fx->service,mlt_image_rgba,1,1,false,input);
                    } else transfer(temp,scene,src,dst,display_view);
                    for (std::size_t i=0;i<temp.pixels.size();++i) {
                        const auto& p=temp.pixels[i];
                        data[4*i]=p.r; data[4*i+1]=p.g; data[4*i+2]=p.b; data[4*i+3]=p.a;
                    }
                };
#ifdef REAMIER_EXR
                // The immutable scene owns the asset for this synchronous request.
                const MediaAsset* still=nullptr;
                std::shared_ptr<const DecodedFrame> stillSample;
#endif
                auto frame = gpu->render(scene,time,[&](const Clip& clip,Time at){
#ifdef REAMIER_EXR
                    const auto& asset=find_media(scene,clip.source_id);
                    if(direct_exr(!scene.working.empty(),asset.state==MediaState::ready,asset.is_still_image,!asset.exr_path.empty())) {
                        if(still==&asset) return stillSample;
                        stillSample.reset();
                        auto pixels=exr_pixels(asset);
                        DecodedFrame frame{asset.width,asset.height,{},{}};
                        frame.linear_premultiplied.resize(pixels.size()*4);
                        std::memcpy(frame.linear_premultiplied.data(),pixels.data(),pixels.size()*sizeof(Pixel));
                        frame.sample_token=std::make_shared<const int>(0);
                        still=&asset;
                        stillSample=std::make_shared<const DecodedFrame>(std::move(frame));
                        return stillSample;
                    }
#endif
                    return decode_clip(scene,clip,at);
                },bridge,sink,following,next,{worker_count,decode_limit,capture});
                diagnostic.gpu_decode_jobs=gpu->info().decode_jobs;
                diagnostic.gpu_timeline=gpu->info().timeline;
                diagnostic.gpu_shared_device=gpu->info().shared;
                diagnostic.hardware_accelerated = gpu->info().hardware;
                diagnostic.gpu_node_hits=gpu->info().node_hits;
                diagnostic.gpu_uploads=gpu->info().uploads;
                diagnostic.gpu_peak_bytes=gpu->info().peak_bytes;
                diagnostic.gpu_spills=gpu->info().spills;
                diagnostic.gpu_retries=gpu->info().retries;
                diagnostic.gpu_views=gpu->info().views;
                diagnostic.gpu_tiles=gpu->info().tiles;
                diagnostic.gpu_dispatches=gpu->info().dispatches;
                diagnostic.gpu_submissions=gpu->info().submissions;
                diagnostic.gpu_storage_mask=gpu->info().storage_mask;
                diagnostic.active_backend = diagnostic.hardware_accelerated ? "vulkan-hardware" : "vulkan-software";
                if (sink) ++diagnostic.direct_presentations;
                else ++diagnostic.gpu_frames;
                return frame;
            } catch (const detail::GpuError& error) { disable_gpu(error.what()); }
              catch (const std::bad_alloc&) { disable_gpu("Vulkan allocation failed"); }
              catch (const std::system_error& error) { disable_gpu(std::string("Vulkan worker failed: ") + error.what()); }
#else
            disable_gpu("Vulkan compositor was disabled at build time");
#endif
        }
        if (sink) return {};
        checked_canvas_pixels(scene.width,scene.height);
        // CPU fallback always resolves and renders this same immutable scene
        // at this same exact time. A previous frame is never substituted.
        int visits = 0;
        graphs.begin_frame(scene);
        FrameCache cache;
        auto output = group(scene,time,scene.bake_owner,"",0,visits,cache);
        if(capture) {
            capture->resize(canvas_pixels*4);
            std::memcpy(capture->data(),output.pixels.data(),capture->size()*sizeof(float));
            diagnostic.active_backend="cpu";
            diagnostic.hardware_accelerated=false;
            ++diagnostic.cpu_frames;
            return Frame{scene.width,scene.height,{}};
        }
        if (!scene.working.empty()) transfer(output,scene,scene.profile(scene.bake_owner).space,{1,1});
        if (scene.placebo_finish) {
            if (options.backend==RenderBackend::cpu)
                throw std::invalid_argument("Disable the placebo finish or enable GPU rendering");
            Effect finish;
            finish.id="output:placebo";
            native<uint8_t>(output,scene,time,finish,"placebo.render",mlt_image_rgba);
        }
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
        diagnostic.gpu_timeline = diagnostic.gpu_shared_device = false;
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
std::vector<std::string> Renderer::openfx_filters() const {
    std::lock_guard<std::mutex> guard(mlt_mutex);
    std::vector<std::string> result;
    auto services=mlt_repository_filters(mlt_factory_repository());
    for (int i=0;services && i<mlt_properties_count(services);++i) {
        const char* name=mlt_properties_get_name(services,i);
        if (name && std::string(name).rfind("openfx.",0)==0) result.emplace_back(name);
    }
    std::sort(result.begin(),result.end());
    return result;
}
bool Renderer::present(const Scene& scene,Time time,const PreviewSink& sink) {
    return impl_->present(scene,time,sink);
}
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
Frame Renderer::render_pair(const Scene& scene,Time time,Time following,Frame& next){
    next={};
    return impl_->render(scene,time,following,&next);
}
Frame Renderer::render_frame(const Scene& scene, std::int64_t index) {
    try { return render(scene, frame_time(index, scene.frame_rate)); }
    catch (const RenderError&) { throw; }
    catch (const std::exception& error) { throw RenderError(RenderErrorCode::invalid_scene, error.what()); }
}
void Renderer::clear_cache() {
    std::lock_guard<std::mutex> guard(impl_->frame_mutex);
    impl_->checkpoint.reset();
    impl_->filters.clear();
    impl_->graphs.entries.clear();
    impl_->decoders.clear();
    impl_->cached_source_pixels = 0;
}
DecoderCacheStats Renderer::decoder_cache_stats() const {
    std::lock_guard<std::mutex> guard(impl_->frame_mutex);
    return {impl_->decoders.size(), impl_->cached_source_pixels,
            impl_->opened_decoders, impl_->evicted_decoders};
}
RendererDiagnostics Renderer::diagnostics() const {
    std::lock_guard<std::mutex> guard(impl_->frame_mutex);
    auto result=impl_->diagnostic; result.cpu_tractor_builds=impl_->graphs.builds; return result;
}

} // namespace reamier

