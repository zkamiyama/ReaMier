// SPDX-License-Identifier: GPL-3.0-or-later

#include "reamier/renderer.hpp"
#include "reamier/static_preview.hpp"
#include "viewer_ram_policy.hpp"
#include "reamier/viewer_perf.hpp"

#include "reamier/original_media.hpp"
#include "original_playback.hpp"
#include "kernel_plan.hpp"
#include "vector_art.hpp"
#include "time_graph.hpp"
#include "slang_cpu.hpp"
#include "cpu_raw.hpp"
#include "backend_retry.hpp"
#include "private_mlt.hpp"
#include "cpu_rows.hpp"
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
#include <exception>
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

using detail::Pixel;
using detail::cpu_dispatch;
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
    auto convert=[&](int from,int to,int depth) {
        auto k=detail::canvas(surface.width,surface.height,depth);
        k.operation=8; k.in_space=from; k.out_space=to; k.depth_code=depth;
        cpu_dispatch(k,surface.pixels,surface.pixels);
    };
#ifdef REAMIER_OCIO
    if(view) {
        if(src!=4) convert(src,4,4);
        for(auto& p:surface.pixels) {
            if(p.w<=0) { p={}; continue; }
            float rgb[]{p.x/p.w,p.y/p.w,p.z/p.w};
            processor->applyRGB(rgb);
            p={rgb[0]*p.w,rgb[1]*p.w,rgb[2]*p.w,p.w};
        }
        src=1;
    }
#endif
    convert(mode==bypass_color ? dst.space : src,dst.space,dst.depth);
}

std::size_t checked_source_bytes(int width, int height) {
    if (width <= 0 || height <= 0 || width > RendererLimits::max_source_dimension
        || height > RendererLimits::max_source_dimension
        || static_cast<std::uint64_t>(width) * height > RendererLimits::max_source_pixels)
        throw RenderError(RenderErrorCode::invalid_scene, "Unsupported source frame dimensions");
    return static_cast<std::size_t>(width) * height * 4;
}

Surface fit_image(const DecodedFrame& straight,int width,int height,FitMode fit,detail::Region part={}) {
    if(!part.right) part={0,0,width,height};
    Surface result(part.right-part.x,part.bottom-part.y);
    auto k=detail::fit_kernel(width,height,straight.width,straight.height,fit,
                              part.x,part.y,result.width,result.height,false);
    cpu_dispatch(k,result.pixels,{},nullptr,nullptr,&straight.rgba);
    return result;
}

void opacity(Surface& surface,double amount) {
    detail::validate_opacity(amount);
    if(amount==1) return;
    auto k=detail::canvas(surface.width,surface.height);
    k.operation=1; k.amount=float(amount);
    cpu_dispatch(k,surface.pixels,surface.pixels);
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
    original::SourceStamp identity;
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

Affine transform_matrix(const Effect& e) {
    const auto angle = parameter(e,"rotation_degrees",0,-3600,3600)*3.14159265358979323846/180;
    const auto x = parameter(e,"translate_x",0,-16384,16384);
    const auto y = parameter(e,"translate_y",0,-16384,16384);
    const auto sx = parameter(e,"scale_x",1,.01,16);
    const auto sy = parameter(e,"scale_y",1,.01,16);
    const auto c = std::cos(angle), s = std::sin(angle);
    return {c/sx,s/sx,(-c*x-s*y)/sx,-s/sy,c/sy,(s*x-c*y)/sy};
}

Affine parent_matrix(const Scene& scene, const Clip& clip, Time time,const ParameterEvaluator& evaluator) {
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
            const auto e = evaluate_effect(fx,sample,evaluator?evaluator:scene.animation);
            result=compose(result,transform_matrix(e));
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
    std::shared_ptr<detail::RowRuntime> rows_=detail::row_runtime();
public:
    struct Native {
        std::string id, service;
        std::unique_ptr<mlt_profile_s,decltype(&mlt_profile_close)> profile{mlt_profile_init(nullptr),mlt_profile_close};
        using Filter=std::unique_ptr<mlt_filter_s,decltype(&mlt_filter_close)>;
        Filter convert{nullptr,mlt_filter_close}, filter{nullptr,mlt_filter_close};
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

    struct Image {
        using Channel=uint8_t;
        std::vector<Channel> data;
        FrameGuard guard;
        mlt_frame frame=nullptr;
        int w,h;
        uint8_t* bytes=nullptr;
        mlt_image_format format;
        Image(const Surface& surface,const Scene& scene,Time time,mlt_image_format fmt,mlt_service service)
            :data(surface.pixels.size()*4),w(scene.width),h(scene.height),format(fmt) {

            auto q=[](float f){return static_cast<Channel>(std::clamp(f,0.f,1.f)*std::numeric_limits<Channel>::max()+.5f);};
            auto dst=data.data();
            for (auto p:surface.pixels) {
                float inv=p.w>0 ? 1.f/p.w : 0.f;
                *dst++=q(p.x*inv); *dst++=q(p.y*inv); *dst++=q(p.z*inv); *dst++=q(p.w);
            }
            guard.frame=frame=mlt_frame_init(service);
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
        void read(Surface& surface) {
            constexpr float max_channel=std::numeric_limits<Channel>::max();
            auto requested=format;
            if (mlt_frame_get_image(frame,&bytes,&requested,&w,&h,1) || !bytes || requested!=format ||
                w!=surface.width || h!=surface.height || mlt_frame_is_test_card(frame))
                throw RenderError(RenderErrorCode::unsupported_effect,"MLT image processing failed");
            auto src=reinterpret_cast<const Channel*>(bytes);
            for (auto& p:surface.pixels) {
                const float a=src[3]/max_channel;
                p={src[0]/max_channel*a,src[1]/max_channel*a,src[2]/max_channel*a,a};
                src+=4;
            }
        }
    };
    std::mutex frame_mutex,decoder_mutex;
    std::atomic<bool> preview_reserved{false};
    void require_preview_slot() const {
        if(!preview_ownership::reusable(preview_reserved.load(std::memory_order_acquire)))
            throw RenderError(RenderErrorCode::media_not_ready,"Viewer output still leased to presentation");
    }
    unsigned worker_count=0;
    std::uint64_t parallel_limit=0,decode_limit=0;
    std::atomic<std::uint64_t> sample_hits{0};
    std::atomic<std::uint64_t> cpu_decode_frames{0};
    detail::DemandGraph<Surface> demand;
    detail::CpuRaw raw_cache;
    // One immutable, premultiplied FP32 accumulator, before the final
    // working-space conversion. Never feed display pixels into a RAW graph.
    struct Background {
        preview_ram::Lease charge;
        std::shared_ptr<const static_preview::Prefix> key;
        Surface image;
    };
    std::optional<Background> background;
    std::size_t background_tracks(const Scene& scene,Time time) const {
        const auto& key=scene.static_prefix;
        if(!key || !key->covers(time,scene.frame_rate))return 0;
        if(options.preview_quota && !options.preview_quota->limit(preview_ram::Tier::history))return 0;
        const auto bytes=std::uint64_t(scene.width)*scene.height*sizeof(Pixel);
        // Allow for the normal five surfaces, one more per nested folder
        // and this retained copy. Parallel leaf work has its own reservation.
        const auto cap=std::min(options.buffer_limit,RendererLimits::max_working_buffer_bytes);
        if(bytes>preview_ram::scratch_limit || bytes>scene.available_bytes ||
           (6+graphs.parents.size())*bytes>trim_bytes(cap,cap,parallel_limit))return 0;
        return key->tracks;
    }
    void remember_background(const Scene& scene,const Surface& image) {
        check_current(scene);
        preview_ram::Lease charge;
        if(options.preview_quota) {
            charge=preview_ram::Lease::take(options.preview_quota,preview_ram::Tier::scratch,
                                            image.pixels.size()*sizeof(Pixel));
            if(!charge)return;
        }
        try {
            background.emplace(Background{std::move(charge),scene.static_prefix,image});
        } catch(const std::bad_alloc&) {} // Optional copy. Complete the foreground as usual.
    }
    original::Pool original_sources;
    std::unique_ptr<original::Playback> playback;
    void plan_sources(const Scene& scene,Time time) {
        if(!options.viewer_surface)return;
        if(!playback && scene.playback_epoch) {
            const auto* configured=std::getenv("REAMIER_VIEWER_READ_AHEAD");
            if(configured && std::string_view(configured)=="0")return;
            try {
                playback=std::make_unique<original::Playback>(
                    [this](const MediaAsset& a,Time t,original::Cancel cancel){
                        return original_sources.sample(a,t,std::move(cancel),true);
                    },options.preview_quota,options.preview_bytes);
            } catch(const std::bad_alloc&) {return;}
        }
        if(playback)playback->plan(scene,time);
    }
    struct Generation {
        Impl& impl;
        std::uint64_t groups;
        int failures=std::uncaught_exceptions();
        explicit Generation(Impl& owner,const Scene& scene,Time time,bool replay=false)
            :impl(owner),groups(owner.raw_cache.hits[detail::CpuRaw::group]) {
            if(impl.background && impl.background->key!=scene.static_prefix)impl.background.reset();
            check_current(scene);
            const auto surface=std::uint64_t(scene.width)*scene.height*sizeof(Pixel);
            const auto headroom=trim_bytes(impl.options.parallel_bytes,RendererLimits::max_working_buffer_bytes,5*surface);
            impl.worker_count=std::min({impl.options.workers,16u,std::max(1u,std::thread::hardware_concurrency())});
            impl.parallel_limit=std::min(headroom,scene.available_bytes);
            impl.raw_cache.begin(scene,impl.options,impl.parallel_limit);
            // If the GPU path runs, its input queue shares the RAM allowance
            // with temporal effects which may reenter CPU prefix evaluation.
            impl.decode_limit=(impl.options.backend!=RenderBackend::cpu && !impl.gpu_disabled &&
                               (!scene.animation || !scene.automation_key.empty())) ? impl.parallel_limit/2 : 0;
            impl.demand.begin(impl.worker_count,impl.parallel_limit-impl.decode_limit);
            if(!replay)impl.plan_sources(scene,time);
        }
        ~Generation() {
            // frame_mutex prevents another request from seeing the copy
            // until the complete render (including capture) has succeeded.
            impl.demand.clear(); // Drain independent prefix writers before revocation.
            if(std::uncaught_exceptions()>failures) {
                impl.raw_cache.clear();
                impl.background.reset();
#if defined(REAMIER_BUILD_GPU)
                if(impl.gpu)impl.gpu->clear_static_prefix();
#endif
            }
            if(groups!=impl.raw_cache.hits[detail::CpuRaw::group])++impl.diagnostic.static_prefix_hits;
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
                            float inv=p.w>0?1.f/p.w:0.f;
                            *dst++=q(p.x*inv); *dst++=q(p.y*inv); *dst++=q(p.z*inv); *dst++=q(p.w);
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
    void native(Surface& surface,const Scene& scene,Time time,const Effect& fx,
                const std::string& name,mlt_image_format format,const Clip* input=nullptr) {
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
        TemporalInput temporal{this,&scene,input,&fx,{}};
        mltofx_request request{options.tile_rows,&temporal,TemporalInput::fetch};
        Image image(surface,scene,time,format,MLT_FILTER_SERVICE(filter));
        if (name.rfind("openfx.",0)==0)
            mlt_properties_set_data(MLT_FRAME_PROPERTIES(image.frame),"mlt.openfx.request.v2",&request,0,nullptr,nullptr);
        if (name=="placebo.render") mlt_properties_set_int(MLT_FRAME_PROPERTIES(image.frame),"reamier.depth",1);
        if (mlt_filter_process(entry.convert.get(),image.frame)!=image.frame ||
            mlt_filter_process(filter,image.frame)!=image.frame)
            throw RenderError(RenderErrorCode::unsupported_effect,"Cannot attach "+name);
        image.read(surface);
        if (temporal.failed)
            throw RenderError(RenderErrorCode::unsupported_effect,"Cannot resolve OpenFX source time");
    }
    void temporal(Surface& now,const Scene& scene,Time time,const Effect& fx,const Clip* input,
                  const VideoTrack* track=nullptr,const std::string& owner={}) {
        const auto node=detail::time_input(scene,fx,input,track,input?input->owner:owner);
        const detail::Region full{0,0,scene.width,scene.height};
        std::shared_ptr<const Surface> images[2];
        Surface tmp(now.width,now.height);
        std::optional<Surface> state;
        detail::run_time(scene,time,node,fx,[&](Time at,int index) {
            check_current(scene);
            if(node.clip && !node.clip->range.contains(at)) {
                images[index]=std::make_shared<Surface>(scene.width,scene.height);
                return;
            }
            if(node.take()) {
                images[index]=pull(scene,*node.clip,at,node.cut,full,node.clip!=input);
                return;
            }
            auto w=scene.profile(node.owner);
            const auto bytes=now.pixels.size()*sizeof(Pixel);
            const auto name=std::to_string(node.owner.size())+":"+node.owner+node.track->id;
            detail::DemandKey key{name,node.cut,at,scene.width,scene.height,w.depth,w.space,
                                  -1,node.clip?int(node.clip-node.track->clips.data())+1:0,scene.width,scene.height};
            images[index]=demand.pull(key,full,full,bytes,options.buffer_limit/4,[&] {
                FrameCache cache;
                cache.isolated=std::make_unique<detail::GraphPool>();
                cache.isolated->begin_frame(scene);
                int visits=0;
                return group(scene,at,node.owner,node.track->folder,0,visits,cache,&node);
            });
        },[&](const detail::Constants& k,bool) {
            const auto& aux=images[1]?*images[1]:state?*state:now;
            cpu_dispatch(k,tmp.pixels,now.pixels,&images[0]->pixels,&aux.pixels);
            if(!state) state.emplace(now.width,now.height);
            tmp.pixels.swap(state->pixels);
        });
        if(state) now.pixels.swap(state->pixels);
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
        const bool verified_original_identity=original::allows_persistent_feedback(scene);
        const bool resume=save && checkpoint && checkpoint->snapshot.lock()==scene.snapshot &&
            resume_at(checkpoint->key==key,checkpoint->index,n);
        detail::CheckpointFiles files(options);
        std::int64_t prev=resume?checkpoint->index:-1;
        std::optional<Surface> saved;
        if(resume) saved=checkpoint->image;
        if(verified_original_identity && !key.empty() && files.enabled(bytes) && prev<n-1) {
            Surface disk(scene.width,scene.height);
            const auto index=[&]{
                perf::Scope disk_io(perf::Stage::checkpoint_io);
                return files.read(key,n,disk.pixels.data(),bytes);
            }();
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
            auto k=detail::canvas(state.width,state.height);
            k.operation=4; k.amount=keep;
            cpu_dispatch(k,state.pixels,pixels,&state.pixels);
            // A cold seek always reconstructs earlier samples on the CPU.
            // GPU rounding in the current sample must never enter that history.
            if(!canonical_state(gpu_sample,j==n)) continue;
            bool latest=j==n || (gpu_sample && j==n-1);
            if(save && latest) checkpoint=Checkpoint{scene.snapshot,key,j,state};
            if(verified_original_identity && !key.empty() && (latest || j%24==0) && files.enabled(bytes)) {
                check_current(scene);
                perf::Scope disk_io(perf::Stage::checkpoint_io);
                if(files.write(key,j,state.pixels.data(),bytes)) ++diagnostic.checkpoint_writes;
            }
        }
        now=std::move(state);
    }
    void apply_effects(const Scene& scene,Time time,Surface& surface,
                       const std::vector<Effect>& effects,Working profile={},const Clip* input=nullptr,
                       double alpha=1,Surface* background=nullptr,const VideoTrack* track=nullptr,const std::string& owner={},
                       const std::vector<detail::DirtyRows>* dirty=nullptr,Merge merge=Merge::over) {
        detail::plan_effects(effects,alpha,background!=nullptr,[&](detail::Constants k) {
            k.managed=!scene.working.empty();
            if(k.operation==point_dispatch || k.operation==spatial_dispatch) k.in_space=k.managed?profile.space:1;
            k.formats[3]=k.managed && profile.depth ? profile.depth : 4;
            if(k.operation==spatial_dispatch)
                k.formats[3]=detail::blur_pass_depth(detail::SpatialAxis(k.bounds[2]),k.formats[3]);
            k.canvas[0]=float(surface.width); k.canvas[1]=float(surface.height);
            k.bounds[1]=surface.height;
            detail::spatial_clock(k,time.to_double(),scene.frame_rate.to_double());
            if(k.operation==6 || (k.operation&detail::terminal_over)) {
                k.operation=merge_dispatch(k.operation,merge);
                cpu_dispatch(k,background->pixels,surface.pixels,&background->pixels,nullptr,nullptr,nullptr,nullptr,dirty);
            } else if((k.operation&15)==3 || k.operation==spatial_dispatch) {
                Surface transformed(surface.width,surface.height);
                const auto* map=&surface.pixels;
                std::optional<Surface> raw,gradient;
                auto loadMap=[&](int track,std::optional<Surface>& raw) {
                    const auto* c=detail::map_clip(scene,track,time);
                    if(!c) throw RenderError(RenderErrorCode::invalid_scene,"Missing active map media or solid");
                    if(c->kind==LayerKind::media) raw=clip_image(scene,*c,time);
                    else {
                        raw.emplace(scene.width,scene.height);
                        auto solid=detail::solid_kernel(scene.width,scene.height,c->rgb,k.managed,scene.profile(c->owner));
                        cpu_dispatch(solid,raw->pixels,{});
                    }
                    if(k.managed && scene.profile(c->owner).space!=profile.space)
                        transfer(*raw,scene,scene.profile(c->owner).space,profile);
                };
                if(int track=detail::map_track(k)) {
                    loadMap(track,raw);
                    map=&raw->pixels;
                }
                if(int index=detail::gradient_track(k)) {
                    loadMap(index,gradient);
                    detail::bind_gradient(k);
                }
                cpu_dispatch(k,transformed.pixels,surface.pixels,map,gradient?&gradient->pixels:nullptr,
                             nullptr,nullptr,nullptr,dirty,&scene);
                surface=std::move(transformed);
            } else cpu_dispatch(k,surface.pixels,surface.pixels);
        },[&](const Effect& effect) {
            if(auto spec=point_effect(effect.service);spec && detail::temporal_effect(spec->id)) {
                temporal(surface,scene,time,effect,input,track,owner);
            } else if(effect.service=="reamier.feedback") {
                feedback(surface,scene,time,effect,input);
            } else if(effect.service.rfind("openfx.",0)==0) {
                if(gpu_route(!scene.working.empty(),false,false,true,profile.depth>1)==incompatible_fx)
                    throw RenderError(RenderErrorCode::unsupported_effect,"OpenFX requires an explicit 8-bit composition");
                native(surface,scene,time,effect,effect.service,mlt_image_rgba,input);
            } else throw RenderError(RenderErrorCode::unsupported_effect,
                                     "Unsupported enabled effect: "+effect.service);
        });
    }

    detail::GraphPool graphs;
    explicit Impl(std::string repository, RendererOptions selected) : options(selected) {
        diagnostic.requested_backend = options.backend;
        std::lock_guard<std::mutex> guard(mlt_mutex);
        if (repository.empty()) repository=detail::private_repository;
        if (repository.empty()) {
            if (const char* configured = std::getenv("MLT_REPOSITORY")) repository = configured;
        }
        if (runtime_users && !repository.empty() && repository != runtime_repository)
            throw RenderError(RenderErrorCode::decode_failed, "MLT is already initialized with a different repository");
        if (!runtime_users) {
            if (!mlt_factory_init(repository.empty() ? nullptr : repository.c_str()))
                throw RenderError(RenderErrorCode::decode_failed, "MLT factory initialization failed");
            if(!detail::private_data.empty()) {
                mlt_environment_set("MLT_DATA",detail::private_data.c_str());
                mlt_environment_set("MLT_PRESETS_PATH",(detail::private_data+"/presets").c_str());
            }
            runtime_repository = repository;
        }
        ++runtime_users;
    }

    ~Impl() {
        playback.reset(); // Stop libav work before taking the MLT lifetime lock.
#if defined(REAMIER_BUILD_GPU)
        // Our runtime_users reference keeps MLT alive. Drain the Vulkan
        // compiler and persist its cache without blocking other factories.
        gpu.reset();
#endif
        std::lock_guard<std::mutex> guard(mlt_mutex);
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
        // A fade or off-grid request may warm this decoder before a static
        // group exists. Size and mtime alone do not identify a replacement.
        const bool prepared=asset.verified_mtime && asset.id.rfind("prepared:",0)==0;
        const auto identity=prepared?original::file_identity(asset.path):original::SourceStamp{};
        // Lock order is cache -> producer. Eviction waits for the producer
        // before unlinking it. A lease never reacquires the cache.
        std::unique_lock<std::mutex> cache_lock(decoder_mutex);
        auto found = std::find_if(decoders.begin(), decoders.end(), [&](const auto& value) {
            return value->asset_id == asset.id;
        });
        if (found != decoders.end() && ((*found)->signature != signature ||
            static_preview::reopen(prepared,bool(identity),(*found)->identity==identity))) {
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
            decoder->identity = identity;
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
                perf::Scope producer_open(perf::Stage::source_open_mlt);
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
        {
            perf::Scope seek(perf::Stage::source_seek_api);
            if (mlt_producer_seek(input,position))
                throw RenderError(RenderErrorCode::decode_failed, "MLT seek failed");
        }
        FrameGuard frame;
        auto format = mlt_image_rgba;
        int width = asset.width, height = asset.height;
        std::uint8_t* pixels = nullptr;
        // MLT's pull includes any lazy demux, seek, decode and conversion.
        {
            perf::Scope pull(perf::Stage::source_pull_mlt);
            if (mlt_service_get_frame(mlt_producer_service(input), &frame.frame, 0) || !frame.frame)
                throw RenderError(RenderErrorCode::decode_failed, "MLT did not return a frame");
            if (mlt_frame_get_image(frame.frame, &pixels, &format, &width, &height, 0)
                || !pixels || format != mlt_image_rgba || mlt_frame_is_test_card(frame.frame))
                throw RenderError(RenderErrorCode::decode_failed, "MLT image decoding failed");
        }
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
        {
            perf::Scope copy(perf::Stage::decoded_copy);
            result.rgba.assign(pixels, pixels + byte_count); // Owned before frame close.
        }
        result.sample_token=std::make_shared<const int>(0);
        stored->sample=std::make_shared<const DecodedFrame>(std::move(result));
        stored->last_index=frame_index;
        stored->last_mapped=mapped;
        cpu_decode_frames.fetch_add(1,std::memory_order_relaxed);
        return stored->sample;
    }

    std::shared_ptr<const DecodedFrame> decode_clip(const Scene& scene, const Clip& clip, Time time) {
        const auto& asset = find_media(scene, clip.source_id);
        if (asset.state != MediaState::ready)
            throw RenderError(RenderErrorCode::media_not_ready, "Media is not ready: " + asset.id);
        if(asset.direct_original) {
            try {
                const auto source=asset.is_still_image?Time(0):video_source_time(scene,clip,time);
                if(playback && scene.playback_epoch && !asset.is_still_image) {
                    auto ready=playback->take(scene,asset,source);
                    check_current(scene);
                    if(ready) return ready;
                }
                return original_sources.sample(asset,source,scene.cancelled);
            } catch(const RenderError& error) {
                if(error.code()==RenderErrorCode::cancelled) throw;
                throw SourceError(asset,error);
            }
        }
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
            auto k=detail::fit_kernel(scene.width,scene.height,width,height,clip.fit,
                                      0,0,scene.width,scene.height,true);
            cpu_dispatch(k,surface.pixels,data);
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

    static void composite(Surface& result, const Surface& foreground,Merge merge) {
        auto k=detail::canvas(result.width,result.height);
        k.operation=merge_dispatch(6,merge);
        cpu_dispatch(k,result.pixels,foreground.pixels,&result.pixels);
    }

    void adjust(const Scene& scene, Surface& output, const Clip& clip, Time time,const VideoTrack* track) {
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
        apply_effects(scene,time,filtered,effects,scene.profile(clip.owner),&clip,1,nullptr,track);
        std::optional<Surface> mask;
        if (!mask_fx.empty()) {
            mask.emplace(scene.width,scene.height);
            for (auto& pixel : mask->pixels) pixel.w = 1;
            apply_effects(scene,time,*mask,mask_fx);
        }
        auto k=detail::canvas(output.width,output.height);
        k.operation=mask?7:4; k.amount=weight;
        cpu_dispatch(k,output.pixels,output.pixels,&filtered.pixels,mask?&mask->pixels:nullptr);
    }

    struct FrameCache {
        using Key=std::tuple<std::string,Time,int,int>;
        std::map<Key,PackedChannels> frames;
        std::size_t used=0;
        std::size_t static_tracks=0;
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
    static bool independent(const Scene&,const Effect& fx) {
        if(!fx.enabled) return true;
        if(fx.service=="reamier.parent" || fx.service=="reamier.transform" ||
           fx.service=="reamier.time_remap") return true;
        const auto* spec=point_effect(fx.service);
        return fx.service=="reamier.brightness" || fx.service=="reamier.opacity" ||
               (spec && !detail::temporal_effect(spec->id));
    }
    bool prefetch(const Scene& scene,const Clip& clip,Time at,std::size_t count,int depth,
                  bool temporal=false,bool allow_stage=true) {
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
        auto* request_trace=perf::current;
        const bool accepted=demand.prefetch(key,cost,job_priority(scene.speculative,scene.preview_history),
            [this,&scene,&clip,key,at,stages=std::move(stages),full,depth,request_trace,allow_stage] {
                perf::Binding bind(request_trace);
                check_current(scene);
                return demand.pull(key,full,full,0,0,[&] {
                    FrameCache cache;
                    if(clip.kind==LayerKind::composition) {
                        cache.isolated=std::make_unique<detail::GraphPool>();
                        cache.isolated->begin_frame(scene);
                    }
                    int visits=0;
                    return compute_prefix(scene,clip,at,stages,depth,visits,cache,allow_stage);
                },clip.kind!=LayerKind::composition);
            });
        if(accepted && temporal) ++diagnostic.feedback_jobs;
        return accepted;
    }
    std::shared_ptr<const Surface> pull(const Scene& scene,const Clip& clip,Time at,
                                        std::size_t count,detail::Region roi,bool sibling=false) {
        auto profile=scene.profile(clip.owner);
        detail::Region actual{0,0,scene.width,scene.height};
        bool local=false;
        if (!count && clip.kind==LayerKind::media &&
            !(raw_cache.enabled() && roi.x==0 && roi.y==0 && roi.right==scene.width &&
              roi.bottom==scene.height && raw::clip(scene,clip,at,0))) {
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
        if(!demand_edge(false,count<stages.size() || (sibling && count==stages.size()),false)) throw std::runtime_error("Invalid upstream stage");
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
                           int depth,int& visits,FrameCache& cache,bool allow_stage=true,
                           const std::vector<detail::DirtyRows>* dirty=nullptr) {
        if(clip.kind==LayerKind::graphics) {
            const auto check=[&]{check_current(scene);};
            auto art=detail::art::prepare(stages,scene.width,scene.height,check);
            if(art.used) {
                Surface surface(scene.width,scene.height);
                detail::art::paint(art,scene.width,0,scene.height,surface.pixels.data(),check);
                if(art.used<stages.size()) {
                    std::vector<Effect> tail(stages.begin()+art.used,stages.end());
                    apply_effects(scene,time,surface,tail,scene.profile(clip.owner),&clip,1,nullptr,nullptr,{},dirty);
                }
                return surface;
            }
        }
        auto cut=raw_cache.enabled()?raw::clip(scene,clip,time,stages.size()):raw::Node{};
        // A heavy prefix still has value when a transform downstream is edited.
        // Plain leaves covered by a group don't need a second allocation.
        if(!allow_stage && (!cut.cut || cut.cut==stages.size()))cut={};
        const auto resume=[&](Surface& surface) {
            if(cut.cut<stages.size()) {
                std::vector<Effect> tail(stages.begin()+cut.cut,stages.end());
                apply_effects(scene,time,surface,tail,scene.profile(clip.owner),&clip,1,nullptr,nullptr,{},dirty);
            }
        };
        if(cut) {
            std::optional<Surface> saved;
            if(raw_cache.visit(cut,detail::CpuRaw::stage,scene.width,scene.height,[&](const detail::Pixels& pixels) {
                saved.emplace(scene.width,scene.height);
                std::memcpy(saved->pixels.data(),pixels.data(),pixels.size()*sizeof(Pixel));
            })) {
                resume(*saved);
                return std::move(*saved);
            }
        }
                auto generate = [&]() {
                    if(clip.kind==LayerKind::media) return clip_image(scene,clip,time);
                    if (clip.kind == LayerKind::composition) {
                        auto offset = video_source_time(scene, clip, time);
                        if(scene.float_baked) {
                            int w=0,h=0;
                            auto p=scene.float_baked(clip,offset,w,h);
                            if(w>0 && h>0 && p.size()==std::size_t(w)*h*4) {
                                Surface image(scene.width,scene.height);
                                auto k=detail::fit_kernel(scene.width,scene.height,w,h,FitMode::stretch,
                                                          0,0,scene.width,scene.height,true);
                                k.formats[0]=0;
                                cpu_dispatch(k,image.pixels,{},nullptr,nullptr,nullptr,nullptr,&p);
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
                    if(clip.kind==LayerKind::graphics) {
                        std::fill(fill.pixels.begin(),fill.pixels.end(),Pixel{0,0,0,0});
                        return fill;
                    }
                    auto k=detail::solid_kernel(scene.width,scene.height,clip.rgb,
                                                 !scene.working.empty(),scene.profile(clip.owner));
                    cpu_dispatch(k,fill.pixels,{});
                    return fill;
                };
        auto surface=generate();
        if(cut && cut.cut<stages.size()) {
            // The certifier only cuts at standalone passes or a real
            // temporal boundary. Never insert rounding into a fused chain.
            if(cut.cut) {
                std::vector<Effect> prefix(stages.begin(),stages.begin()+cut.cut);
                apply_effects(scene,time,surface,prefix,scene.profile(clip.owner),&clip);
            }
            raw_cache.save(cut,detail::CpuRaw::stage,scene.width,scene.height,surface.pixels.data());
            resume(surface);
        } else {
            apply_effects(scene,time,surface,stages,scene.profile(clip.owner),&clip,1,nullptr,nullptr,{},dirty);
            if(cut && !dirty)raw_cache.save(cut,detail::CpuRaw::stage,scene.width,scene.height,surface.pixels.data());
        }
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
            packed.set(i++,p.w ? p.x/p.w : 0);
            packed.set(i++,p.w ? p.y/p.w : 0);
            packed.set(i++,p.w ? p.z/p.w : 0);
            packed.set(i++,p.w);
        }
        cache.frames.emplace(std::move(key),std::move(packed));
        cache.used+=bytes;
        return out;
    }

    Surface group(const Scene& scene, Time time, const std::string& owner,
                  const std::string& folder, int depth, int& visits,FrameCache& cache,const detail::TimeInput* stop=nullptr) {
        cache.reserve_work((depth+5ULL)*sizeof(Pixel)*scene.width*scene.height);
        if (depth > 48 || ++visits > 4096 || (depth + 5ULL) * sizeof(Pixel) * scene.width * scene.height >
            RendererLimits::max_working_buffer_bytes)
            throw RenderError(RenderErrorCode::invalid_scene,"Layer graph exceeds the rendering budget");
        Surface output(scene.width,scene.height);
        detail::CpuStrips strips;
        if(!stop && !depth && owner==scene.bake_owner && folder.empty())
            strips.restore(raw_cache,scene,time,options.tile_rows,output.pixels.data());
        const auto* dirty=strips.ranges();
        if(dirty && dirty->empty()) {
            check_current(scene);
            if(!scene.working.empty())transfer(output,scene,scene.profile(owner).space,scene.profile(owner));
            return output;
        }
        const auto node_key=!stop && !dirty && raw_cache.enabled()?raw::group(scene,owner,folder,time):raw::Node{};
        const auto legacy=!dirty && !node_key && cache.static_tracks && static_preview::group_match(
            owner==scene.bake_owner,folder==scene.static_prefix->folder,!stop && !cache.isolated);
        const auto tracks=node_key?node_key.cut:legacy?cache.static_tracks:0;
        std::size_t skip=0;
        if(node_key && raw_cache.load(node_key,detail::CpuRaw::group,scene.width,scene.height,output.pixels.data()))
            skip=tracks;
        if(legacy && background) {
            output=background->image;skip=tracks;
            ++diagnostic.static_prefix_hits;
        }
        std::optional<Surface> local;
        Merge trackMerge=Merge::over;
        check_current(scene);
        auto& pool=cache.isolated?*cache.isolated:graphs;
        detail::pull_scene(pool,scene,time,owner,folder,[&](detail::MltTrack& node,bool children) {
            auto* it=node.track;
            if(stop && !stop->includes(scene,it)) {
                node.layers.clear(); node.begin=[]{}; node.finish=[]{}; return;
            }
            const bool target=stop && stop->track==it;
            // Setup runs before MLT asks for a single track. Queue both sides
            // of dissolves and independent layers; draw still folds in order.
            // Don't duplicate every leaf of an already retained accumulator.
            const bool allow_stage=node.ordinal>=tracks;
            if(!cache.isolated && !dirty) for(const auto& layer:node.layers) {
                for(const auto* c:{layer.outgoing,layer.incoming}) if(c) {
                    const auto count=std::count_if(c->effects.begin(),c->effects.end(),
                        [](const auto& fx){return fx.service!="reamier.time_remap";});
                    prefetch(scene,*c,time,std::size_t(count),depth,false,allow_stage);
                }
            }
            node.begin=[&,children,it] {
                if (children) local=group(scene,time,owner,it->id,depth+1,visits,cache);
            };
            const auto image = [&,allow_stage](const Clip& clip) {
                check_current(scene);
                auto stages=evaluated(scene,clip.effects,time);
                const auto cut=parallel_prefix(stages,[&](const auto& fx){return independent(scene,fx);});
                const auto key=key_for(scene,clip,time,cut,{0,0,scene.width,scene.height});
                auto async=cache.isolated?nullptr:demand.consume(key);
                auto surface=async?*async:compute_prefix(scene,clip,time,stages,depth,visits,cache,allow_stage,dirty);
                if(async && cut<stages.size()) {
                    stages.erase(stages.begin(),stages.begin()+cut);
                    apply_effects(scene,time,surface,stages,scene.profile(clip.owner),&clip);
                }
                opacity(surface,clip_opacity_at(clip,time));
                return surface;
            };
            const auto flush = [&,it,target]() {
                if (!local) {
                    const bool timeDependent=std::any_of(it->effects.begin(),it->effects.end(),[](const Effect& e) {
                        auto spec=point_effect(e.service);
                        return e.enabled && spec && detail::temporal_effect(spec->id);
                    });
                    if(!timeDependent) return;
                    local.emplace(scene.width,scene.height);
                }
                auto fx=evaluated(scene,it->effects,time);
                if(target && !stop->clip) {
                    stop->truncate(fx);
                    apply_effects(scene,time,*local,fx,scene.profile(owner),nullptr,1,nullptr,it,owner);
                    output=std::move(*local);
                } else apply_effects(scene,time,*local,fx,scene.profile(owner),nullptr,it->opacity,&output,it,owner,dirty,trackMerge);
                local.reset();
                trackMerge=Merge::over;
            };
            node.draw=[&,image,flush,it,target,&nodeRef=node](const Layer& layer) {
                const auto* first = layer.outgoing ? layer.outgoing : layer.incoming;
                if (first->kind == LayerKind::adjustment) {
                    flush();
                    if(target && stop->clip==first) {
                        auto fx=evaluated(scene,first->effects,time);
                        stop->truncate(fx);
                        if(first->mask_transform && !fx.empty() && fx.front().service=="reamier.transform") fx.erase(fx.begin());
                        apply_effects(scene,time,output,fx,scene.profile(owner),first,1,nullptr,it,owner);
                        nodeRef.cursor=nodeRef.layers.size();
                    } else adjust(scene,output,*first,time,it);
                    return;
                }
                auto foreground = image(*first);
                apply_effects(scene,time,foreground,inherited(scene,*first,time));
                if (layer.outgoing && layer.incoming && layer.dissolve) {
                    auto incoming = image(*layer.incoming);
                    apply_effects(scene,time,incoming,inherited(scene,*layer.incoming,time));
                    const float progress = static_cast<float>(layer.dissolve->progress(time));
                    detail::transition(foreground,incoming,progress,[](Surface& a,Surface& b,float amount) {
                        auto k=detail::canvas(a.width,a.height);
                        k.operation=4; k.amount=amount;
                        cpu_dispatch(k,a.pixels,a.pixels,&b.pixels);
                    });
                }
                // Keep track FX isolated. Defer its base layer's merge until
                // the track encounters its actual backdrop, including when
                // that backdrop is transparent. Higher layers see local RGBA.
                if (!local) {
                    local.emplace(std::move(foreground));
                    trackMerge=first->merge;
                } else composite(*local,foreground,first->merge);
            };
            if(target && stop->adjustment()) node.finish=[]{};
            else if(!skip && node.ordinal+1==tracks) {
                node.finish=[&,flush] {
                    flush();
                    if(node_key)raw_cache.save(node_key,detail::CpuRaw::group,scene.width,scene.height,output.pixels.data());
                    else remember_background(scene,output);
                };
            }
            else node.finish=flush;
        },skip);
        strips.save(raw_cache,scene.width,output.pixels.data());
        if (!stop && folder.empty() && !scene.working.empty())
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
        require_preview_slot();
        const bool use_gpu=options.backend!=RenderBackend::cpu && !gpu_disabled;
        if(!canvas_fits(scene.width,scene.height,use_gpu))
            throw RenderError(RenderErrorCode::invalid_scene,"Unsupported render size");
        const auto canvas_pixels=std::size_t(scene.width)*scene.height;
        try { validate_scene(scene); }
        catch (const std::exception& error) { throw RenderError(RenderErrorCode::invalid_scene, error.what()); }
        Generation frame(*this,scene,time);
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
        require_preview_slot();
        return preview_frame(scene,time,sink);
    }
    bool preview_frame(const Scene& scene,Time time,const PreviewSink& sink,std::uint64_t history_scope=0,DisplayTransfer transfer={}) {
        const auto size=checked_canvas_pixels(scene.width,scene.height);
        validate_scene(scene);
        Generation frame(*this,scene,time,transfer.replay!=nullptr);
        bool delivered=false;
        compose_frame(scene,time,size,[&](VulkanPreview texture,int w,int h) {
            sink(texture,w,h);
            delivered=true;
        },{},nullptr,nullptr,history_scope,transfer);
        return delivered;
    }

    Frame compose_frame(const Scene& scene, Time time, std::size_t canvas_pixels,const PreviewSink& sink={},Time following={},Frame* next=nullptr,std::vector<float>* capture=nullptr,std::uint64_t history_scope=0,DisplayTransfer display={}) {
        const bool exr=std::any_of(scene.media.begin(),scene.media.end(),[](const auto& a){
            return direct_exr(true,a.state==MediaState::ready,a.is_still_image,!a.exr_path.empty());
        });
        const auto route=gpu_route(!scene.working.empty(),exr,scene.placebo_finish,false,false);
        while (route!=cpu_path && options.backend!=RenderBackend::cpu && !gpu_disabled) {
#if defined(REAMIER_BUILD_GPU)
            try {
                if (!gpu) {
                    ++diagnostic.gpu_attempts;
                    detail::GpuConfig config;
                    config.allow_software=software_stage || options.software_only ||
                        (options.backend == RenderBackend::gpu && options.allow_software_vulkan);
                    config.force_software=software_stage || options.software_only;
                    config.rows=options.tile_rows;
                    config.working_limit=options.buffer_limit;
                    config.surface=options.viewer_surface;
                    config.preview_quota=options.preview_quota;
                    config.heap_quota=options.heap_quota;
                    config.coverage=options.viewer_coverage;
                    config.pipeline_activity=options.pipeline_activity;
                    config.worker_start=options.worker_start;
                    if(options.viewer_surface && options.viewer_ram_history)
                        config.ram_limit=options.preview_quota ? detail::viewer_ram::max_pool :
                            detail::viewer_ram::pool_limit(options.preview_bytes);
                    // Private Viewer and software instances never call borrow().
                    // Only the MLT-backed path needs to serialize factory access.
                    std::unique_lock<std::mutex> factory(mlt_mutex,std::defer_lock);
                    if(!config.surface && !config.force_software)factory.lock();
                    gpu=std::make_unique<detail::GpuCompositor>(std::move(config));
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
                    if(auto spec=fx?point_effect(fx->service):nullptr;spec && detail::temporal_effect(spec->id)) {
                        temporal(temp,scene,at,*fx,input);
                    } else if(fx && fx->service=="reamier.feedback") {
                        feedback(temp,scene,at,*fx,input,true);
                    } else if (fx) {
                        if (gpu_route(!scene.working.empty(),false,false,true,dst.depth>1)==incompatible_fx)
                            throw RenderError(RenderErrorCode::unsupported_effect,"OpenFX requires an explicit 8-bit composition");
                        native(temp,scene,at,*fx,fx->service,mlt_image_rgba,input);
                    } else transfer(temp,scene,src,dst,display_view);
                    for (std::size_t i=0;i<temp.pixels.size();++i) {
                        const auto& p=temp.pixels[i];
                        data[4*i]=p.x; data[4*i+1]=p.y; data[4*i+2]=p.z; data[4*i+3]=p.w;
                    }
                };
#ifdef REAMIER_EXR
                // The immutable scene owns the asset for this synchronous request.
                const MediaAsset* still=nullptr;
                std::shared_ptr<const DecodedFrame> stillSample;
#endif
                auto* request_trace=perf::current;
                auto frame = gpu->render(scene,time,[&,request_trace](const Clip& clip,Time at){
                    perf::Binding bind(request_trace);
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
                },bridge,sink,following,next,{worker_count,decode_limit,capture,history_scope,display});
                diagnostic.gpu_decode_jobs=gpu->info().decode_jobs;
                diagnostic.gpu_timeline=gpu->info().timeline;
                diagnostic.gpu_shared_device=gpu->info().shared;
                diagnostic.hardware_accelerated = gpu->info().hardware;
                diagnostic.gpu_node_hits=gpu->info().node_hits;
                diagnostic.gpu_static_prefix_hits=gpu->info().static_prefix_hits;
                diagnostic.gpu_uploads=gpu->info().uploads;
                diagnostic.gpu_peak_bytes=gpu->info().peak_bytes;
                diagnostic.gpu_spills=gpu->info().spills;
                diagnostic.gpu_retries=gpu->info().retries;
                diagnostic.gpu_fused=gpu->info().fused;
                diagnostic.gpu_specialized=gpu->info().specialized;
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
            break;
#endif
        }
        if (sink) return {};
        checked_canvas_pixels(scene.width,scene.height);
        // CPU fallback always resolves and renders this same immutable scene
        // at this same exact time. A previous frame is never substituted.
        int visits = 0;
        graphs.begin_frame(scene);
        FrameCache cache;
        cache.static_tracks=background_tracks(scene,time);
        if(!cache.static_tracks || (background && (background->image.width!=scene.width ||
                                                 background->image.height!=scene.height)))background.reset();
        auto output = [&]{
            perf::Scope compose(perf::Stage::compose_cpu);
            return group(scene,time,scene.bake_owner,"",0,visits,cache);
        }();
        if(capture) {
            capture->resize(canvas_pixels*4);
            std::memcpy(capture->data(),output.pixels.data(),capture->size()*sizeof(float));
            diagnostic.active_backend="cpu";
            diagnostic.hardware_accelerated=false;
            ++diagnostic.cpu_frames;
            return Frame{scene.width,scene.height,{}};
        }
        const int space=scene.profile(scene.bake_owner).space;
        const bool fused=detail::fuse_output(!scene.working.empty(),needs_view(space,1,automatic_view),
                                              scene.placebo_finish);
        if(!scene.working.empty() && !fused) transfer(output,scene,space,{1,1});
        if (scene.placebo_finish) {
            if (options.backend==RenderBackend::cpu)
                throw std::invalid_argument("Disable the placebo finish or enable GPU rendering");
            Effect finish;
            finish.id="output:placebo";
            native(output,scene,time,finish,"placebo.render",mlt_image_rgba);
        }
        Frame result{scene.width, scene.height, std::vector<std::uint8_t>(canvas_pixels * 4)};
        auto k=detail::canvas(output.width,output.height);
        k.operation=fused?13:5; k.in_space=space;
        cpu_dispatch(k,output.pixels,output.pixels,nullptr,nullptr,nullptr,&result.rgba);
        diagnostic.active_backend = "cpu";
        diagnostic.hardware_accelerated = false;
        ++diagnostic.cpu_frames;
        return result;
    }

    void disable_gpu(std::string reason) {
        const bool retry=detail::retry_software(options.backend==RenderBackend::automatic,
                                                software_stage || options.software_only);
        gpu_disabled = !retry;
        software_stage = true;
        diagnostic.software_vulkan=false;
        diagnostic.gpu_available = false;
        diagnostic.gpu_timeline = diagnostic.gpu_shared_device = false;
        diagnostic.hardware_accelerated = false;
        diagnostic.active_backend = "cpu";
        if(!diagnostic.fallback_reason.empty()) diagnostic.fallback_reason+="; ";
        diagnostic.fallback_reason+=reason;
#if defined(REAMIER_BUILD_GPU)
        gpu.reset(); // Release GPU allocations before allocating CPU surfaces.
#endif
    }

    RendererOptions options;
    RendererDiagnostics diagnostic;
    bool gpu_disabled = false, software_stage = false;
    std::uint64_t resident_namespace=0,resident_caller=0;
    std::weak_ptr<const void> resident_snapshot;
#if defined(REAMIER_BUILD_GPU)
    std::unique_ptr<detail::GpuCompositor> gpu;
#endif

    std::list<std::unique_ptr<Decoder>> decoders; // Most recently used first.
    std::uint64_t cached_source_pixels = 0;
    std::uint64_t opened_decoders = 0;
    std::uint64_t evicted_decoders = 0;
};

Renderer::Renderer(std::string repository, RendererOptions options) : impl_(std::make_shared<Impl>(repository, options)) {}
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
bool Renderer::preview_busy() const noexcept {
    return impl_->preview_reserved.load(std::memory_order_acquire);
}
CompletedPreview Renderer::complete_preview(const Scene& scene,Time time,std::uint64_t history_scope,bool ram_if_shown,DisplayTransfer transfer) {
    auto impl=impl_;
    if(!impl->options.viewer_surface || impl->options.backend==RenderBackend::cpu) return {};
    std::lock_guard<std::mutex> guard(impl->frame_mutex);
    impl->require_preview_slot();
    struct Pin {
        std::shared_ptr<Impl> impl;
        bool owns=false;
        ~Pin(){if(owns) impl->preview_reserved.store(false,std::memory_order_release);}
    };
    auto pin=std::make_shared<Pin>();pin->impl=impl;
    impl->preview_reserved.store(true,std::memory_order_release);
    pin->owns=true;
    // Without an immutable scene or with display-altering overlays, use
    // the existing one-slot render path, never a retained display buffer.
    if(!scene.snapshot || scene.placebo_finish || !scene.ocio_config.empty() ||
       !scene.preview_overlay_id.empty() || scene.preview_overlay_mode)history_scope=0;
    if(history_scope) {
        if(history_scope!=impl->resident_caller || scene.snapshot!=impl->resident_snapshot.lock()) {
            if(impl->resident_namespace==std::numeric_limits<std::uint64_t>::max())history_scope=0;
            else {
                ++impl->resident_namespace;
                impl->resident_caller=history_scope;
                impl->resident_snapshot=scene.snapshot;
            }
        }
        if(history_scope)history_scope=impl->resident_namespace;
    }
    if(!history_scope)impl->resident_caller=0;
    std::function<void()> offer;
#if defined(REAMIER_BUILD_GPU)
    if(history_scope && ram_if_shown && impl->options.viewer_ram_history && !scene.speculative) {
        try {
            // Only invoked while CompletedPreview still owns its Pin.
            offer=[owner=impl.get(),stamp=detail::GpuRamOffer{history_scope,time,scene.width,scene.height}]{
                if(owner->gpu) owner->gpu->offer_ram(stamp);
            };
        } catch(const std::bad_alloc&) {}
    }
    if(history_scope && impl->gpu && !(transfer.require_copy && transfer.capture)) {
        check_current(scene);
        detail::GpuReplay retained{};
        try {retained=impl->gpu->replay(history_scope,time,scene.width,scene.height,scene.preview_coverage_epoch);}
        catch(const std::bad_alloc&){} // optional replay bookkeeping, demand wins
        catch(const std::system_error&){}
        check_current(scene);
        if(retained.view.buffer && retained.view.presentation) {
            ++impl->diagnostic.resident_viewer_hits;
            if(retained.ram) ++impl->diagnostic.viewer_ram_hits;
            return CompletedPreview(pin,retained.view,scene.width,scene.height,true,retained.ram,
                                    retained.ram?std::function<void()>{}:std::move(offer));
        }
    }
#endif
    CompletedPreview out;
    // Compute::flush has completed this exact buffer before the callback.
    // Surface configurations use a private queue, not MLT's borrowed device.
    impl->preview_frame(scene,time,[&](VulkanPreview handles,int w,int h){
        if(handles.presentation) out=CompletedPreview(pin,handles,w,h,bool(transfer.replay),bool(transfer.replay),std::move(offer));
    },history_scope,transfer);
    return out;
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
            scene.raw_graph.reset();
            scene.static_prefix.reset(); // A missing source changes the dependency graph.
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
    impl_->background.reset();
    impl_->raw_cache.clear();
#if defined(REAMIER_BUILD_GPU)
    if(impl_->gpu)impl_->gpu->clear_static_prefix();
#endif
    impl_->resident_caller=0; // invalidate, but a presenter may still hold its last-use reservation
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
    auto result=impl_->diagnostic;
    result.raw_group_hits=impl_->raw_cache.hits[detail::CpuRaw::group];
    result.raw_stage_hits=impl_->raw_cache.hits[detail::CpuRaw::stage];
    result.raw_tile_hits=impl_->raw_cache.hits[detail::CpuRaw::strip];
    result.cpu_tractor_builds=impl_->graphs.builds;
    result.cpu_decode_frames=impl_->cpu_decode_frames.load(std::memory_order_relaxed);
#if defined(REAMIER_BUILD_GPU)
    if(impl_->gpu) {
        const auto& gpu=impl_->gpu->info();
        result.raw_group_hits+=gpu.raw_group_hits;
        result.raw_stage_hits+=gpu.raw_stage_hits;
        result.raw_tile_hits+=gpu.raw_tile_hits;
        result.resident_viewer_copies=gpu.resident_copies;
        result.resident_viewer_bytes=gpu.resident_bytes;
        result.resident_viewer_evictions=gpu.resident_evictions;
        result.viewer_ram_copies=gpu.ram_copies;
        result.viewer_ram_ready_bytes=gpu.ram_ready;
        result.viewer_ram_pending_bytes=gpu.ram_pending;
        result.viewer_ram_host_peak=gpu.ram_peak;
        result.viewer_ram_gpu_retiring_bytes=gpu.ram_retiring;
    }
#endif

    result.original_decode_frames=impl_->original_sources.decoded();
    if(impl_->playback) {
        const auto work=impl_->playback->stats();
        result.source_worker_frames=impl_->original_sources.playback_decoded();
        result.source_ready_hits=work.hits;
        result.source_joins=work.waits;
        result.source_buffer_bytes=work.bytes;
    }
    return result;
}

} // namespace reamier

