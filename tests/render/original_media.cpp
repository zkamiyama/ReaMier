// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/original_media.hpp"
#include "../../src/host/viewer_resident_sources.hpp"
#ifdef _WIN32
#include "windows_runtime.hpp"
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <thread>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
#include <stdexcept>

namespace fs=std::filesystem;
using namespace reamier;
void require(bool ok,const char* why){ if(!ok) throw std::runtime_error(why); }
template<class Image> char color(const Image& frame) {
    auto p=frame.rgba.data()+4*((frame.height/2)*frame.width+frame.width/2);
    if(p[0]>180 && p[1]>180 && p[2]<60) return 'Y';
    if(p[0]>180 && p[1]<70 && p[2]<70) return 'R';
    if(p[1]>110 && p[0]<70 && p[2]<70) return 'G';
    if(p[2]>180 && p[0]<70 && p[1]<70) return 'B';
    return '?';
}
void test_parallel_reader(const fs::path& root) {
    const auto a=original::inspect((root/"distant.mp4").u8string()).asset;
    original::Reader serial(a,{},false,1), fast(a,{},false,4);
    std::vector<std::vector<std::uint8_t>> reference;
    for(int i=0;i<100;++i) {
        auto frame=serial.sample(Time(i,30));
        require(bool(frame),"Missing serial reference frame");
        reference.push_back(frame->rgba);
    }
    auto first=fast.sample(Time(0));
    auto token=first->sample_token;
    auto compare=[&](int i){
        auto image=fast.sample(Time(i,30));
        require(image && image->rgba==reference[i],"Threaded conversion/seek changed presentation bytes");
        if(i) require(image->sample_token!=token,"New pixels inherited a live upload token");
        return image;
    };
    for(int i=1;i<44;++i) compare(i);
    // The first reverse request promotes subsequent native interval retention.
    compare(42);
    for(int i=44;i<80;++i) compare(i);
    auto work=fast.decoded(), seeks=fast.seeks();
    for(int i=78;i>=56;--i) compare(i);
    require(fast.decoded()==work && fast.seeks()==seeks,"Reverse jog repeatedly sought within a small GOP");
    for(int i:{0,2,98,17,7,88,88,55,40,41,3,90,4})compare(i);
    require(first->rgba==reference[0] && first->sample_token==token,"A leased result was overwritten");
    auto held=compare(12);
    require(held==compare(12),"Repeated PTS lost the immutable converted sample");
    auto prior=held->sample_token;
    const auto data=held->rgba.data();
    held.reset();
    auto following=compare(13);
    require(following->rgba.data()==data && following->sample_token!=prior,
            "Unleased aligned buffer not reused with a fresh identity");
    std::cout<<"Serial/parallel H.264 B frames, held output, buffer reuse and bounded reverse seek work passed\n";
}

void test_cursors(const fs::path& root) {
    using namespace std::chrono_literals;
    const auto source=original::inspect((root/"distant.mp4").u8string()).asset;
    original::Pool serial({false,true}), dual({true,true}), adaptive;
    // An isolated far seek should not open another decoder in Auto.
    adaptive.sample(source,Time(9,30));
    adaptive.sample(source,Time(155,30));
    require(adaptive.work().peak==1,"One jump unnecessarily split the automatic cursor");
    adaptive.sample(source,Time(10,30));
    require(adaptive.work().peak==2,"Returning to the first layer did not split the automatic cursor");
    const auto compare=[&](int frame) {
        const auto a=serial.sample(source,Time(frame,30));
        const auto b=dual.sample(source,Time(frame,30));
        const auto auto_image=adaptive.sample(source,Time(frame,30));
        require(a && auto_image && auto_image->rgba==a->rgba,"Auto cursor changed source bytes");
        require(a && b && a->width==b->width && a->height==b->height && a->rgba==b->rgba,
                "Distant cursor changed presentation bytes");
    };
    for(int k=0;k<24;++k){compare(9+k);compare(155+k);}
    for(int k=23;k>=0;--k){compare(155+k);compare(9+k);}
    const auto old=serial.work(), now=dual.work();
    require(now.secondary_created==1 && now.peak==2 && old.peak==1 &&
            now.seeks<old.seeks && now.decoded<old.decoded && now.demuxed<old.demuxed &&
            now.demux_wall_ns>0 && old.demux_wall_ns>0,
            "Opt-in did not reuse a bounded distant cursor");
    require(adaptive.work().secondary_created==1 && adaptive.work().decoded<old.decoded &&
            adaptive.work().seeks<old.seeks,"Automatic cursor did not reduce distant source work");
    std::cout<<"Distant original cursor: seeks "<<old.seeks<<" -> "<<now.seeks
             <<", decoded "<<old.decoded<<" -> "<<now.decoded<<", byte-identical alternating/reverse\n";

    {
        original::Pool nearby_pool({true,false});
        for(int k=0;k<20;++k) require(bool(nearby_pool.sample(source,Time(k,30))),"Missing near source");
        require(nearby_pool.work().secondary_created==0 && nearby_pool.work().peak==1,"Near reads opened another cursor");
        // Aliases are different paths and therefore different bounded sources.
        for(int i=0;i<10;++i) {
            const auto path=root/("cursor-copy-"+std::to_string(i)+".mp4");
            fs::copy_file(fs::u8path(source.path),path);
            auto copy=source;copy.path=path.u8string();copy.original_file_identity.clear();
            require(bool(nearby_pool.sample(copy,Time(0))),"Bounded eviction lost a valid source");
        }
        require(nearby_pool.work().resident<=8 && nearby_pool.work().peak==8 && nearby_pool.work().demux_wall_ns==0,
                "Cursor budget exceeded or disabled timing recorded");
    }

    {
        original::Pool shared({false,false});
        const auto other=original::inspect((root/"blue.mp4").u8string()).asset;
        require(bool(shared.sample(source,Time(0))),"Could not prime the contested cursor");
        std::atomic<bool> inside{false},release{false},cancel{false};
        // The first two calls are Pool checks. The next is during the
        // native Reader lease. This is a controlled hold, not a real stuck
        // filesystem: the test does not claim OS I/O is preemptible.
        unsigned checks=0;
        auto hold=std::async(std::launch::async,[&] {
            return shared.sample(source,Time(2,30),[&] {
                if(++checks>=3) {
                    inside=true;
                    while(!release.load())std::this_thread::sleep_for(1ms);
                }
                return false;
            });
        });
        auto limit=std::chrono::steady_clock::now()+2s;
        while(!inside && std::chrono::steady_clock::now()<limit)std::this_thread::sleep_for(1ms);
        if(!inside) {release=true;hold.wait();throw std::runtime_error("Could not hold the original cursor");}
        auto waiter=std::async(std::launch::async,[&] {
            try { shared.sample(source,Time(3,30),[&]{return cancel.load();}); }
            catch(const RenderError& e){return e.code()==RenderErrorCode::cancelled;}
            return false;
        });
        limit=std::chrono::steady_clock::now()+2s;
        while(!shared.work().lease_waits && std::chrono::steady_clock::now()<limit)std::this_thread::sleep_for(1ms);
        auto independent=std::async(std::launch::async,[&] {return shared.sample(other,Time(0));});
        const bool independent_ready=independent.wait_for(2s)==std::future_status::ready;
        cancel=true;
        const bool waiter_stopped=waiter.wait_for(2s)==std::future_status::ready;
        release=true;
        auto held=hold.get(), blue=independent.get();
        const bool cancelled=waiter.get();
        require(independent_ready && waiter_stopped && cancelled && held && blue && color(*blue)=='B',
                "Blocked reader lease stalled another source or ignored waiter cancellation");
    }

    // The same exact read path from Renderer, not just an isolated Pool.
    auto scene_source=source;scene_source.id="shared-original";
    Scene scene;scene.width=96;scene.height=64;scene.frame_rate=30;scene.media={scene_source};
    for(int i=0;i<2;++i) {
        Clip clip;clip.kind=LayerKind::media;clip.source_id=scene_source.id;
        clip.id=clip.take_id=clip.participant_id="distant-"+std::to_string(i);
        clip.range={0,1};clip.opacity=i?1.:.65;
        clip.mapping.source_origin=Time(i?155:9,30);
        VideoTrack track;track.id=clip.id;track.clips={clip};scene.tracks.push_back(track);
    }
    auto setting=[](bool on){
#ifdef _WIN32
        _putenv_s("REAMIER_ORIGINAL_DISTANT_CURSORS",on?"1":"0");
#else
        setenv("REAMIER_ORIGINAL_DISTANT_CURSORS",on?"1":"0",1);
#endif
    };
    setting(false);Renderer reference;
    setting(true);Renderer queued;
    setting(false);
    for(int frame:{0,1,2,3,4,3,2,1}) {
        const auto a=reference.render(scene,Time(frame,30));
        const auto b=queued.render(scene,Time(frame,30));
        require(!a.rgba.empty() && a.rgba==b.rgba,"Renderer two-layer distant source pixels changed");
    }
    require(queued.diagnostics().original_decode_frames<reference.diagnostics().original_decode_frames,
            "The Renderer did not exercise lower dual-cursor decode work with both layers visible");
}
int main(int argc,char** argv){
    try {
        require(argc>=2,"Needs fixture directory");
#ifdef _WIN32
        require(argc==3,"Needs the validated Windows runtime prefix");
        host::WindowsRuntime runtime(argv[2]);
        original::set_resolver([&](const char* lib,const char* sym){return runtime.ffmpeg_symbol(lib,sym);});
#endif
        auto root=fs::absolute(fs::u8path(argv[1]));
        test_parallel_reader(root);
        test_cursors(root);
        for(const auto* name:{"alpha-vp9.webm","alpha-block-only.webm"}) {
            bool rejected=false;
            try {
                auto tagged=original::inspect((root/name).u8string()).asset;
                original::Reader reader(tagged);
                reader.sample(Time(0));
            } catch(const RenderError& e) {
                rejected=e.code()==RenderErrorCode::decode_failed &&
                    std::string_view(e.what()).find("Original video alpha")!=std::string_view::npos;
            }
            require(rejected,"VP9 alpha was silently flattened or lacked a useful diagnostic");
        }
        for(const auto* name:{"opaque-h264.mp4","cover-h264.mp4","opaque-vp9.webm","alpha.png"}) {
            auto compatible=original::inspect((root/name).u8string()).asset;
            original::Reader reader(compatible);
            auto sample=reader.sample(Time(0));
            require(sample && color(*sample)=='G',"An opaque or packed-alpha direct source was rejected");
            for(int i=0;i<3;++i) {
                const auto alpha=sample->rgba[4*(32*96+16+32*i)+3];
                const int wanted=std::string_view(name)=="alpha.png"?(i==2?255:128*i):255;
                require(alpha==wanted,"A decoded straight alpha plane was modified, lost, or fabricated");
            }
        }
        const auto path=(root/"vfr.mp4").u8string();
        auto a=original::inspect(path).asset;
        require(a.direct_original && a.width==96 && a.height==64 && a.logical_extent && a.logical_extent->start==Time(0) && a.logical_extent->end>=Time(19,10),"Incorrect original metadata");
        require(a.hold_last_frame_until==Time(12,5),"Original AAC tail extent was not retained");
        original::Reader d(a);
        for(const auto& [t,c]:std::vector<std::pair<Time,char>>{
            {0,'R'},{Time(699,1000),'R'},{Time(7,10),'G'},{Time(1299,1000),'G'},{Time(13,10),'B'},
            {Time(1699,1000),'B'},{Time(17,10),'Y'},{Time(69,100),'R'},{Time(13,10),'B'},
            {Time(22,10),'Y'},{Time(17,10),'Y'},{Time(6,5),'G'}}) {
            const auto f=d.sample(t);
            require(f && color(*f)==c,"VFR/B-frame/seek PTS does not select the expected sample");
        }
        const auto decoder_count=d.decoded(), prior_reuses=d.reused();
        const auto cached_green=d.sample(Time(8,10));
        require(cached_green && color(*cached_green)=='G' && d.decoded()==decoder_count &&
            d.reused()==prior_reuses+1,"A certified PTS interval did not reuse its decoded frame");
        require(!d.sample(Time(-1,100)) && !d.sample(Time(12,5)),"Source gap incorrectly displayed a frame");
        bool cancelled=false;
        try { d.sample(Time(1,2),[]{return true;}); }
        catch(const RenderError& e) { cancelled=e.code()==RenderErrorCode::cancelled; }
        require(cancelled,"Stale direct request was not cancelled");
        require(original::inspect((root/"sound.wav").u8string()).audio_only,"Audio-only source was not distinguished");
        {
            auto a_path=root/"same-a"/"clip.mp4", b_path=root/"same-b"/"clip.mp4";
            auto red=original::inspect(a_path.u8string()).asset;
            require(bool(rv::resident::current_source(red)),"Verified direct input excluded from Viewer history");
            auto blue=original::inspect(b_path.u8string()).asset;
            auto pool=std::make_unique<original::Pool>(original::CursorOptions{true,true});
            require(color(*pool->sample(red,Time(0)))=='R' && color(*pool->sample(blue,Time(0)))=='B',
                    "Same basename aliased two originals");
#ifdef _WIN32
            // Some FFmpeg Windows runtimes open with no delete sharing; keep
            // the old descriptor but release its handle before rename.
            pool=std::make_unique<original::Pool>(original::CursorOptions{true,true});
#endif
            const auto exact_size=fs::file_size(a_path);
            const auto same_time=fs::last_write_time(a_path);
            fs::rename(a_path,a_path.parent_path()/"previous.mp4");
            fs::copy_file(b_path,a_path);
            fs::last_write_time(a_path,same_time);
            require(fs::file_size(a_path)==exact_size && fs::last_write_time(a_path)==same_time,
                    "Fixture did not preserve size and mtime");
            require(!rv::resident::current_source(red),"Viewer admitted replaced original with identical size and timestamp");
            bool refused=false;
            try {pool->sample(red,Time(0));}
            catch(const RenderError& e){refused=e.code()==RenderErrorCode::media_changed;}
            require(refused,"Stale decoded original survived replacement");
            require(color(*pool->sample(original::inspect(a_path.u8string()).asset,Time(0)))=='B',
                    "Replacement at the same path did not decode its new picture");
        }
        for(const auto label:{"limited","full"}) {
            auto range=original::inspect((root/(std::string(label)+".mp4")).u8string()).asset;
            original::Reader reader(range);
            const auto sample=reader.sample(Time(0));
            original::Reader threaded(range,{},false,4);
            auto parallel=threaded.sample(Time(0));
            require(sample && parallel && parallel->rgba==sample->rgba,"Parallel BT.709 conversion changed range");
            std::ifstream expected(root/(std::string(label)+".rgba"),std::ios::binary);
            const std::vector<std::uint8_t> rgba{std::istreambuf_iterator<char>(expected),std::istreambuf_iterator<char>()};
            require(sample && sample->rgba.size()==rgba.size(),"Original RGBA shape differs from FFmpeg CLI");
            unsigned peak=0;
            std::size_t offset=0;
            for(std::size_t i=0;i<rgba.size();++i) {
                const auto diff=unsigned(std::abs(int(rgba[i])-int(sample->rgba[i])));
                if(diff>peak) { peak=diff; offset=i; }
            }
            if(peak>2) {
                std::cerr<<label<<" RGBA peak delta "<<peak<<" at byte "<<offset
                          <<": original="<<int(sample->rgba[offset])<<" explicit CLI="<<int(rgba[offset])<<"\n";
                throw std::runtime_error("Declared video range/matrix differs from configured FFmpeg CLI");
            }
            // Independent analytic BT.709 decode in a constant-color region,
            // without relying on the CLI's chroma reconstruction or RGB flags.
            const int w=sample->width,h=sample->height,x=w/2,y=h/2;
            std::ifstream raw(root/(std::string(label)+".yuv"),std::ios::binary);
            const std::vector<std::uint8_t> yuv{std::istreambuf_iterator<char>(raw),std::istreambuf_iterator<char>()};
            require(yuv.size()==std::size_t(w)*h*3/2,"Independent video-range YUV fixture has wrong size");
            const bool full=std::string_view(label)=="full";
            const auto yval=(int(yuv[y*w+x])-(full?0:16))/(full?255.:219.);
            const int plane=w*h/4, uv=y/2*(w/2)+x/2;
            const auto cb=(int(yuv[w*h+uv])-128)/(full?255.:224.);
            const auto cr=(int(yuv[w*h+plane+uv])-128)/(full?255.:224.);
            constexpr double kr=.2126,kb=.0722,kg=1-kr-kb;
            const double expected_channels[]={yval+2*(1-kr)*cr,
                yval-2*(kb*(1-kb)*cb+kr*(1-kr)*cr)/kg,yval+2*(1-kb)*cb};
            for(int channel=0;channel<3;++channel) {
                const int analytic=int(std::lround(255*std::clamp(expected_channels[channel],0.,1.)));
                const int measured=sample->rgba[4*(y*w+x)+channel];
                if(std::abs(measured-analytic)>3) {
                    std::cerr<<label<<" analytic component "<<channel<<": expected "<<analytic<<", decoded "<<measured<<"\n";
                    throw std::runtime_error("Direct conversion differs from independent flat-pixel BT.709 computation");
                }
            }
        }
        for(const auto& name:{"missing.mp4","broken.mp4","hdr.mp4"}) {
            bool rejected=false;
            try { original::inspect((root/name).u8string()); }
            catch(const RenderError&) { rejected=true; }
            require(rejected,"Invalid or unsupported media did not fail closed");
        }
        auto rotated=original::inspect((root/fs::u8path(u8"回転.mp4")).u8string()).asset;
        require(rotated.original_rotation==1 && rotated.width==64 && rotated.height==96,"Original phone rotation dimensions lost");
        original::Reader rotation(rotated);
        const auto f=rotation.sample(Time(0));
        require(f && color(*f)=='R',"Rotated original frame was not decoded");
        // A white patch at original upper left becomes lower left for +90 CCW.
        const auto patch=(std::size_t(f->height-4)*f->width+3)*4;
        require(f->rgba[patch]>220 && f->rgba[patch+1]>220 && f->rgba[patch+2]>220,"Quarter-turn orientation is wrong");
        auto late=original::inspect((root/"late.mp4").u8string()).asset;
        require(late.normalization_start>=Time(9,10) && late.hold_first_frame_before_start,
            "Late first original presentation lost its common A/V epoch");
        original::Reader later(late);
        require(color(*later.sample(Time(1,10)))=='R',"Late first video frame hold was not applied");
        a.id="original";
        Scene scene;
        scene.width=96; scene.height=64; scene.frame_rate=25;
        scene.media={a};
        Clip clip;
        clip.id="a";clip.take_id="at";clip.participant_id="ap";clip.source_id=a.id;
        clip.range={0,2};
        clip.mapping.source_origin=Time(17,10); clip.mapping.rate=Rational(-1);
        VideoTrack track;
        track.id="t";track.clips={clip};scene.tracks={track};
        RendererOptions opts;
        opts.backend=RenderBackend::cpu;
        Renderer renderer(opts);
        const auto y=renderer.render(scene,Time(0));
        const auto g=renderer.render(scene,Time(3,5));
        // The top-left intentionally contains a white rotation witness, so
        // use the colored interior for the independent timeline oracle.
        require(color(y)=='Y',"Direct source did not pass through renderer reverse mapping");
        require(color(g)=='G',"Renderer sampled nominal frame ordinal instead of reverse-mapped PTS");
        require(renderer.diagnostics().original_decode_frames>0 && renderer.diagnostics().cpu_decode_frames==0,
            "Viewer/worker attribution should distinguish direct and old MLT reads");
        // Exercise the same renderer hook used by native GPU and readback
        // paths. A VFR clip must keep its PTS semantics through playback.
        scene.tracks[0].clips[0].mapping={};
        scene.snapshot=std::make_shared<int>(1);
        scene.playback_epoch=1;
        scene.playback_clock=std::make_shared<const std::atomic<std::uint64_t>>(1);
        opts.viewer_surface=true;
        Renderer buffered(opts);
        for(int index:{0,1,2,5,15,16,17,18,19,26,33,34,44,4}) {
            const auto time=Time(index,25);
            const auto direct=renderer.render(scene,time);
            const auto queued=buffered.render(scene,time);
            require(queued.rgba==direct.rgba,"Viewer playback changed VFR output");
        }
        auto stats=buffered.diagnostics();
        require(stats.source_worker_frames && stats.source_joins+stats.source_ready_hits &&
                stats.source_buffer_bytes<=192ULL*1024*1024,"Viewer never used its bounded source worker");
        scene.playback_epoch=0;
        require(buffered.render(scene,Time(0)).rgba==renderer.render(scene,Time(0)).rgba,
                "Viewer stop failed to return to exact demand");
        for(const auto& entry:fs::recursive_directory_iterator(root))
            require(entry.path().extension()!=".mkv","An automatic intermediate was created");
        std::cout<<"Direct original: exact VFR/B-frame/reverse, AAC tail, late video, rotation, errors and no intermediate passed\n";
    } catch(const std::exception& e) { std::cerr<<e.what()<<"\n";return 1; }
}
