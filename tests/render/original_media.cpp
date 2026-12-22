// SPDX-License-Identifier: GPL-3.0-or-later
#include "reamier/original_media.hpp"
#ifdef _WIN32
#include "windows_runtime.hpp"
#endif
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
int main(int argc,char** argv){
    try {
        require(argc>=2,"Needs fixture directory");
#ifdef _WIN32
        require(argc==3,"Needs the validated Windows runtime prefix");
        host::WindowsRuntime runtime(argv[2]);
        original::set_resolver([&](const char* lib,const char* sym){return runtime.ffmpeg_symbol(lib,sym);});
#endif
        auto root=fs::absolute(fs::u8path(argv[1]));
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
            auto blue=original::inspect(b_path.u8string()).asset;
            auto pool=std::make_unique<original::Pool>();
            require(color(*pool->sample(red,Time(0)))=='R' && color(*pool->sample(blue,Time(0)))=='B',
                    "Same basename aliased two originals");
#ifdef _WIN32
            // Some FFmpeg Windows runtimes open with no delete sharing; keep
            // the old descriptor but release its handle before rename.
            pool=std::make_unique<original::Pool>();
#endif
            const auto exact_size=fs::file_size(a_path);
            const auto same_time=fs::last_write_time(a_path);
            fs::rename(a_path,a_path.parent_path()/"previous.mp4");
            fs::copy_file(b_path,a_path);
            fs::last_write_time(a_path,same_time);
            require(fs::file_size(a_path)==exact_size && fs::last_write_time(a_path)==same_time,
                    "Fixture did not preserve size and mtime");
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
            std::ifstream expected(root/(std::string(label)+".rgba"),std::ios::binary);
            const std::vector<std::uint8_t> rgba{std::istreambuf_iterator<char>(expected),std::istreambuf_iterator<char>()};
            require(sample && sample->rgba.size()==rgba.size(),"Original RGBA shape differs from FFmpeg CLI");
            unsigned peak=0;
            for(std::size_t i=0;i<rgba.size();++i) peak=std::max(peak,unsigned(std::abs(int(rgba[i])-int(sample->rgba[i]))));
            require(peak<=2,"Declared video range/matrix differs from FFmpeg CLI");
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
        for(const auto& entry:fs::recursive_directory_iterator(root))
            require(entry.path().extension()!=".mkv","An automatic intermediate was created");
        std::cout<<"Direct original: exact VFR/B-frame/reverse, AAC tail, late video, rotation, errors and no intermediate passed\n";
    } catch(const std::exception& e) { std::cerr<<e.what()<<"\n";return 1; }
}
