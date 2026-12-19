// SPDX-License-Identifier: GPL-3.0-or-later
// Earlier portions remain available under LICENSE.Unlicense.
#include "gpu_compositor.hpp"
#include "vulkan_compute.hpp"
#include "render_parameters.hpp"
#include "mlt_scene.hpp"
#include "jobs.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <sstream>
#include <thread>

namespace reamier::detail {
namespace {
#if defined(REAMIER_GPU_TEST_HOOKS)
std::atomic<int> test_passes_until_failure{-1};
#endif
static_assert(5 * 16 * RendererLimits::max_canvas_pixels + 4 * RendererLimits::max_source_pixels
                  < RendererLimits::max_working_buffer_bytes,
              "Explicit Vulkan textures must fit the one-GiB allocation budget");
class Engine {
    GraphPool graphs;
    using ReadKey=std::pair<std::string,Time>;
    std::unique_ptr<Jobs<ReadKey,std::shared_ptr<const DecodedFrame>>> reads;
    GpuWork work{};
    GpuInfo* stats=nullptr;
    static void check_current(const Scene& scene) {
        if(scene.cancelled && scene.cancelled())
            throw RenderError(RenderErrorCode::cancelled,"GPU request superseded");
    }
    void prepare_sources(const Scene& scene,const DecodeClip& decode,const MltTrack& node,Time at) {
        if(!work.workers || !work.budget || !decode || vk.pressured()) return;
        for(const auto& layer:node.layers) for(const auto* clip:{layer.outgoing,layer.incoming}) {
            if(!clip || clip->kind!=LayerKind::media) continue;
            const auto& asset=find_media(scene,clip->source_id);
            if(!asset.exr_path.empty() || asset.width<=0 || asset.height<=0) continue;
            const std::uint64_t bytes=4ULL*asset.width*asset.height;
            if(!permits_work(work.budget,0,bytes,bytes,vk.limit,vk.used())) continue;
            if(!reads) {
                try { reads=std::make_unique<Jobs<ReadKey,std::shared_ptr<const DecodedFrame>>>(work.workers,work.budget); }
                catch(const std::system_error&) { work.workers=0; return; }
            }
            reads->schedule({clip->id,at},bytes,job_priority(scene.speculative,scene.preview_history),
                [clip,at,&scene,&decode]{ check_current(scene); return decode(*clip,at); });
        }
    }
public:

    Compute vk;
    Constants& p=vk.p;
    unsigned mask_slot=0, victim=0;
    std::array<std::shared_ptr<const int>,2> uploaded{};
    std::array<unsigned,5> textures{};
    int width=0,height=0;
    int depth=4;
    int halo=0,needed=0,outputRow=0,outputRows=0;
    // A full-width tile needs bounds only along y. The maximum of an
    // affine displacement on a rectangle occurs at a corner. Sum across
    // passes conservatively, including chained transforms and masks.
    void affineFootprint(){
        p.bounds[0]=row; p.bounds[1]=fullHeight;
        if(height==fullHeight) return;
        const double a=p.inverse_transform[2], b=p.inverse_transform[3];
        const double shift=p.parent_offset[1]-a*p.translation[0]-b*p.translation[1];
        const double span=std::abs(a)*width*.5+std::abs(b-1)*fullHeight*.5+std::abs(shift);
        const int radius=std::isfinite(span) && span<fullHeight ? int(std::ceil(span))+1 : fullHeight;
        needed=std::min(fullHeight,needed+radius);
    }
    int row=0,fullHeight=0,rowLimit=0;
    void initialize(GpuInfo& info,bool software,bool force,int rows,std::uint64_t limit,bool surface){
        rowLimit=rows; vk.limit=std::min<std::uint64_t>(limit,RendererLimits::max_working_buffer_bytes);
        stats=&info;
        vk.initialize(info,software,force,surface);
    }
    void prepare_canvas(int w,int h){
        if(w!=width){
            vk.reset();
            uploaded={}; victim=0;
            extra.clear();
            textures={1,2,3,4,5};
        }
        width=w; height=h;
        p.canvas[0]=float(w); p.canvas[1]=float(h);
    }
    void clear(unsigned target,float r=0,float g=0,float b=0,float a=0){
        p.color[0]=r; p.color[1]=g; p.color[2]=b; p.color[3]=a;
        pass(9,0,0,target);
    }
    void pass(int operation,unsigned a,unsigned b,unsigned target,float amount=1,int format=0){
        unsigned mask=operation==7?mask_slot:0;
        if(!safe_dispatch(a,b,mask,target)) throw GpuError("Vulkan buffer feedback");
        if(operation==3) affineFootprint();
        p.operation=operation;
        p.amount=amount;
        vk.dispatch(a,b,mask,target,format?format:depth);
#if defined(REAMIER_GPU_TEST_HOOKS)
        if (test_passes_until_failure.load() >= 0 && test_passes_until_failure.fetch_sub(1) == 0)
            throw GpuError("Injected Vulkan failure after a render pass");
#endif
    }

    void fit(const DecodedFrame& image, FitMode mode, unsigned target) {
        if (image.width <= 0 || image.height <= 0)
            throw GpuError("Source exceeds the Vulkan driver's supported texture dimensions");
        const bool hdr=!image.linear_premultiplied.empty();
        const auto bytes=hdr ? image.linear_premultiplied.size()*sizeof(float) : image.rgba.size();
        if ((hdr?image.linear_premultiplied.size():image.rgba.size()) != static_cast<std::size_t>(image.width) * image.height * 4)
            throw RenderError(RenderErrorCode::decode_failed, "Decoded frame has an invalid RGBA byte count");
        // A second bounded staging slot lets two layers share one submission.
        unsigned slot=victim;
        if(image.sample_token && uploaded[0]==image.sample_token) slot=0;
        else if(image.sample_token && uploaded[1]==image.sample_token) slot=1;
        else if(bytes>(32ULL<<20) || !memo || vk.limit<(128ULL<<20)) slot=0;
        const unsigned source=slot?203:6;
        victim=1-slot;
        if(!image.sample_token || image.sample_token!=uploaded[slot]){
            uploaded[slot].reset();
            vk.allocate(source,bytes,hdr?4:1);
            if(hdr) std::memcpy(vk.data(source),image.linear_premultiplied.data(),bytes);
            else std::memcpy(vk.data(source),image.rgba.data(),bytes);
            uploaded[slot]=image.sample_token;
            vk.uploaded();
        }
        double sx = static_cast<double>(width) / image.width;
        double sy = static_cast<double>(fullHeight) / image.height;
        if (mode == FitMode::contain) sx = sy = std::min(sx, sy);
        else if (mode == FitMode::cover) sx = sy = std::max(sx, sy);
        else if (mode == FitMode::original) sx = sy = 1;
        // CPU-double coverage tests keep hard fit edges identical even when a
        // shader's float coordinate is exactly on a half-pixel boundary.
        const auto coverage = [](int canvas, int source, double scale) {
            std::pair<int, int> result{canvas, canvas};
            for (int pixel = 0; pixel < canvas; ++pixel) {
                const double at = (pixel + 0.5 - canvas * 0.5) / scale + source * 0.5 - 0.5;
                if (at >= -0.5 && at < source - 0.5) {
                    if (result.first == canvas) result.first = pixel;
                    result.second = pixel + 1;
                }
            }
            return result;
        };
        const auto x = coverage(width, image.width, sx), y = coverage(fullHeight, image.height, sy);
        p.translation[0]=float(row); p.translation[1]=float(fullHeight);
        p.bounds[0]=x.first; p.bounds[1]=y.first; p.bounds[2]=x.second; p.bounds[3]=y.second;
        p.source_size[0]=image.width; p.source_size[1]=image.height;
        p.inverse_scale[0]=static_cast<float>(1 / sx); p.inverse_scale[1]=static_cast<float>(1 / sy);
        pass(hdr?10:0, source, 0, target,1,hdr?4:depth);
        p.translation[0]=p.translation[1]=0;
    }

    void apply_opacity(unsigned& texture, unsigned& scratch, double value) {
        validate_opacity(value);
        if (value == 1) return;
        pass(1, texture, 0, scratch, static_cast<float>(value)); std::swap(texture, scratch);
    }

    const Bridge* bridge=nullptr;
    const Scene* active=nullptr;
    void bridge_pass(unsigned target,Time at,const Effect* fx,int src,Working dst,const Clip* input=nullptr) {
        if (!bridge || !*bridge) throw GpuError("No CPU bridge");
        if (!can_reserve(vk.used(),48ULL*width*height,RendererLimits::max_working_buffer_bytes))
            throw GpuError("CPU bridge exceeds working memory");
        std::vector<float> pixels(std::size_t(width)*height*4);

        pass(1,target,0,200,1,4);
        std::memcpy(pixels.data(),vk.data(200),pixels.size()*sizeof(float));
        if(fx){
            // The plugin owns its internal allocations. Only drop our copies
            // of source data after the queue has completed all readers.
            vk.dropInputs();
            uploaded={}; victim=0;
        }
        (*bridge)(pixels,at,fx,src,dst,input);
        if(pixels.size()!=std::size_t(width)*height*4) throw GpuError("Invalid bridge output");
        std::memcpy(vk.data(200),pixels.data(),pixels.size()*sizeof(float));
        pass(1,200,0,target,1,dst.depth);
    }
    void convert(unsigned& target,unsigned& scratch,int src,Working dst,Boundary mode=automatic_view) {
        if (needs_view(src,dst.space,mode)) {
            if(vk.prepareView(*active,src,dst)){
                pass(11,target,0,scratch,1,dst.depth);
                std::swap(target,scratch);
                return;
            }
            bridge_pass(target,{},nullptr,src,dst);
            return;
        }
        p.in_space=mode==bypass_color ? dst.space : src;
        p.out_space=dst.space;
        p.depth_code=dst.depth;
        pass(8,target,0,scratch);
        std::swap(target,scratch);
    }
    void effects(Time at,Working profile,unsigned& texture, unsigned& scratch, const std::vector<Effect>& values,const Clip* input=nullptr) {
        for (const auto& effect : values) {
            if (!effect.enabled) continue;
            if (effect.service=="reamier.feedback" || effect.service.rfind("openfx.",0)==0) {
                bridge_pass(texture,at,&effect,profile.space,profile,input);
            } else if (effect.service == "reamier.opacity") {
                check_parameters(effect, {"value"});
                apply_opacity(texture, scratch, parameter(effect, "value", 1, 0, 1));
            } else if (effect.service == "reamier.brightness") {
                check_parameters(effect, {"gain"});
                pass(2, texture, 0, scratch, static_cast<float>(parameter(effect, "gain", 1, 0, 4)));
                std::swap(texture, scratch);
            } else if (effect.service == "reamier.parent") {
                const auto& m = effect.affine;
                p.translation[0]=0; p.translation[1]=0;
                p.parent_offset[0]=float(m[2]); p.parent_offset[1]=float(m[5]);
                p.inverse_transform[0]=float(m[0]); p.inverse_transform[1]=float(m[1]); p.inverse_transform[2]=float(m[3]); p.inverse_transform[3]=float(m[4]);
                pass(3,texture,0,scratch);
                std::swap(texture,scratch);
                p.parent_offset[0]=0; p.parent_offset[1]=0;
            } else if (effect.service == "reamier.transform") {
                check_parameters(effect, {"translate_x", "translate_y", "scale_x", "scale_y", "rotation_degrees"});
                const double tx = parameter(effect, "translate_x", 0, -16384, 16384);
                const double ty = parameter(effect, "translate_y", 0, -16384, 16384);
                const double sx = parameter(effect, "scale_x", 1, 0.01, 16);
                const double sy = parameter(effect, "scale_y", 1, 0.01, 16);
                const double angle = parameter(effect, "rotation_degrees", 0, -3600, 3600) * 3.14159265358979323846 / 180;
                if (tx == 0 && ty == 0 && sx == 1 && sy == 1 && angle == 0) continue;
                const double cosine = std::cos(angle), sine = std::sin(angle);
                p.translation[0]=static_cast<float>(tx); p.translation[1]=static_cast<float>(ty);
                p.inverse_transform[0]=static_cast<float>(cosine / sx); p.inverse_transform[1]=static_cast<float>(sine / sx); p.inverse_transform[2]=static_cast<float>(-sine / sy); p.inverse_transform[3]=static_cast<float>(cosine / sy);
                pass(3, texture, 0, scratch); std::swap(texture, scratch);
            } else throw RenderError(RenderErrorCode::unsupported_effect, "Unsupported enabled effect: " + effect.service);
        }
    }

    // The slots below base are live in the caller. Each nested group can reuse
    // all slots above its own result, including the caller's unused scratch.
    std::deque<unsigned> extra;
    unsigned& slot(std::size_t index) {
        if (index < textures.size()) return textures[index];
        const auto n = index - textures.size();
        while (extra.size() <= n) {
            unsigned id=unsigned(extra.size())+7;

            extra.push_back(id);
        }
        return extra[n];
    }
    // Slots 1..155 are the recursive stack. 160..167 hold immutable child
    // results within one requested strip, prior to instance-specific effects.
    struct Node {
        std::string source;
        Time time;
        int y,rows;
        unsigned buffer;
    };
    std::vector<Node> nodes;
    std::map<std::string,int> references;
    bool memo=false;
    void child(const Scene& scene,const Clip& c,Time at,const DecodeClip& decode,
               std::size_t base,int& visits){
        const bool candidate=memo && references[c.source_id]>1;
        const auto fmt=p.managed?scene.profile(c.source_id).depth:4;
        for(const auto& node:nodes){
            if(reuse_node(candidate,node.source==c.source_id,node.time==at,node.y==row && node.rows==height)){
                pass(1,node.buffer,0,slot(base),1,fmt);
                vk.reused();
                return;
            }
        }
        group(scene,at,decode,c.source_id,"",base,visits);
        const auto bytes=std::uint64_t(width)*height*pixel_bytes(fmt);
        if(candidate && nodes.size()<8 && can_reserve(vk.used(),bytes,vk.limit/2)){
            unsigned id=160+unsigned(nodes.size());
            pass(1,slot(base),0,id,1,fmt);
            nodes.push_back({c.source_id,at,row,height,id});
        }
    }
    void group(const Scene& scene, Time time, const DecodeClip& decode,
               const std::string& owner, const std::string& folder, std::size_t base, int& visits) {
        if (base > 144 || ++visits > 4096) throw GpuError("Excessive group nesting");
        auto& output = slot(base);
        auto& track = slot(base+1);
        auto& first = slot(base+2);
        auto& second = slot(base+3);
        auto& scratch = slot(base+4);
        const auto work=scene.profile(owner);
        struct Restore { int& current; int previous; ~Restore(){current=previous;} } restore{depth,depth};
        depth=p.managed?work.depth:4;
        clear(output);
        pull_scene(graphs,scene,time,owner,folder,[&](MltTrack& node,bool children) {
            prepare_sources(scene,decode,node,time);
            const auto& item=*node.track;
            node.begin=[&,children] {
                if (children) group(scene,time,decode,owner,item.id,base+1,visits);
                else clear(track);
            };
            const auto flush = [&] {
                effects(time,work,track,scratch,evaluated(scene,item.effects,time));
                apply_opacity(track,scratch,item.opacity);
                pass(6,track,output,scratch);
                std::swap(output,scratch);
            };
            const auto image = [&](const Clip& c, std::size_t offset) {
                auto& target = slot(base+offset);
                int input_space=1;
                if (c.kind == LayerKind::media) {
                    check_current(scene);
                    ReadKey key{c.id,time};
                    auto ready=reads?reads->find(key):std::shared_future<std::shared_ptr<const DecodedFrame>>{};
                    auto frame=ready.valid()?ready.get():decode(c,time);
                    if(ready.valid()) reads->release(key);
                    if (!frame) { clear(target); return; }
                    if(!frame->linear_premultiplied.empty()) input_space=work.space==4?4:2;
                    fit(*frame,c.fit,target);
                } else if (c.kind == LayerKind::solid) {
                    clear(target,float(c.rgb>>16 & 255)/255,float(c.rgb>>8 & 255)/255,float(c.rgb & 255)/255,1);
                } else {
                    const auto local = video_source_time(scene,c,time);
                    DecodedFrame cached;
                    if(scene.float_baked) cached.linear_premultiplied=scene.float_baked(c,local,cached.width,cached.height);
                    if(cached.linear_premultiplied.empty() && scene.baked) cached.rgba=scene.baked(c,local,cached.width,cached.height);
                    if(!cached.rgba.empty() || !cached.linear_premultiplied.empty()) fit(cached,FitMode::stretch,target);
                    else child(scene,c,c.composition_start+local,decode,base+offset,visits);
                }
                if (!scene.working.empty()) {
                    const bool child=c.kind==LayerKind::composition;
                    convert(target,scratch,child ? scene.profile(c.source_id).space : input_space,work,
                            child ? c.boundary : automatic_view);
                }
                effects(time,work,target,scratch,evaluated(scene,c.effects,time),&c);
                apply_opacity(target,scratch,clip_opacity_at(c,time));
                effects(time,work,target,scratch,inherited(scene,c,time));
            };
            node.draw=[&,image,flush](const Layer& layer) {
                auto& c = *(layer.outgoing ? layer.outgoing : layer.incoming);
                if (c.kind == LayerKind::adjustment) {
                    const auto weight = static_cast<float>(clip_opacity_at(c,time));
                    if (!weight || c.bypass || c.effects.empty()) return;
                    flush();
                    auto mask = inherited(scene,c,time);
                    auto fx = evaluated(scene,c.effects,time);
                    if (c.mask_transform && fx.front().service=="reamier.transform") {
                        mask.insert(mask.begin(),fx.front());
                        fx.erase(fx.begin());
                    }
                    pass(1,output,0,first);
                    effects(time,work,first,scratch,fx);
                    if (!mask.empty()) {

                        clear(second,0,0,0,1);
                        effects(time,work,second,scratch,mask);
                        mask_slot=second;
                    }
                    pass(mask.empty()?4:7,output,first,scratch,weight);
                    std::swap(output,scratch);
                    clear(track);
                    return;
                }
                image(c,2);
                if (layer.outgoing && layer.incoming && layer.dissolve) {
                    image(*layer.incoming,3);
                    transition(first,second,static_cast<float>(layer.dissolve->progress(time)),
                               [&](unsigned& a,unsigned& b,float amount) {
                        pass(4,a,b,scratch,amount);
                        std::swap(a,scratch);
                    });
                }
                pass(6,first,track,scratch);
                std::swap(track,scratch);
            };
            node.finish=flush;
        });
        if (folder.empty() && !scene.working.empty()) convert(output,scratch,work.space,work);
    }

    Frame render(const Scene& scene, Time time, const DecodeClip& decode,const Bridge& callback,const PreviewSink& sink,Time following,Frame* next,GpuWork dispatch) {
        work=dispatch;
        if(reads) reads->reset(work.budget);
        struct Finish {
            Engine& self;
            ~Finish() {
                if(self.reads) {
                    self.reads->reset(0);
                    self.stats->decode_jobs=self.reads->scheduled;
                }
                self.work={};
            }
        } finish{*this};
        // Drop only the presentation surface when the viewer switches to an FP32 readout.
        if(work.capture) vk.presentation.reset();
        vk.beginFrame();
        if(vk.pressured()) width=0;
        active=&scene;
        fullHeight=scene.height;
        references.clear();
        memo=!scene.placebo_finish;
        auto pure=[](const auto& effects){
            for(const auto& fx:effects) if(fx.enabled && fx.service.rfind("reamier.",0)!=0) return false;
            return true;
        };
        bool local=!sink && !scene.placebo_finish && scene.ocio_config.empty();
        auto bounded=[](const auto& effects){
            return std::all_of(effects.begin(),effects.end(),[](const auto& fx){
                return !fx.enabled || fx.service=="reamier.brightness" ||
                    fx.service=="reamier.opacity" || fx.service=="reamier.time_remap" ||
                    fx.service=="reamier.transform" || fx.service=="reamier.parent";
            });
        };
        for(const auto& track:scene.tracks){
            local=local && bounded(track.effects);
            memo=memo && pure(track.effects);
            for(const auto& clip:track.clips){
                memo=memo && pure(clip.effects);
                if(clip.kind==LayerKind::composition) ++references[clip.source_id];
            }
            for(const auto& c:track.clips)
                local=local && bounded(c.effects) && c.boundary!=display_view;
        }
        for(const auto& entry:scene.working) if(entry.second.space==4) local=false;
        const int limit=rowLimit>0?rowLimit:int((64ULL<<20)/(16ULL*scene.width));
        if(!local && !canvas_fits(scene.width,scene.height,false))
            throw RenderError(RenderErrorCode::invalid_scene,"Large output requires strip-compatible effects");
        int step=stripe_rows(fullHeight,limit,local);
        Frame result;
        if(work.capture) {
            work.capture->resize(std::size_t(scene.width)*fullHeight*4);
            result.width=scene.width;
            result.height=fullHeight;
        } else if(!sink) result={scene.width,fullHeight,std::vector<std::uint8_t>(std::size_t(scene.width)*fullHeight*4)};
        halo=0;
        for(outputRow=0;outputRow<fullHeight;){
            check_current(scene);
            outputRows=std::min(step,fullHeight-outputRow);
            needed=0;
            row=roi_start(outputRow,halo);
            const int rows=roi_end(outputRow,outputRows,halo,fullHeight)-row;
            try {
                nodes.clear();
                prepare_canvas(scene.width,rows);
                const auto cost=std::uint64_t(width)*height*4;
                if(pair_frames(next && !work.capture,local && memo,rows==fullHeight,
                               permits_work(scene.available_bytes,0,cost,2*cost,vk.limit,vk.used()) &&
                               cost<=vk.limit/32 && !vk.pressured())){
                    // Submit A and immediately prepare B. A and B share one
                    // ordered queue and have separate host-visible outputs.
                    renderStrip(scene,time,decode,callback,sink,result,true);
                    nodes.clear();
                    try {
                        Frame other{width,height,std::vector<std::uint8_t>(cost)};
                        renderStrip(scene,following,decode,callback,sink,other);
                        *next=std::move(other);
                    } catch(const GpuCapacity&){
                        vk.abandon();
                    } catch(const GpuError&){
                        throw;
                    } catch(const std::exception&){
                        // Future media can be unavailable or out of range.
                        vk.abandon();
                    }
                    std::memcpy(result.rgba.data(),vk.data(204),cost);
                } else renderStrip(scene,time,decode,callback,sink,result);
                if(!nodes.empty()) vk.releaseNodes();
                if(needed>halo){
                    halo=needed;
                    continue;
                }
                vk.nextTile();
                outputRow+=outputRows;
            } catch(const GpuCapacity&){
                step=retry_rows(outputRows,local);
                if(!step) throw;
                vk.retry();
                memo=false;
                width=0;
                uploaded={}; victim=0;
            }
        }
        return result;
    }
    void renderStrip(const Scene& scene,Time time,const DecodeClip& decode,const Bridge& callback,
                     const PreviewSink& sink,Frame& result,bool defer=false){
        bridge=&callback;
        struct Reset { const Bridge*& p; ~Reset(){p=nullptr;} } reset{bridge};
        p.managed=!scene.working.empty();
        int visits = 0;
        graphs.begin_frame(scene);
        group(scene,time,decode,scene.bake_owner,"",0,visits);
        unsigned output = textures[0], scratch = textures[4];
        if(work.capture) {
            pass(1,output,0,200,1,4);
            vk.flush();
            if(needed<=halo) {
                auto pixels=static_cast<const float*>(vk.data(200));
                std::memcpy(work.capture->data()+std::size_t(outputRow)*width*4,
                            pixels+std::size_t(outputRow-row)*width*4,std::size_t(width)*outputRows*16);
            }
            return;
        }
        if (!scene.working.empty()) convert(output,scratch,scene.profile(scene.bake_owner).space,{1,1});
        if(scene.placebo_finish){
            Effect finish;
            finish.id="output:placebo";
            finish.service="placebo.render";
            bridge_pass(output,time,&finish,1,{1,1});
        }
        // Explicit half-up byte quantization and canonical transparent pixels.
        pass(5,output,0,defer?204:201,1,sink?4:1);
        if(defer){ vk.submitBatch(); return; }
        vk.flush();

        if(direct_preview(bool(sink),true,true)){
            sink(vk.preview(201),width,height);
            return;
        }
        if(needed>halo) return;
        auto* pixels=static_cast<const std::uint8_t*>(vk.data(201));
        std::memcpy(result.rgba.data()+std::size_t(outputRow)*width*4,
                    pixels+std::size_t(outputRow-row)*width*4,std::size_t(width)*outputRows*4);
    }
};
} // namespace

#if defined(REAMIER_GPU_TEST_HOOKS)
void inject_gpu_failure_for_testing(int passes_before_failure) { test_passes_until_failure = passes_before_failure; }
#endif

class GpuCompositor::Impl {
public:
    explicit Impl(bool allow_software,bool force,int rows,std::uint64_t limit,bool surface) {
        std::promise<void> initialized;
        auto ready = initialized.get_future();
        worker = std::thread([this, allow_software, force, rows, limit, surface, done = std::move(initialized)]() mutable {
            std::unique_ptr<Engine> engine;
            try {
                engine = std::make_unique<Engine>();
                engine->initialize(info, allow_software,force,rows,limit,surface);
            } catch (const std::exception& error) {
                info.error = error.what(); info.available = false; engine.reset();
            } catch (...) {
                info.error = "Unknown Vulkan initialization failure"; info.available = false; engine.reset();
            }
            done.set_value();
            if (!engine) return;
            for (;;) {
                std::function<void(Engine&)> job;
                {
                    std::unique_lock<std::mutex> lock(mutex);
                    changed.wait(lock, [&] { return stopping || !jobs.empty(); });
                    if (stopping && jobs.empty()) break;
                    job = std::move(jobs.front()); jobs.pop_front();
                }
                job(*engine);
            }
            // All Vulkan objects and the context are released on their owner thread.
        });
        ready.get();
    }
    ~Impl() {
        { std::lock_guard<std::mutex> lock(mutex); stopping = true; }
        changed.notify_one();
        if (worker.joinable()) worker.join();
    }
    Frame render(const Scene& scene, Time time, const DecodeClip& decode,const Bridge& callback,const PreviewSink& sink,Time following,Frame* next,GpuWork dispatch) {
        if (!info.available) throw GpuError(info.error);
        auto task = std::make_shared<std::packaged_task<Frame(Engine&)>>(
            [&](Engine& engine) { return engine.render(scene, time, decode,callback,sink,following,next,dispatch); });
        auto result = task->get_future();
        { std::lock_guard<std::mutex> lock(mutex); jobs.emplace_back([task](Engine& engine) { (*task)(engine); }); }
        changed.notify_one();
        return result.get();
    }
    GpuInfo info;
    std::thread worker;
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::function<void(Engine&)>> jobs;
    bool stopping = false;
};

GpuCompositor::GpuCompositor(bool allow_software,bool force,int rows,std::uint64_t limit,bool surface) : impl_(std::make_unique<Impl>(allow_software,force,rows,limit,surface)) {}
GpuCompositor::~GpuCompositor() = default;
const GpuInfo& GpuCompositor::info() const noexcept { return impl_->info; }
Frame GpuCompositor::render(const Scene& scene, Time time, const DecodeClip& decode,const Bridge& callback,const PreviewSink& sink,Time following,Frame* next,GpuWork dispatch) { return impl_->render(scene, time, decode,callback,sink,following,next,dispatch); }
} // namespace reamier::detail
