// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/viewer_perf.hpp"
#include "reamier/scrub_policy.hpp"
#include "reamier/static_preview.hpp"
#include "windows_loader.hpp"
#include "gpu_compositor.hpp"
#include "packed_preview.hpp"
#include <cstdlib>
#include "vulkan_compute.hpp"
#include "time_graph.hpp"
#include "spatial_footprint.hpp"
#include "cloner.hpp"
#include "mlt_scene.hpp"
#include "jobs.hpp"
#include "raw_graph.hpp"
#include "vector_art.hpp"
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
    void prepare_sources(const Scene& scene,const DecodeClip& decode,const MltTrack& node,Time at,
                         bool stages,const TimeInput* target) {
        if(!work.workers || !work.budget || !decode || vk.pressured()) return;
        for(const auto& layer:node.layers) for(const auto* clip:{layer.outgoing,layer.incoming}) {
            if(!clip || clip->kind!=LayerKind::media) continue;
            if(stages) {
                auto count=target?target->cut:std::size_t(std::count_if(clip->effects.begin(),clip->effects.end(),
                    [](const auto& fx){return fx.service!="reamier.time_remap";}));
                auto input=raw::clip(scene,*clip,at,count);
                if(input && vk.raw_ready(input.key,VkDeviceSize(width)*fullHeight*pixel_bytes(depth),depth))continue;
            }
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
    std::shared_ptr<const static_preview::Prefix> saved_prefix;
    bool save_prefix=false,reused_prefix=false,resetGraph=false;
    bool assemble=false,record=true,directOutput=false;
    int saved_rows=0;
    Constants& p=vk.p;
    unsigned mask_slot=0, victim=0;
    std::array<std::shared_ptr<const int>,2> uploaded{};
    std::array<unsigned,5> textures{};
    int width=0,height=0;
    int depth=4;
    int halo=0,needed=0,outputRow=0,outputRows=0;
    int requestedGuide=0,visibleGuide=0,guideId=0;
    Time guideTime{};
    // A full-width tile needs bounds only along y. The maximum of an
    // affine displacement on a rectangle occurs at a corner. Sum across
    // passes conservatively, including chained transforms and masks.
    void affineFootprint(){
        p.bounds[0]=row; p.bounds[1]=fullHeight;
        if(height==fullHeight) return;
        const double a=p.scalar(2), b=p.scalar(3);
        const double shift=p.scalar(7)-a*p.scalar(4)-b*p.scalar(5);
        const double span=std::abs(a)*width*.5+std::abs(b-1)*fullHeight*.5+std::abs(shift);
        const int radius=std::isfinite(span) && span<fullHeight ? int(std::ceil(span))+1 : fullHeight;
        needed=std::min(fullHeight,needed+radius);
    }
    int row=0,fullHeight=0,rowLimit=0;
    void initialize(GpuInfo& info,const GpuConfig& config){
        rowLimit=config.rows; vk.limit=std::min<std::uint64_t>(config.working_limit,RendererLimits::max_working_buffer_bytes);
        stats=&info;
        vk.configure_ram(config.ram_limit,config.preview_quota,config.heap_quota);
        vk.configure_coverage(config.coverage);
        vk.initialize(info,config.allow_software,config.force_software,config.surface,config.pipeline_activity);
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
        if((operation&15)==3) affineFootprint();
        if(operation==spatial_dispatch) {
            p.bounds[0]=row; p.bounds[1]=fullHeight;
            const auto axis=SpatialAxis(p.bounds[2]);
            const auto id=PointId(p.depth_code);
            if(!blur_valid_axis(id,axis)) throw GpuError("Invalid spatial pass axis");
            if(height!=fullHeight) {
                const int extent=blur_pass_halo(id,int(p.scalar(0)),int(p.scalar(1)),axis);
                needed=extent>=4096 ? fullHeight : accumulate_halo(fullHeight,needed,extent);
            }
        }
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
            perf::Scope upload(perf::Stage::upload_cpu);
            uploaded[slot].reset();
            vk.allocate(source,bytes,hdr?4:1);
            if(hdr) std::memcpy(vk.data(source),image.linear_premultiplied.data(),bytes);
            else std::memcpy(vk.data(source),image.rgba.data(),bytes);
            uploaded[slot]=image.sample_token;
            vk.uploaded();
        }
        const auto managed=p.managed;
        p=fit_kernel(width,fullHeight,image.width,image.height,mode,0,row,width,height,hdr);
        p.managed=managed;
        const auto pixels=vk.playback_input(source,directOutput,!hdr,
            image.width==width && image.height==height,bytes);
        pass(p.operation,pixels,0,target,1,hdr?4:depth);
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
    // Immutable for one render strip. A different prefix, owner, or time
    // must never borrow the result of an adjacent temporal operation.
    using TimeKey=std::tuple<const VideoTrack*,const Clip*,std::string,std::size_t,Time>;
    std::map<TimeKey,unsigned> timeCache;
    // Motion vectors are reusable only when both images, their direction,
    // and the search radius agree. Never share across different prefixes.
    std::map<std::tuple<TimeKey,TimeKey,int>,unsigned> vectors;
    void effects(const Scene& scene,const DecodeClip& decode,Time at,Working profile,unsigned& texture,unsigned& scratch,
                 const std::vector<Effect>& values,const Clip* input=nullptr,
                 double opacity=1,unsigned* background=nullptr,const VideoTrack* track=nullptr,
                 const std::string& owner={},std::size_t base=0,int* visits=nullptr,Merge merge=Merge::over) {
        plan_effects(values,opacity,background!=nullptr,[&](Constants k) {
            k.managed=p.managed;
            if(k.operation==point_dispatch || k.operation==spatial_dispatch) k.in_space=k.managed?profile.space:1;
            k.canvas[0]=float(width); k.canvas[1]=float(height);
            spatial_clock(k,at.to_double(),scene.frame_rate.to_double());
            unsigned map=0;
            auto loadMap=[&](int index,unsigned map) {
                const auto* c=map_clip(scene,index,at);
                if(!c) throw RenderError(RenderErrorCode::invalid_scene,"Missing active map media or solid");
                unsigned temp=map+1;
                if(c->kind==LayerKind::solid) {
                    p=solid_kernel(width,height,c->rgb,k.managed,profile);
                    pass(p.operation,0,0,map);
                } else if(auto frame=decode(*c,at)) {
                    fit(*frame,c->fit,map);
                    if(k.managed) convert(map,temp,frame->linear_premultiplied.empty()?1:(profile.space==4?4:2),profile,automatic_view);
                } else clear(map);
                return map;
            };
            if(int index=map_track(k)) map=loadMap(index,156);
            if(int index=gradient_track(k)) {
                const auto gradient=loadMap(index,158);
                bind_gradient(k);
                p=k;
                const unsigned saved=mask_slot;
                mask_slot=gradient;
                pass(7,texture,map?map:texture,scratch);
                mask_slot=saved;
                std::swap(texture,scratch);
                return;
            }
            p=k;
            if(k.operation==6 || (k.operation&terminal_over)) {
                pass(merge_dispatch(k.operation,merge),texture,*background,scratch);
                std::swap(*background,scratch);
            } else {
                const auto format=k.operation==spatial_dispatch ?
                    blur_pass_depth(SpatialAxis(k.bounds[2]),depth) : 0;
                if(k.operation==spatial_dispatch && k.depth_code==int(PointId::cloner)) {
                    // Cloner has no map input. Reuse the unoccupied map slot
                    // for ping-pong, always finishing in the caller's scratch.
                    unsigned previous=0;
                    clone_batches(k,fullHeight,[&](int remaining) {
                        check_current(scene);
                        p=k;
                        const unsigned target=remaining%2 ? scratch : 156u;
                        pass(k.operation,texture,previous,target,1,remaining==1 ? format : 4);
                        if(remaining>1)vk.submitBatch();
                        previous=target;
                    });
                } else pass(k.operation,texture,map,scratch,1,format);
                std::swap(texture,scratch);
                if(requestedGuide && requestedGuide!=5 && at==guideTime && k.stage_id==scene.preview_overlay_id &&
                   k.bounds[2]!=int(SpatialAxis::horizontal) &&
                   can_reserve(vk.used(),std::uint64_t(width)*height*16,vk.limit/2)) {
                    auto saved=p;
                    pass(1,texture,0,177,1,4);
                    visibleGuide=requestedGuide;
                    guideId=k.depth_code;
                    p=std::move(saved);
                }
            }
        },[&](const Effect& effect) {
            const auto* spec=point_effect(effect.service);
            if(spec && temporal_effect(spec->id)) {
                if(!visits || base>136 || height!=fullHeight) throw GpuCapacity("Temporal graph exceeds GPU stack");
                auto node=time_input(scene,effect,input,track,owner);
                const auto saved=p;
                const auto oldMask=mask_slot;
                unsigned aux=texture;
                auto showMotion=[&](unsigned field) {
                    if(requestedGuide!=5 || at!=guideTime || effect.id!=scene.preview_overlay_id ||
                       !can_reserve(vk.used(),std::uint64_t(width)*height*16,vk.limit/2)) return;
                    const auto state=p;
                    pass(1,field,0,177,1,4);
                    visibleGuide=5;
                    p=state;
                };
                Time reference;
                run_time(scene,at,node,effect,[&](Time tick,int index) {
                    check_current(scene);
                    // Caller slots through base+4 stay live. Each recursive
                    // request owns only slots at and above its own base.
                    reference=tick;
                    if(node.clip && !node.clip->range.contains(tick)) {
                        clear(slot(base+6+index));
                        if(index) aux=slot(base+7);
                        return;
                    }
                    auto key=TimeKey{node.track,node.clip,node.owner,node.cut,tick};
                    auto found=timeCache.find(key);
                    if(found!=timeCache.end()) {
                        pass(1,found->second,0,slot(base+6+index),1,depth);
                        vk.reused();
                    } else {
                        group(scene,tick,decode,node.owner,node.track->folder,base+8,*visits,&node);
                        std::swap(slot(base+6+index),slot(base+8));
                        auto bytes=std::uint64_t(width)*height*pixel_bytes(depth);
                        if(memo && timeCache.size()<6 && can_reserve(vk.used(),bytes,vk.limit/2)) {
                            auto id=168u+unsigned(timeCache.size());
                            pass(1,slot(base+6+index),0,id,1,depth);
                            timeCache.emplace(key,id);
                        }
                    }
                    if(index) aux=slot(base+7);
                },[&](Constants k,bool last) {
                    auto flowKey=std::make_tuple(TimeKey{track,input,owner,node.consumer,at},
                                                 TimeKey{node.track,node.clip,node.owner,node.cut,reference},int(k.color[2]));
                    if(k.bounds[2]==1) {
                        auto found=vectors.find(flowKey);
                        if(found!=vectors.end()) {
                            aux=found->second;
                            showMotion(aux);
                            vk.reused();
                            return;
                        }
                    }
                    k.managed=saved.managed;
                    p=k;
                    mask_slot=aux;
                    pass(7,texture,slot(base+6),scratch,k.amount,last?depth:4);
                    std::swap(scratch,slot(base+5));
                    aux=slot(base+5);
                    if(last) std::swap(texture,slot(base+5));
                    if(k.bounds[2]==1) showMotion(aux);
                    if(k.bounds[2]==1 && memo && vectors.size()<3 &&
                       can_reserve(vk.used(),std::uint64_t(width)*height*16,vk.limit/2)) {
                        auto buffer=174u+unsigned(vectors.size());
                        pass(1,aux,0,buffer,1,4);
                        vectors.emplace(flowKey,buffer);
                    }
                    p=saved;
                    mask_slot=oldMask;
                });
            } else if(effect.service=="reamier.feedback" || effect.service.rfind("openfx.",0)==0)
                bridge_pass(texture,at,&effect,profile.space,profile,input);
            else throw RenderError(RenderErrorCode::unsupported_effect,
                                   "Unsupported enabled effect: "+effect.service);
        });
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
               const std::string& owner, const std::string& folder, std::size_t base, int& visits,const TimeInput* stop=nullptr) {
        if (base > 144 || ++visits > 4096) throw GpuError("Excessive group nesting");
        auto& output = slot(base);
        auto& track = slot(base+1);
        auto& first = slot(base+2);
        auto& second = slot(base+3);
        auto& scratch = slot(base+4);
        const auto work=scene.profile(owner);
        struct Restore { int& current; int previous; ~Restore(){current=previous;} } restore{depth,depth};
        depth=p.managed?work.depth:4;
        const auto branch=!stop && vk.raw_active()?raw::group(scene,owner,folder,time):raw::Node{};
        const auto cut=branch?branch.cut:scene.static_prefix && static_preview::group_match(
            owner==scene.bake_owner,folder==scene.static_prefix->folder,!stop) &&
            scene.static_prefix->covers(time,scene.frame_rate)
            ?scene.static_prefix->tracks:0;
        const auto stride=VkDeviceSize(width)*pixel_bytes(depth);
        // At UHD the group and source can each be 126.6 MiB. A full-plane
        // hit can be read in place, avoiding both the clear and the copy.
        const auto restore_plane=[&](const raw::Node& node,unsigned id) {
            if(node && vk.bind_raw(node.key,id,fullHeight*stride,depth,
                                    scene.raw_graph->interactive,!row && height==fullHeight))return true;
            clear(id);
            return node && vk.restore_raw(node.key,id,fullHeight*stride,depth,row*stride,0,height*stride);
        };
        const bool restored=restore_plane(branch,output) || (!branch && cut && saved_prefix &&
            vk.transfer_prefix(output,true,row*stride,0,height*stride));
        if(restored && branch)++stats->raw_group_hits;
        reused_prefix|=restored;
        bool hasLocal=false;
        Merge trackMerge=Merge::over;
        pull_scene(graphs,scene,time,owner,folder,[&](MltTrack& node,bool children) {
            if(stop && !stop->includes(scene,node.track)) {
                node.layers.clear(); node.begin=[]{}; node.finish=[]{}; return;
            }
            bool targetNode=stop && stop->track==node.track;
            if(targetNode && stop->take()) node.layers={Layer{stop->clip}};
            const bool stages=vk.raw_active();
            const bool covered=raw_policy::prefix(node.ordinal,cut,!stop);
            const auto* targetCut=targetNode && stop->take()?stop:nullptr;
            prepare_sources(scene,decode,node,time,stages,targetCut);
            const auto& item=*node.track;
            node.begin=[&,children,targetNode] {
                if(targetNode && stop->take()) return;
                hasLocal=children;
                trackMerge=Merge::over;
                if (children) group(scene,time,decode,owner,item.id,base+1,visits);
                else clear(track);
            };
            const auto flush = [&,targetNode] {
                auto fx=evaluated(scene,item.effects,time);
                if(targetNode && !stop->clip) {
                    stop->truncate(fx);
                    effects(scene,decode,time,work,track,scratch,fx,nullptr,1,nullptr,&item,owner,base,&visits);
                    std::swap(output,track);
                } else effects(scene,decode,time,work,track,scratch,fx,
                        nullptr,item.opacity,&output,&item,owner,base,&visits,trackMerge);
                hasLocal=false;
                trackMerge=Merge::over;
            };
            const auto image = [&,targetCut,stages,covered](const Clip& c, std::size_t offset) {
                auto& target = slot(base+offset);
                auto fx=evaluated(scene,c.effects,time);
                if(targetCut)targetCut->truncate(fx);
                auto stage=stages?raw::clip(scene,c,time,fx.size()):raw::Node{};
                // A complete branch subsumes its leaves, except for a
                // materialized prefix with independently editable successors.
                if(covered && (!stage.cut || stage.cut==fx.size()))stage={};
                const auto tail=[&]() {
                    if(targetCut)effects(scene,decode,time,work,target,scratch,fx,&c,1,nullptr,&item,owner,base,&visits);
                    else {
                        effects(scene,decode,time,work,target,scratch,fx,&c,clip_opacity_at(c,time),nullptr,&item,owner,base,&visits);
                        effects(scene,decode,time,work,target,scratch,inherited(scene,c,time));
                    }
                };
                if(c.kind==LayerKind::graphics) {
                    const auto check=[&]{check_current(scene);};
                    const auto plan=art::prepare(fx,width,fullHeight,check);
                    if(plan.used) {
                        // One full-precision upload for this strip. Never fit or
                        // filter the rasterized artwork a second time.
                        static_assert(sizeof(art::RGBA)==4*sizeof(float));
                        const auto count=std::size_t(width)*height;
                        auto bytes=count*sizeof(art::RGBA);
                        if(!can_reserve(vk.used(),2*bytes,RendererLimits::max_working_buffer_bytes))
                            throw GpuCapacity("Vector strip exceeds working memory");
                        std::unique_ptr<art::RGBA[]> pixels(new art::RGBA[count]);
                        art::paint(plan,width,row,height,pixels.get(),check);
                        check();
                        unsigned slot=victim,source=slot?203:6;
                        victim=1-slot;
                        uploaded[slot].reset();
                        vk.allocate(source,bytes,4);
                        std::memcpy(vk.data(source),pixels.get(),bytes);
                        pixels.reset();
                        vk.uploaded();
                        pass(1,source,0,target);
                        fx.erase(fx.begin(),fx.begin()+plan.used);
                        tail();
                        return;
                    }
                }
                if(stage && vk.raw_ready(stage.key,fullHeight*stride,depth) && restore_plane(stage,target)) {
                    ++stats->raw_stage_hits;
                    fx.erase(fx.begin(),fx.begin()+stage.cut);
                    tail();
                    return;
                }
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
                } else if (c.kind == LayerKind::graphics) {
                    clear(target);
                } else if (c.kind == LayerKind::solid) {
                    p=solid_kernel(width,height,c.rgb,p.managed,work);
                    pass(p.operation,0,0,target);
                } else {
                    const auto local = video_source_time(scene,c,time);
                    DecodedFrame cached;
                    if(scene.float_baked) cached.linear_premultiplied=scene.float_baked(c,local,cached.width,cached.height);
                    if(cached.linear_premultiplied.empty() && scene.baked) cached.rgba=scene.baked(c,local,cached.width,cached.height);
                    if(!cached.rgba.empty() || !cached.linear_premultiplied.empty()) fit(cached,FitMode::stretch,target);
                    else child(scene,c,c.composition_start+local,decode,base+offset,visits);
                }
                if (p.managed && c.kind!=LayerKind::solid && c.kind!=LayerKind::graphics) {
                    const bool child=c.kind==LayerKind::composition;
                    convert(target,scratch,child ? scene.profile(c.source_id).space : input_space,work,
                            child ? c.boundary : automatic_view);
                }
                if(stage) {
                    // Only split at an existing materialized dispatch boundary.
                    // Opacity, parent transforms and blending remain downstream.
                    if(stage.cut) {
                        std::vector<Effect> prefix(fx.begin(),fx.begin()+stage.cut);
                        effects(scene,decode,time,work,target,scratch,prefix,&c,1,nullptr,&item,owner,base,&visits);
                        fx.erase(fx.begin(),fx.begin()+stage.cut);
                    }
                    if(record && needed<=halo)vk.record_raw(stage.key,target,fullHeight*stride,depth,
                        outputRow*stride,(outputRow-row)*stride,outputRows*stride);
                }
                tail();
            };
            node.draw=[&,image,flush,targetNode,&nodeRef=node](const Layer& layer) {
                auto& c = *(layer.outgoing ? layer.outgoing : layer.incoming);
                if (c.kind == LayerKind::adjustment) {
                    if(targetNode && stop->clip==&c) {
                        flush();
                        auto fx=evaluated(scene,c.effects,time);
                        stop->truncate(fx);
                        if(c.mask_transform && !fx.empty() && fx.front().service=="reamier.transform") fx.erase(fx.begin());
                        effects(scene,decode,time,work,output,scratch,fx,&c,1,nullptr,&item,owner,base,&visits);
                        nodeRef.cursor=nodeRef.layers.size();
                        return;
                    }
                    const auto weight = static_cast<float>(clip_opacity_at(c,time));
                    if (!weight || c.bypass || c.effects.empty()) return;
                    flush();
                    auto mask = inherited(scene,c,time);
                    auto fx = evaluated(scene,c.effects,time);
                    if (c.mask_transform && !fx.empty() && fx.front().service=="reamier.transform") {
                        mask.insert(mask.begin(),fx.front());
                        fx.erase(fx.begin());
                    }
                    pass(1,output,0,first);
                    effects(scene,decode,time,work,first,scratch,fx,&c,1,nullptr,&item,owner,base,&visits);
                    if (!mask.empty()) {

                        clear(second,0,0,0,1);
                        effects(scene,decode,time,work,second,scratch,mask);
                        mask_slot=second;
                    }
                    pass(mask.empty()?4:7,output,first,scratch,weight);
                    std::swap(output,scratch);
                    clear(track);
                    return;
                }
                image(c,2);
                if(targetNode && stop->take()) { std::swap(first,output); return; }
                if (layer.outgoing && layer.incoming && layer.dissolve) {
                    image(*layer.incoming,3);
                    transition(first,second,static_cast<float>(layer.dissolve->progress(time)),
                               [&](unsigned& a,unsigned& b,float amount) {
                        pass(4,a,b,scratch,amount);
                        std::swap(a,scratch);
                    });
                }
                // The base layer's mode belongs to the track's terminal
                // dispatch. Applying it against the cleared track first
                // would discard masks and change non-commutative modes.
                if(!hasLocal)trackMerge=c.merge;
                pass(merge_dispatch(6,hasLocal?c.merge:Merge::over),first,track,scratch);
                hasLocal=true;
                std::swap(track,scratch);
            };
            if(targetNode && stop->clip) node.finish=[]{};
            else if(record && !restored && branch && node.ordinal+1==cut) node.finish=[&,flush] {
                flush();
                if(needed<=halo)vk.record_raw(branch.key,output,fullHeight*stride,depth,
                    outputRow*stride,(outputRow-row)*stride,outputRows*stride);
            };
            else if(record && save_prefix && !branch && node.ordinal+1==cut) node.finish=[&,flush] {
                flush();
                // Save only the valid interior of each strip. Subsequent
                // frames can request different strip sizes and halo rows.
                if(saved_rows!=outputRow || needed>halo)return;
                if(!vk.has_prefix() && !vk.make_prefix(stride*fullHeight,depth)) {
                    save_prefix=false;
                    return;
                }
                if(vk.transfer_prefix(output,false,stride*outputRow,stride*(outputRow-row),stride*outputRows))
                    saved_rows+=outputRows;
                else save_prefix=false;
            };
            else node.finish=flush;
        },restored?cut:0);
        if (!stop && folder.empty() && !scene.working.empty()) convert(output,scratch,work.space,work);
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
        const bool retain=sink && !work.capture && work.history_scope;
        vk.select_history_scope(retain ? work.history_scope : 0,retain ? scene.preview_coverage_epoch : 0);
        vk.shed_history_under_pressure();
        vk.beginFrame();
        if(resetGraph) {vk.drop_raw();resetGraph=false;}
        vk.begin_raw(work.display.replay || (scene.raw_graph && scene.preview_overlay_id.empty() &&
                     !scene.preview_overlay_mode),scene.available_bytes);
        if(vk.pressured()) width=0;
        const int format=scene.working.empty()?4:scene.profile(scene.bake_owner).depth;
        const bool eligible=scene.static_prefix && scene.static_prefix->tracks &&
            VkDeviceSize(scene.width)*scene.height*pixel_bytes(format)<=scene.available_bytes &&
            scene.static_prefix->covers(time,scene.frame_rate) && !work.display.replay &&
            scene.preview_overlay_id.empty() && !scene.preview_overlay_mode;
        if(!eligible || !saved_prefix || saved_prefix!=scene.static_prefix || width!=scene.width ||
           !vk.keep_prefix(VkDeviceSize(width)*scene.height*pixel_bytes(format),format)) {
            saved_prefix.reset();
            vk.drop_prefix();
        }
        saved_rows=0;reused_prefix=false;
        save_prefix=eligible && !saved_prefix;
        active=&scene;
        fullHeight=scene.height;
        references.clear();
        memo=!scene.placebo_finish;
        auto pure=[](const auto& effects){
            for(const auto& fx:effects) if(fx.enabled && fx.service.rfind("reamier.",0)!=0) return false;
            return true;
        };
        const bool bands=vk.raw_active() && !work.display.replay && raw::tiles(scene,time);
        bool local=(!sink || bands) && !scene.placebo_finish && scene.ocio_config.empty();
        auto bounded=[](const auto& effects){
            return std::all_of(effects.begin(),effects.end(),[](const auto& fx){
                const auto* spec=point_effect(fx.service);
                return !fx.enabled || (spec && !temporal_effect(spec->id)) || fx.service=="reamier.brightness" ||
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
        if(local && bands)
            step=std::min(step,std::max(1,std::min(256,fullHeight/4)));
        // A vertical still pan can borrow both full RAW planes. Keep the
        // strip plan if five working planes and an FP32 display do not fit.
        // Staging, alignment and shared-heap pressure can still force a retry.
        const int stripRows=step;
        const auto pixels=VkDeviceSize(scene.width)*fullHeight;
        bool fullEdit=sink && !rowLimit && bands && stripRows<fullHeight && scene.raw_graph->interactive &&
                      canvas_fits(scene.width,fullHeight,false) &&
                      can_reserve(5*pixels*pixel_bytes(format),16*pixels,vk.limit);
        if(fullEdit)step=fullHeight;
        assemble=sink && step<fullHeight;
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
            const auto hits=std::make_tuple(stats->raw_group_hits,stats->raw_stage_hits,
                                            stats->raw_tile_hits,reused_prefix);
            const auto discard_hits=[&] {
                std::tie(stats->raw_group_hits,stats->raw_stage_hits,stats->raw_tile_hits,reused_prefix)=hits;
            };
            record=true;
            try {
                nodes.clear(); timeCache.clear(); vectors.clear();
                prepare_canvas(scene.width,rows);
                const auto cost=std::uint64_t(width)*height*4;
                if(pair_frames(next && !work.capture,local && memo,outputRows==fullHeight,
                               permits_work(scene.available_bytes,0,cost,2*cost,vk.limit,vk.used()) &&
                               cost<=vk.limit/32 && !vk.pressured())){
                    // Submit A and immediately prepare B. A and B share one
                    // ordered queue and have separate host-visible outputs.
                    renderStrip(scene,time,decode,callback,sink,result,true);
                    nodes.clear(); timeCache.clear(); vectors.clear();
                    try {
                        Frame other{width,height,std::vector<std::uint8_t>(cost)};
                        // A failed speculative submission can be abandoned.
                        // It may read committed data, but must not publish.
                        record=false;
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
                    perf::Scope readback(perf::Stage::gpu_readback_copy);
                    std::memcpy(result.rgba.data(),vk.data(204),cost);
                } else renderStrip(scene,time,decode,callback,sink,result);
                if(!nodes.empty() || !timeCache.empty() || !vectors.empty() || visibleGuide) vk.releaseNodes();
                if(needed>halo){
                    discard_hits();
                    vk.retry_raw_rows(outputRow,width);
                    saved_rows=outputRow;
                    halo=needed;
                    continue;
                }
                vk.nextTile();
                outputRow+=outputRows;
            } catch(const GpuCapacity&){
                discard_hits();
                if(fullEdit || assemble || vk.has_prefix() || vk.has_raw()) {
                    // Retire optional storage before retrying. A failed
                    // full-plane edit returns to its original strip plan.
                    saved_prefix.reset();
                    save_prefix=false;
                    if(fullEdit) {
                        fullEdit=false;
                        assemble=true;
                        step=stripRows;outputRow=0;halo=0;
                    } else if(assemble) {
                        // Allocation pressure can invalidate the already
                        // copied bands. Restart the entire unpresented image.
                        assemble=false;
                        local=false;
                        step=fullHeight;outputRow=0;halo=0;
                    }
                    vk.retry();
                    vk.begin_raw(false,0);
                } else {
                    step=retry_rows(outputRows,local);
                    if(!step) throw;
                    vk.retry();
                }
                memo=false;
                width=0;
                uploaded={}; victim=0;
            }
        }
        // The normal frame submission has retired. Only a complete,
        // still-current image can become a source for a later request.
        if(save_prefix && saved_rows==fullHeight) {
            check_current(scene);
            saved_prefix=scene.static_prefix;
        }
        if(vk.has_raw()) {
            check_current(scene);
            vk.finish_raw();
        }
        if(reused_prefix)++stats->static_prefix_hits;
        return result;
    }
    void renderStrip(const Scene& scene,Time time,const DecodeClip& decode,const Bridge& callback,
                     const PreviewSink& sink,Frame& result,bool defer=false){
        bridge=&callback;
        struct Reset { const Bridge*& p; ~Reset(){p=nullptr;} } reset{bridge};
        visibleGuide=0;
        const bool packed=sink && vk.windowed && work.display.packed && !work.capture &&
            !defer && (assemble || (!row && height==fullHeight)) && scene.preview_overlay_id.empty() && !scene.preview_overlay_mode;
        directOutput=scrub_policy::direct_display(scene.playback_epoch!=0,packed,
            !assemble && !row && height==fullHeight,work.history_scope!=0,work.display.capture!=nullptr);
        const auto length=std::size_t(width)*(assemble?fullHeight:height)*4;
        const auto retain=[&](const void* data){
            auto* frame=work.display.capture;
            if(!packed || !frame)return;
            frame->width=width;frame->height=height;
            const auto* src=static_cast<const std::uint8_t*>(data);
            try {frame->rgba.assign(src,src+length);}
            catch(const std::bad_alloc&){frame->rgba.clear();}
        };
        if(const auto* cached=work.display.replay) {
            if(!packed || cached->width!=width || cached->height!=height || cached->rgba.size()!=length)
                throw RenderError(RenderErrorCode::invalid_scene,"Invalid display cache frame");
            check_current(scene);
            perf::Scope upload(perf::Stage::upload_cpu);
            vk.allocate(201,length,1);
            std::memcpy(vk.data(201),cached->rgba.data(),length);
            vk.uploaded();
            auto view=vk.preview(201);view.packed_rgba8=true;
            sink(view,width,height);
            return;
        }
        // No working-space operations are needed for this one opaque,
        // canvas-sized original. Keep the existing reservation, fence and
        // admission protocol. The packed buffer is never offered to history.
        if(sink && vk.windowed && !defer && !work.capture && !row && height==fullHeight) {
            const auto* enabled=std::getenv("REAMIER_VIEWER_PACKED_SDR");
            if(!enabled || std::string_view(enabled)!="0") {
                if(auto* clip=original::packed_clip(scene,time,work.history_scope!=0 && !packed)) {
                    auto image=decode(*clip,time);
                    if(image && original::packed_pixels(*image,width,height)) {
                        check_current(scene);
                        {
                            perf::Scope upload(perf::Stage::upload_cpu);
                            vk.allocate(201,image->rgba.size(),1);
                            std::memcpy(vk.data(201),image->rgba.data(),image->rgba.size());
                            vk.uploaded();
                        }
                        retain(image->rgba.data());
                        auto view=vk.preview(201);
                        view.packed_rgba8=true;
                        sink(view,width,height);
                        return;
                    }
                }
            }
        }
        p.managed=!scene.working.empty();
        int visits = 0;
        graphs.begin_frame(scene);
        requestedGuide=guide_mode(bool(sink) && !work.capture,!scene.preview_overlay_id.empty(),scene.preview_overlay_mode);
        guideTime=time;
        const auto tile=vk.raw_active() && outputRows<fullHeight?
            raw::tile(scene,time,outputRow,outputRows):raw::Node{};
        depth=p.managed?scene.profile(scene.bake_owner).depth:4;
        const auto stride=VkDeviceSize(width)*pixel_bytes(depth);
        const auto bytes=outputRows*stride;
        const auto offset=(outputRow-row)*stride;
        bool restored=false;
        if(tile && vk.raw_ready(tile.key,bytes,depth)) {
            clear(textures[0]);
            restored=vk.restore_raw(tile.key,textures[0],bytes,depth,0,offset,bytes);
            if(restored)++stats->raw_tile_hits;
        }
        if(!restored) {
            group(scene,time,decode,scene.bake_owner,"",0,visits);
            if(record && tile && needed<=halo)vk.record_raw(tile.key,textures[0],bytes,depth,0,offset,bytes);
        }
        depth=4;
        unsigned output = textures[0], scratch = textures[4];
        if(work.capture) {
            pass(1,output,0,200,1,4);
            vk.flush();
            if(needed<=halo) {
                auto pixels=static_cast<const float*>(vk.data(200));
                perf::Scope readback(perf::Stage::gpu_readback_copy);
                std::memcpy(work.capture->data()+std::size_t(outputRow)*width*4,
                            pixels+std::size_t(outputRow-row)*width*4,std::size_t(width)*outputRows*16);
            }
            return;
        }
        const int space=scene.profile(scene.bake_owner).space;
        const bool fused=fuse_output(p.managed,needs_view(space,1,automatic_view),scene.placebo_finish);
        if(p.managed && !fused) convert(output,scratch,space,{1,1});
        if(scene.placebo_finish){
            Effect finish;
            finish.id="output:placebo";
            finish.service="placebo.render";
            bridge_pass(output,time,&finish,1,{1,1});
        }
        // Explicit half-up byte quantization and canonical transparent pixels.
        p.in_space=space;
        p.parameter_span[2]=visibleGuide;
        p.parameter_span[3]=visibleGuide==6?guideId:0;
        const int format=sink && !packed?4:1;
        const auto displayStride=VkDeviceSize(width)*pixel_bytes(format);
        if(assemble)vk.allocate(201,displayStride*fullHeight,format);
        // A full transient playback frame has no CPU reader. Reuse the
        // device-local strip output as the actual presentation source, so
        // the final shader and the swapchain copy stay on the same heap.
        // A capture, band assembly and retained history still need slot 201.
        const unsigned display=directOutput?188:201;
        pass(fused?13:5,output,visibleGuide?177:0,assemble?188:defer?204:display,1,format);
        p.parameter_span[2]=p.parameter_span[3]=0;
        if(assemble) {
            if(needed<=halo)vk.append_display(outputRow*displayStride,(outputRow-row)*displayStride,
                                              outputRows*displayStride);
            if(needed>halo || outputRow+outputRows<fullHeight)return;
            height=fullHeight;
        }
        if(defer){ vk.submitBatch(); return; }
        if(sink && work.history_scope && !visibleGuide && width==scene.width && height==scene.height){
            check_current(scene);
            vk.stage_history(201,time,width,height,work.display.reserve_bytes);
        }
        vk.flush();
        if(sink && work.history_scope) {
            try {check_current(scene);}
            catch(...) {vk.finish_history(false);throw;}
            vk.finish_history(true);
        }

        if(direct_preview(bool(sink),true,true)){
            // The final pass has already quantized the display transform.
            // Read only the coherent mapped output after the existing fence.
            if(packed && work.display.capture)retain(vk.data(201));
            auto view=vk.preview(display);view.packed_rgba8=packed;
            sink(view,width,height);
            return;
        }
        if(needed>halo) return;
        auto* pixels=static_cast<const std::uint8_t*>(vk.data(201));
        perf::Scope readback(perf::Stage::gpu_readback_copy);
        std::memcpy(result.rgba.data()+std::size_t(outputRow)*width*4,
                    pixels+std::size_t(outputRow-row)*width*4,std::size_t(width)*outputRows*4);
    }
};
} // namespace

#if defined(REAMIER_GPU_TEST_HOOKS)
void inject_gpu_failure_for_testing(int passes_before_failure) { test_passes_until_failure = passes_before_failure; }
void hold_ram_fence_observation_for_testing(bool hold) noexcept {hold_ram_fence_probe.store(hold,std::memory_order_relaxed);}
#endif

bool warm_effect_cache() noexcept {
    try {
        const auto dir=std::getenv("REAMIER_KERNEL_CACHE");
        if(dir && !std::filesystem::u8path(dir).is_absolute())return false;
        for(bool force:{false,true}) {
            try {
                GpuInfo info;
                Compute vk;
                vk.initialize(info,force,force,false,{},true);
                return vk.warm_all();
            } catch(const std::exception&) {
                // Match the runtime's private software fallback on hosts without a hardware device.
            }
        }
    } catch(...) {}
    return false;
}

class GpuCompositor::Impl {
public:
    explicit Impl(GpuConfig config) {
        std::promise<void> initialized;
        auto ready = initialized.get_future();
        worker = std::thread([this, config=std::move(config), done = std::move(initialized)]() mutable {
            if(config.worker_start)config.worker_start();
            std::unique_ptr<Engine> engine;
            try {
                engine = std::make_unique<Engine>();
                engine->initialize(info,config);
            } catch (const std::exception& error) {
                info.error = error.what(); info.available = false; engine.reset();
            } catch (...) {
                info.error = "Unknown Vulkan initialization failure"; info.available = false; engine.reset();
            }
            done.set_value();
            if (!engine) return;
            for (;;) {
                std::function<void(Engine&)> job;
                std::optional<GpuRamOffer> optional;
                {
                    std::unique_lock<std::mutex> lock(mutex);
                    changed.wait(lock, [&] { return stopping || !jobs.empty() || ram_offer.has_value(); });
                    if (stopping && jobs.empty()) break;
                    if(!jobs.empty()) {
                        ram_offer.reset(); // an unsubmitted capture must not crowd demand
                        job=std::move(jobs.front());jobs.pop_front();
                    } else optional=std::exchange(ram_offer,std::nullopt);
                }
                if(job) job(*engine);
                else if(optional) engine->vk.offer_ram(*optional);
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
        auto* request_trace=perf::current;
        auto task = std::make_shared<std::packaged_task<Frame(Engine&)>>(
            [&,request_trace](Engine& engine) {
                perf::Binding bind(request_trace);
                perf::Scope render_cpu_wall(perf::Stage::compose_gpu_host);
                if(invalidate_prefix.exchange(false)){engine.saved_prefix.reset();engine.resetGraph=true;}
                return engine.render(scene, time, decode,callback,sink,following,next,dispatch);
            });
        auto result = task->get_future();
        { std::lock_guard<std::mutex> lock(mutex); jobs.emplace_back([task](Engine& engine) { (*task)(engine); }); }
        changed.notify_one();
        return result.get();
    }
    GpuReplay replay(std::uint64_t scope,Time time,int w,int h,std::uint64_t coverage) {
        if(!info.available) return {};
        auto task=std::make_shared<std::packaged_task<GpuReplay(Engine&)>>(
            [=](Engine& engine){return engine.vk.replay_history(scope,time,w,h,coverage);});
        auto result=task->get_future();
        { std::lock_guard<std::mutex> lock(mutex);jobs.emplace_back([task](Engine& e){(*task)(e);}); }
        changed.notify_one();
        return result.get();
    }
    void offer_ram(GpuRamOffer offer) {
        {
            std::unique_lock<std::mutex> lock(mutex,std::try_to_lock);
            if(!lock || stopping || !jobs.empty() || ram_offer) return;
            ram_offer=offer;
        }
        changed.notify_one();
    }
    std::atomic<bool> invalidate_prefix{false};
    GpuInfo info;
    std::thread worker;
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::function<void(Engine&)>> jobs;
    std::optional<GpuRamOffer> ram_offer;
    bool stopping = false;
};

GpuCompositor::GpuCompositor(GpuConfig config) : impl_(std::make_unique<Impl>(std::move(config))) {}
GpuCompositor::~GpuCompositor() = default;
const GpuInfo& GpuCompositor::info() const noexcept { return impl_->info; }
void GpuCompositor::clear_static_prefix() noexcept {impl_->invalidate_prefix.store(true);}
GpuReplay GpuCompositor::replay(std::uint64_t scope,Time time,int w,int h,std::uint64_t coverage) {
    return impl_->replay(scope,time,w,h,coverage);
}
void GpuCompositor::offer_ram(GpuRamOffer offer) {impl_->offer_ram(offer);}
Frame GpuCompositor::render(const Scene& scene, Time time, const DecodeClip& decode,const Bridge& callback,const PreviewSink& sink,Time following,Frame* next,GpuWork dispatch) { return impl_->render(scene, time, decode,callback,sink,following,next,dispatch); }
} // namespace reamier::detail
