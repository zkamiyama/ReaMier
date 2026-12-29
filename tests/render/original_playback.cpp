// SPDX-License-Identifier: GPL-3.0-or-later
#include "original_playback.hpp"
#include "packed_preview.hpp"
#include <iostream>
#include <future>
#include <fstream>
#include <filesystem>
using namespace reamier;
using namespace reamier::original;
using namespace std::chrono_literals;
namespace fs=std::filesystem;
static void check(bool ok,const char* message) {
    if(!ok) throw std::runtime_error(message);
}
template<class Predicate> static void eventually(Predicate success) {
    const auto deadline=std::chrono::steady_clock::now()+3s;
    while(!success()) {
        check(std::chrono::steady_clock::now()<deadline,"Playback worker did not make progress");
        std::this_thread::sleep_for(1ms);
    }
}
int main() try {
    auto path=fs::absolute("playback-identity-fixture.bin");
    struct Clean { fs::path path; ~Clean(){std::error_code ec;fs::remove(path,ec);} } clean{path};
    std::ofstream(path)<<"one";
    Scene scene; scene.frame_rate=30;scene.snapshot=std::make_shared<int>(1);
    auto clock=std::make_shared<std::atomic<std::uint64_t>>(1);
    scene.playback_clock=clock; scene.playback_epoch=1;
    MediaAsset a; a.path=path.u8string();a.id="m"; a.width=16; a.height=8;
    a.direct_original=true;a.original_file_identity=*file_identity(a.path);scene.media={a};
    Clip c;c.kind=LayerKind::media;c.source_id=a.id;c.range={0,4};
    VideoTrack track;track.clips={c};scene.tracks={track};
    {
        auto single=scene;single.width=16;single.height=8;
        auto plain=[&] {return packed_clip(single,Time(0),false)!=nullptr;};
        auto& root=single.tracks.front();
        auto& video=root.clips.front();
        check(plain() && !packed_clip(single,Time(0),true),"Plain Viewer vs retained history");
        video.opacity=.5;check(!plain(),"Opacity bypassed");video.opacity=1;
        video.fade_in=TimeRange{0,1};check(!plain(),"Fade bypassed");video.fade_in.reset();
        root.effects.emplace_back();check(!plain(),"Track effect bypassed");root.effects.clear();
        video.effects.emplace_back();check(!plain(),"Clip effect bypassed");video.effects.clear();
        video.parent="p";check(!plain(),"Parent bypassed");video.parent.clear();
        single.preview_overlay_mode=1;check(!plain(),"Overlay bypassed");single.preview_overlay_mode=0;
        single.working[""]={4,2};check(!plain(),"Linear working space bypassed");single.working.clear();
        single.ocio_config="view";check(!plain(),"OCIO bypassed");single.ocio_config.clear();
        single.width=32;check(!plain(),"Fit bypassed");single.width=16;
        single.playback_epoch=0;check(!plain(),"Stopped frame bypassed");single.playback_epoch=1;
        check(plain(),"Neutral frame rejected after undo");
        single.tracks.emplace_back();check(!plain(),"Multiple tracks bypassed");
        DecodedFrame frame;frame.width=16;frame.height=8;frame.rgba.assign(16*8*4,255);
        frame.rgba.front()=5;check(packed_pixels(frame,16,8),"Opaque source rejected");
        frame.rgba.back()=254;check(!packed_pixels(frame,16,8),"Translucent source bypassed");
        frame.rgba.pop_back();check(!packed_pixels(frame,16,8),"Short source bypassed");
    }
    const auto cost=16*8*4+64;
    auto quota=std::make_shared<preview_ram::Quota>();
    quota->configure(cost*6,false);
    auto usage=[&]{return quota->used(preview_ram::Tier::history);};
    std::atomic<int> calls{0};
    std::atomic<bool> blocked{false},observed{false},superseded{false};
    const auto caller=std::this_thread::get_id();
    Playback buffer([&](const MediaAsset&,Time time,Cancel cancel) {
        ++calls;
        check(std::this_thread::get_id()!=caller,"Ran on the consumer");
        if(blocked) {
            observed=true;
            while(blocked && !cancel())std::this_thread::sleep_for(1ms);
            if(cancel())superseded=true;
        }
        auto image=std::make_shared<DecodedFrame>();
        image->width=16;image->height=8;
        image->rgba.resize(512,static_cast<std::uint8_t>((time*Time(30)).floor()));
        return image;
    },quota,512ULL<<20);
    auto get=[&](int i) {return buffer.take(scene,a,Time(i,30));};
    buffer.plan(scene,Time(0));
    eventually([&]{return buffer.stats().ready==6;});
    check(calls==6 && usage()==6*cost,"Frame or byte cap");
    check(!get(20),"Wrong PTS admitted");
    auto first=get(0);
    check(first && first->rgba.front()==0 && buffer.stats().hits==1,"No asynchronous result");
    buffer.plan(scene,Time(1,30));
    check(get(1)->rgba.front()==1 && calls==6,"Held frame evaded the shared quota");
    first.reset();
    buffer.plan(scene,Time(2,30));
    eventually([&]{return buffer.stats().ready==6;});
    check(calls==8,"Overlapping window decoded twice");
    scene.snapshot=std::make_shared<int>(2);
    check(!get(2),"Old snapshot delivered");
    buffer.clear();
    eventually([&]{return !usage();});
    blocked=true;
    buffer.plan(scene,Time(0));
    eventually([&]{return observed.load();});
    ++*clock; scene.playback_epoch=2;
    eventually([&]{return superseded.load();});
    blocked=false;
    check(!get(0),"Invalidated decode published");
    buffer.plan(scene,Time(2));
    check(get(60)->rgba.front()==60,"Seek did not prioritize exact demand");
    std::ofstream(path,std::ios::app)<<"replaced";
    check(!get(60),"Stale file delivered");
    buffer.clear();
    eventually([&]{return !usage();});
    a.original_file_identity=*file_identity(a.path);scene.media={a};
    quota->configure(0,false);
    buffer.plan(scene,Time(0));
    check(!get(0) && !usage(),"Zero budget did not disable lookahead");
    quota->configure(6*cost,false);
    scene.tracks[0].clips[0].range.end=Time(2,30);
    scene.tracks[0].clips[0].mapping.source_origin=Time(1);
    buffer.plan(scene,Time(0));
    eventually([&]{return buffer.stats().ready==2;});
    check(!get(0) && get(30)->rgba.front()==30 && !get(32),"Trim boundary or mapping");
    buffer.plan(scene,Time(1,30));
    auto tail=get(31);
    check(tail && tail->rgba.front()==31,"Discarded an exact buffered frame at the trim end");
    tail.reset();
    scene.playback_epoch=0; buffer.plan(scene,Time(0));
    eventually([&]{return !usage();});
    check(!get(30),"Stop retained a speculative result");
    scene.playback_epoch=2;
    scene.tracks[0].clips[0].range.end=Time(4);
    scene.tracks[0].clips[0].mapping.source_origin=0;
    // A fast transport can skip a late frame without changing epoch. Finish
    // that packet on the same cursor, never publish it as the new target.
    blocked=true;observed=false;superseded=false;
    buffer.plan(scene,Time(0));
    eventually([&]{return observed.load();});
    buffer.plan(scene,Time(2,30));
    blocked=false;
    auto current=get(2);
    check(current && current->rgba.front()==2 && !superseded,"Dropped tick flushed the active decoder");
    current.reset();
    quota->configure(0,false);
    eventually([&]{return !usage();});
    check(!get(2),"Over-budget frame survived pressure");
    std::cout<<"Async original frames: exact, bounded, held, superseded, stopped, replaced and trimmed\n";
} catch(const std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}
