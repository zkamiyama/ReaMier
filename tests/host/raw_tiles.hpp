// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/static_preview.hpp"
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
}
}
