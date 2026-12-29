// SPDX-License-Identifier: GPL-3.0-or-later
// Run with --hardware to require a physical Vulkan device, without falling
// back to a software implementation or accepting a CPU comparison instead.
#include "reamier/raw_inputs.hpp"
#include "reamier/renderer.hpp"
#include "reamier/vulkan_heap_quota.hpp"
#include <cstring>
#include <iostream>
#include <stdexcept>

using namespace reamier;

static VideoTrack plane(const std::string& id,unsigned rgb) {
    Clip c;c.id=c.take_id=c.participant_id=id;c.range={0,2};c.kind=LayerKind::solid;c.rgb=rgb;
    VideoTrack tr;tr.id=id+"-track";tr.clips={c};return tr;
}
static void require(bool ok,const std::string& message) {
    if(!ok)throw std::runtime_error(message);
}
static void run(const std::string& mode,bool uhd) {
    RendererOptions opt;
    opt.backend=mode=="--cpu"?RenderBackend::cpu:RenderBackend::gpu;
    opt.allow_software_vulkan=opt.software_only=mode=="--software";
    if(mode=="--cpu") {opt.tile_rows=16;opt.parallel_bytes=0;}
    opt.preview_quota=std::make_shared<preview_ram::Quota>();
    opt.preview_quota->configure(512u<<20,false);
    opt.heap_quota=std::make_shared<gpu_memory::Pool>();
    Renderer reference(opt),cached(opt);
    Scene s;s.width=96;s.height=67;s.frame_rate=30;s.working[""]={4,2};
    int compared=0;
    std::uint64_t pixels=0;
    const auto expectBackend=[&](const Renderer& r) {
        const auto d=r.diagnostics();
        require(d.active_backend==(mode=="--hardware"?"vulkan-hardware":
                mode=="--software"?"vulkan-software":"cpu"),"Unexpected backend "+d.active_backend+" "+d.fallback_reason);
    };
    const auto compare=[&](int index,const char* what) {
        Scene on=s,off=s;
        on.raw_graph=std::make_shared<const raw::Graph>();
        off.raw_graph.reset();off.static_prefix.reset();
        const auto count=std::size_t(s.width)*s.height*4;
        std::vector<float> a,b;
        on.capture=[&](auto p){a=std::move(p);};
        off.capture=[&](auto p){b=std::move(p);};
        reference.render_frame(off,index);expectBackend(reference);
        cached.render_frame(on,index);expectBackend(cached);
        require(a.size()==count && b.size()==count && !std::memcmp(a.data(),b.data(),count*sizeof(float)),
                std::string(what)+" RAW bytes differ");
        const auto hits=cached.diagnostics();
        on.capture={};off.capture={};
        auto f=reference.render_frame(off,index);expectBackend(reference);
        auto g=cached.render_frame(on,index);expectBackend(cached);
        require(f.rgba.size()==count && f.rgba==g.rgba,std::string(what)+" export bytes differ");
        auto cold=reference.diagnostics();
        require(!(cold.raw_stage_hits || cold.raw_group_hits || cold.raw_tile_hits ||
                  cold.static_prefix_hits || cold.gpu_static_prefix_hits),"Reference was cached");
        ++compared;pixels+=count/4;
        return hits;
    };
    const Effect blur{"blur","reamier.gaussian_blur",true,{{"radius",3},{"sigma",1.25}},{}};
    Effect pan{"move","reamier.transform",true,{{"translate_y",3}},{}};
    auto base=plane("base",0xc85b6f),movie=plane("moving",0x321393),logo=plane("logo",0x931856);
    base.clips[0].effects={Effect{"gain","reamier.brightness",true,{{"gain",3.5}}, {}}};
    movie.clips[0].fade_in=TimeRange{0,1};
    VideoTrack folder;folder.id="logo-group";folder.opacity=.45;
    logo.folder=folder.id;
    for(int depth:{1,2,3,4}) {
        s.working[""]={depth,2};
        s.tracks={folder,logo,movie,base};
        compare(0,"groups");
        auto before=cached.diagnostics();
        auto d=compare(14,"groups");
        require(d.raw_group_hits>=before.raw_group_hits+2,"Independent groups not retained");
        s.tracks[1].clips.front().rgb^=0x55ff;
        compare(18,"edit");s.tracks[1]=logo;compare(5,"undo");
        s.tracks={movie,base};
        auto& fx=s.tracks[0].clips[0].effects;
        fx={blur,pan};compare(0,"blur");
        fx.back().parameters["translate_y"]=-2.5;
        before=cached.diagnostics();
        require(compare(9,"motion").raw_stage_hits>before.raw_stage_hits,"FX prefix was not reused");
        fx.back()={"time","reamier.frame_hold",true,{{"frame",1},{"mix",.7}},{}};
        compare(7,"time");compare(2,"time seek");
        auto child=base;child.clips[0].owner="nested";child.clips[0].opacity=.67;
        auto parent=movie;auto& c=parent.clips[0];
        c.kind=LayerKind::composition;c.source_id="nested";c.composition_length=1;
        s.tracks={parent,child};compare(2,"child");compare(6,"parent fade");
        auto another=plane("second",0);
        another.clips.front().kind=LayerKind::composition;
        another.clips.front().source_id="nested";another.clips.front().composition_length=1;
        s.tracks.insert(s.tracks.begin(),another);
        compare(6,"second child instance");compare(3,"shared child reverse");
        s.tracks={plane("adjust",0),base};
        auto& adj=s.tracks[0].clips[0];adj.kind=LayerKind::adjustment;adj.mask_transform=true;
        adj.effects={pan,Effect{"adjust-gain","reamier.brightness",true,{{"gain",.25}}, {}}};
        compare(1,"mask");
        adj.effects.insert(adj.effects.begin(),Effect{"disabled","reamier.brightness",false,{},{}});
        compare(1,"mask position");
        s.tracks={plane("cursor",0x516289),plane("back",0xe7a761)};
        auto& move=s.tracks.front().clips[0].effects;move={pan};move[0].parameters["translate_y"]=49;
        compare(0,"tile");before=cached.diagnostics();
        move[0].parameters["translate_y"]=44;
        const auto strips=compare(1,"moved tile");
        require(strips.raw_tile_hits>before.raw_tile_hits,"No clean strips");
        move[0].parameters["translate_y"]=-33.25;compare(2,"crossing");
    }
    if(uhd) {
        cached.clear_cache();
        s.width=3840;s.height=2160;s.tracks={folder,logo,movie,base};
        if(mode=="--cpu")s.tracks={movie,base}; // one FP32 plane fits in 128 MiB
        compare(1,"UHD");const auto before=cached.diagnostics();
        require(compare(8,"UHD hit").raw_group_hits>before.raw_group_hits,"UHD RAW missed");
    }
    const auto d=cached.diagnostics();
    std::cout<<d.active_backend<<" device="<<d.vk_renderer<<" comparisons="<<compared
             <<" pixels_per_path="<<pixels<<" RAW_differences=0 export_differences=0"
             <<" groups="<<d.raw_group_hits<<" stages="<<d.raw_stage_hits<<" strips="<<d.raw_tile_hits<<'\n';
}
int main(int argc,char** argv) {
    try {
        const std::string mode=argc>1?argv[1]:"--cpu";
        if(mode!="--hardware" && mode!="--cpu" && mode!="--software")return 2;
        run(mode,argc>2 && std::string(argv[2])=="--uhd");
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
