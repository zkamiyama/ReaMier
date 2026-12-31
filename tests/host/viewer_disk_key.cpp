// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer.hpp"
#include "viewer_disk_key.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace reamier;
struct Request {
    std::shared_ptr<host::PreparedProject> snap;
    RendererOptions options;
    rv::Settings settings;
    rv::Target target{};
    bool idle_cpu=false;
};
void require(bool condition,const char* message) {
    if(!condition)throw std::runtime_error(message);
}
Request sample() {
    Request w{};
    w.snap=std::make_shared<host::PreparedProject>();
    auto& scene=w.snap->scene;
    scene.width=1920;scene.height=1080;scene.frame_rate={30000,1001};
    w.target.w=640;w.target.h=360;
    Clip c;
    c.id="layer";c.take_id="take";c.participant_id="participant";
    c.kind=LayerKind::solid;c.source_id="solid";c.range={0,8};
    c.effects={Effect{"gain","reamier.brightness",true,{{"amount",.5}}, {}}};
    VideoTrack track;track.id="video";track.clips.push_back(c);
    scene.tracks.push_back(track);
    host::SampledParameter curve;
    curve.effect_id="gain";curve.parameter_id="amount";
    curve.values=std::make_shared<const std::vector<double>>(std::initializer_list<double>{.2,.4});
    w.snap->automation.push_back(curve);
    return w;
}
}
int main() {
    auto w=sample();
    auto key=[](const Request& r){return rv::disk::key(r,{},false,r.target.w,r.target.h);};
    const auto base=key(w);
    require(base.size()==64 && base.find_first_not_of("0123456789abcdef")==std::string::npos,"closed scene");
    auto restart=sample();
    restart.snap->revision=1234;
    restart.settings.colorRevision=77;
    restart.target.canvas=999;
    restart.options.disk_bytes=1ULL<<30;
    require(key(restart)==base,"transient revision, canvas or budget leaked into key");
    auto changed=[&](const char* name,const auto& edit) {
        auto b=sample();
        edit(b,b.snap->scene.tracks.front().clips.front());
        const auto other=key(b);
        require(!other.empty() && other!=base,name);
    };
    changed("layer mode",[](auto&,auto& c){c.merge=Merge::screen;});
    changed("opacity",[](auto&,auto& c){c.opacity=.9;});
    changed("effect",[](auto&,auto& c){c.effects[0].parameters["amount"]=.51;});
    changed("affine",[](auto&,auto& c){c.effects[0].affine[4]=.25;});
    changed("range",[](auto&,auto& c){c.range.end={809,100};});
    changed("stretch",[](auto&,auto& c){c.mapping.markers.push_back({1,2,.1});});
    changed("parent",[](auto&,auto& c){c.parent_keys[.25]=identity_affine;});
    changed("profile",[](auto& r,auto&){r.snap->scene.working[""]={3,2};});
    changed("fps",[](auto& r,auto&){r.snap->scene.frame_rate=30;});
    changed("backend",[](auto& r,auto&){r.options.backend=RenderBackend::gpu;});
    changed("viewer resolution",[](auto& r,auto&){r.settings.resolution=2;});
    changed("transparency",[](auto& r,auto&){r.settings.checker=true;});
    changed("exposure",[](auto& r,auto&){r.settings.exposure=-1;});
    changed("CPU canvas",[](auto& r,auto&){r.target.w++;});
    changed("automation samples",[](auto& r,auto&){
        r.snap->automation[0].values=std::make_shared<const std::vector<double>>(2,.2);
    });
    auto large=sample();
    large.snap->automation[0].values=std::make_shared<const std::vector<double>>(100000,.3);
    unsigned polls=0;
    require(rv::disk::key(large,{},false,640,360,[&]{return ++polls<3;}).empty() && polls==3,
            "idle permit expired during large key");
    require(rv::disk::key(w,{},true,640,360)!=base,"canvas and RGBA8 alias");
    auto a=sample(),b=sample();
    a.snap->scene.tracks[0].clips[0].id="ab";a.snap->scene.tracks[0].clips[0].take_id="c";
    b.snap->scene.tracks[0].clips[0].id="a";b.snap->scene.tracks[0].clips[0].take_id="bc";
    require(key(a)!=key(b),"string boundaries");
    w.snap->scene.tracks[0].clips[0].effects[0].service="external";
    require(key(w).empty(),"unversioned effect");
    w=sample();w.snap->scene.ocio_config="external.ocio";
    require(key(w).empty(),"external display transform");
    w=sample();w.snap->preview_bake=[](const Clip&,Time,int&,int&){return std::vector<std::uint8_t>{};};
    require(key(w).empty(),"external bake");
    w=sample();w.settings.mode=2;
    require(key(w).empty(),"transient A/B comparison");

    w=sample();
    auto& scene=w.snap->scene;
    MediaAsset m;m.direct_original=true;m.is_still_image=true;m.width=m.height=16;
    m.id="original";m.original_file_identity="file-1";m.path="/tmp/source.png";
    scene.media={m};
    auto& c=scene.tracks[0].clips[0];c.kind=LayerKind::media;c.source_id=m.id;
    std::vector<rv::resident::Source> stamps{{10,20,30,40,50,60}};
    auto media=[&]{return rv::disk::key(w,stamps,true,scene.width,scene.height);};
    const auto before=media();
    require(!before.empty() && key(w).empty(),"missing source proof");
    w.target.w+=30;
    require(media()==before,"window-only change invalidated full-resolution surface");
    ++stamps[0].index;
    require(media()!=before,"replaced file, same timestamps");
    --stamps[0].index;
    ++stamps[0].changed;
    require(media()!=before,"in-place rewrite, same mtime and size");
    --stamps[0].changed;
    scene.media[0].original_rotation=1;
    require(media()!=before,"source interpretation");
    scene.media[0].verified_size=stamps[0].bytes+1;
    require(media().empty(),"source size disagrees with the inspected asset");
    scene.media[0].verified_size=stamps[0].bytes;
    scene.media[0].verified_mtime=stamps[0].verified-1;
    require(media().empty(),"source timestamp disagrees with the inspected asset");
    scene.media[0].verified_mtime=stamps[0].verified;
    require(!media().empty(),"consistent inspected source");
    std::cout<<"Viewer display cache keys: reopened state, edits, closed dependencies and external stamps passed\n";
}
