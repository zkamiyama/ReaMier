// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/static_preview.hpp"
#include "reamier/raw_inputs.hpp"
#include "reamier/renderer.hpp"
#include "reamier/vulkan_heap_quota.hpp"
#include <cstring>
namespace rv {
// Exercise the working surface before any display transform, using a short
// final strip and different vertical halos above and below the cache cut.
inline void rawTiles() {
    using namespace reamier;
    RendererOptions options;
    options.backend=RenderBackend::gpu;
    options.software_only=options.allow_software_vulkan=true;
    options.tile_rows=5;
    options.viewer_surface=true;
    options.preview_quota=std::make_shared<preview_ram::Quota>();
    options.preview_quota->configure(32*preview_ram::MiB,false);
    options.heap_quota=std::make_shared<gpu_memory::Pool>();
    Renderer cold(options),warm(options);
    Scene scene;scene.width=24;scene.height=17;scene.frame_rate=30;
    const auto solid=[](const std::string& id,unsigned rgb) {
        Clip c;c.id=c.take_id=c.participant_id=id;c.range={0,1};c.kind=LayerKind::solid;c.rgb=rgb;
        VideoTrack t;t.id=id+"-track";t.clips={c};return t;
    };
    scene.tracks={solid("front",0x1ec641),solid("middle",0xff6f31),solid("back",0x456789)};
    auto& top=scene.tracks[0].clips[0];
    top.fade_in=TimeRange{0,1};
    top.effects={Effect{"move","reamier.transform",true,{{"translate_y",1}}, {}}};
    auto& middle=scene.tracks[1].clips[0];
    middle.opacity=.73;
    middle.effects={Effect{"offset","reamier.transform",true,{{"translate_y",3}}, {}},
                    Effect{"gain","reamier.brightness",true,{{"gain",3.5}}, {}}};
    std::uint64_t hits=0;
    const auto check=[&](int frame,bool reused) {
        std::vector<float> expected,actual;
        Scene reference=scene;reference.static_prefix.reset();
        reference.capture=[&](auto p){expected=std::move(p);};
        scene.capture=[&](auto p){actual=std::move(p);};
        cold.render_frame(reference,frame);
        warm.render_frame(scene,frame);
        scene.capture={};
        const auto d=warm.diagnostics();
        hits+=reused;
        if(d.active_backend!="vulkan-software" || d.gpu_tiles!=4 || d.gpu_static_prefix_hits!=hits ||
           (reused && d.gpu_dispatches>=cold.diagnostics().gpu_dispatches) ||
           actual.size()!=24*17*4 || actual.size()!=expected.size() ||
           std::memcmp(actual.data(),expected.data(),actual.size()*sizeof(float))!=0)
            throw std::runtime_error("Static working-space strip mismatch at depth "+
                std::to_string(scene.profile("").depth)+" frame "+std::to_string(frame));
    };
    for(int depth=1;depth<=4;++depth) {
        scene.working[""]={depth,2};
        scene.static_prefix=std::make_shared<const static_preview::Prefix>(static_preview::Prefix{0,20,2});
        check(0,false);check(13,true);check(2,true);
    }
    warm.clear_cache();
    check(1,false);check(19,true);check(20,false);
    options.preview_quota->configure(0,false);
    check(4,false);check(5,false);
    options.preview_quota->configure(32*preview_ram::MiB,false);
    // A moving middle track must not prevent caching either a heavy
    // background or a separately blended foreground folder. Compare the
    // internal RAW output as well as the export path with a cold renderer.
    auto base=solid("base",0x572d8a),moving=solid("moving",0x7ad428),logo=solid("logo",0xced185);
    const Effect blur{"soft","reamier.gaussian_blur",true,{{"radius",2},{"sigma",1.35}},{}};
    base.clips[0].effects={blur};
    moving.clips[0].fade_in=TimeRange{0,1};
    logo.clips[0].effects={Effect{"shade","reamier.vignette",true,{},{}}};
    VideoTrack folder;folder.id="logo-group";folder.opacity=.45;
    logo.folder=folder.id;
    Scene test;test.width=24;test.height=17;test.frame_rate=30;test.working[""]={4,2};
    test.tracks={folder,logo,moving,base};
    test.raw_graph=std::make_shared<raw::Graph>();
    auto measure=[&](int index,const char* label) {
        auto control=test;control.raw_graph.reset();
        std::vector<float> data,ref;
        test.capture=[&](auto p){data=std::move(p);};
        control.capture=[&](auto p){ref=std::move(p);};
        warm.render_frame(test,index);cold.render_frame(control,index);test.capture={};control.capture={};
        auto d=warm.diagnostics();
        if(d.active_backend!="vulkan-software" || data.size()!=24*17*4 || ref.size()!=data.size() ||
           std::memcmp(data.data(),ref.data(),ref.size()*sizeof(float))!=0 ||
           warm.render_frame(test,index).rgba!=cold.render_frame(control,index).rgba)
            throw std::runtime_error(std::string("Changed RAW or export pixels: ")+label);
        return d;
    };
    measure(0,"first");auto before=warm.diagnostics();
    auto held=measure(4,"two groups");
    if(held.gpu_dispatches>=cold.diagnostics().gpu_dispatches || held.raw_group_hits<before.raw_group_hits+2*held.gpu_tiles)
        throw std::runtime_error("Unrelated static RAW groups both recomputed");
    test.tracks.back().clips[0].rgb=0xf115a7;before=warm.diagnostics();
    auto edited=measure(5,"edit background");
    if(edited.raw_group_hits!=before.raw_group_hits+edited.gpu_tiles)
        throw std::runtime_error("Unrelated RAW folder invalidated by a background edit");
    test.tracks.back()=base;before=warm.diagnostics();
    if(measure(6,"undo background").raw_group_hits<before.raw_group_hits+2*held.gpu_tiles)
        throw std::runtime_error("Old dependency keys failed to survive undo");
    test.tracks={moving};auto& clip=test.tracks.front().clips.front();
    clip.effects={blur,Effect{"move","reamier.transform",true,{{"translate_y",1}}, {}}};
    measure(1,"blur");clip.effects.back().parameters["translate_y"]=3;
    before=warm.diagnostics();auto blurred=measure(2,"changed transform");
    if(blurred.gpu_dispatches>=cold.diagnostics().gpu_dispatches || blurred.raw_stage_hits<=before.raw_stage_hits)
        throw std::runtime_error("RAW blur recomputed across a transform edit");
    clip.effects={blur,Effect{"echo","reamier.frame_hold",true,{{"frame",1}}, {}}};
    measure(3,"temporal");before=warm.diagnostics();
    if(measure(5,"temporal through a seek").raw_stage_hits<before.raw_stage_hits+2)
        throw std::runtime_error("Temporal consumer and referenced input failed to share RAW");
    auto child=base;child.clips.front().owner="nested";
    auto instance=moving;instance.clips.front().kind=LayerKind::composition;
    instance.clips.front().source_id="nested";instance.clips.front().composition_length=1;
    test.tracks={instance,child};test.working["nested"]={3,2};
    measure(3,"precomp");before=warm.diagnostics();
    if(measure(8,"precomp parent fade").raw_group_hits<=before.raw_group_hits)
        throw std::runtime_error("RAW child composition not reused");
    test.working.erase("nested");test.tracks={solid("moving-logo",0xeba876),solid("backdrop",0x27762c)};
    auto& topFx=test.tracks[0].clips.front().effects;
    topFx={Effect{"move","reamier.transform",true,{{"translate_y",13}}, {}}};
    measure(0,"first strip");
    const auto native=[&](int index) {
        Frame generated;
        test.snapshot=std::make_shared<const int>(index);
        auto submitted=warm.complete_preview(test,reamier::Time(index,30),1,false,
                                             {nullptr,&generated,true,true});
        auto reference=test;reference.raw_graph.reset();
        if(!submitted || generated.rgba.size()!=24*17*4 ||
           generated.rgba!=cold.render_frame(reference,index).rgba)
            throw std::runtime_error("Native Vulkan strip assembly changed pixels");
        return generated.rgba;
    };
    auto previous=native(0);
    before=warm.diagnostics();
    topFx.front().parameters["translate_y"]=11;
    if(native(1)==previous || warm.diagnostics().raw_tile_hits<=before.raw_tile_hits)
        throw std::runtime_error("Native Viewer failed to reuse clean rows around a changing image");
    before=warm.diagnostics();
    if(measure(1,"translated strip").raw_tile_hits<=before.raw_tile_hits)
        throw std::runtime_error("Clean RAW strip not reused");
    test.tracks={base};test.snapshot.reset();
    test.available_bytes=8192; // 6528 bytes per aligned image. At most one can fit.
    measure(0,"small allowance");
    test.tracks[0].clips[0].rgb=0x334455;
    measure(1,"evict background");
    test.tracks={base};before=warm.diagnostics();
    if(measure(2,"restore evicted background").raw_group_hits!=before.raw_group_hits ||
       warm.diagnostics().raw_group_hits<=before.raw_group_hits ||
       options.preview_quota->used(preview_ram::Tier::scratch)>test.available_bytes)
        throw std::runtime_error("Vulkan RAW LRU did not evict or charge correctly");
    options.preview_quota->configure(0,false);
    measure(2,"disabled");
    if(options.preview_quota->used(preview_ram::Tier::scratch))
        throw std::runtime_error("Disabled Vulkan RAW graph retained storage");
}
}
