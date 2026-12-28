// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/host/media_preparation.hpp"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace reamier;
using namespace reamier::host;
using Clock=std::chrono::steady_clock;
namespace fs=std::filesystem;

namespace {
void require(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
void await(const std::function<bool()>& predicate,const char* what){
    const auto until=Clock::now()+std::chrono::seconds(8);
    while(!predicate() && Clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(5));
    require(predicate(),what);
}
}
int main(int argc,char** argv){
    try {
        require(argc==2,"Needs isolated path");
        const auto dir=fs::absolute(fs::u8path(argv[1]));
        const auto red=(dir/"red.mp4").u8string(), blue=(dir/"blue.mp4").u8string();
        const auto audio=(dir/"only.wav").u8string(),missing=(dir/"not-here.mp4").u8string();
        for(const auto& name:{red,blue,audio})std::ofstream(fs::u8path(name),std::ios::binary)<<"stub source";
        std::atomic<int> invocations{0}, revision{0};
        std::atomic<bool> stalled{true};
        MediaPreparation sources([&](const std::string& path,int ordinal,const std::atomic<bool>& cancel){
            ++invocations;
            while(stalled && !cancel)std::this_thread::sleep_for(std::chrono::milliseconds(2));
            if(cancel)throw std::runtime_error("Canceled");
            PreparationResult r;
            r.asset.path=path;
            r.asset.direct_original=true;
            r.asset.width=16; r.asset.height=16;
            r.asset.video_stream_index=ordinal;
            r.asset.original_file_identity=std::to_string(revision.load());
            r.audio_only=path==audio;
            return r;
        },[&](const std::string&){return std::optional<std::string>(std::to_string(revision.load()));});

        require(!sources.query(red),"Query must not open media");
        auto first=sources.request(red);
        await([&]{return first.loading->stage.load()==source_loading::Stage::opening;},"Source did not enter opening stage");
        auto wait=sources.request(blue);
        require(wait.loading->stage.load()==source_loading::Stage::queued,"Second source must remain queued");
        require(sources.request(red).loading==first.loading && invocations.load()==1,"Duplicate opened another decoder");
        stalled=false;
        sources.wait_until_idle();
        auto ready=sources.query(red);
        require(ready && ready->asset.path==red && ready->asset.direct_original &&
                ready->asset.verified_size && ready->asset.verified_mtime,"Ready should be the unchanged original");
        require(first.loading->stage.load()==source_loading::Stage::ready,"Readiness was not published");
        auto silent=sources.request(audio);
        sources.request(missing);
        sources.wait_until_idle();
        require(silent.loading->stage.load()==source_loading::Stage::audio_only && sources.query(audio)->audio_only,
                "Audio-only source was not distinguished");
        require(!sources.query(missing)->error.empty() && invocations.load()==3,"Missing source should fail before open");
        require(sources.request(missing).asset.state==MediaState::failed,"Failure should not be retried without trigger");

        revision=1; // Filesystem size and mtime remain unchanged; identity observation does not.
        await([&]{auto r=sources.query(red);return r && r->asset.original_file_identity=="1";},"Same-stamp source change not detected");
        sources.wait_until_idle();
        require(sources.query(red)->loading!=first.loading,"Invalidation must replace old observation");
        sources.retain({ready->asset.id});
        require(!sources.query(blue) && sources.query(red),"Closed roots leaked unrelated watches");
        require(fs::directory_iterator(dir)!=fs::directory_iterator{},"Synthetic originals unexpectedly removed");
        for(const auto& e:fs::directory_iterator(dir))
            require(e.path().extension()!=".mkv","Worker created an automatic intermediate");

        std::atomic<bool> started{false};
        auto slow=std::make_unique<MediaPreparation>([&](const std::string&,int,const std::atomic<bool>& cancel) -> PreparationResult {
            started=true;
            while(!cancel)std::this_thread::sleep_for(std::chrono::milliseconds(2));
            throw std::runtime_error("Cancelled");
        });
        slow->request(red);
        await([&]{return started.load();},"Cancellation fixture never started an open");
        const auto shutdown=Clock::now();
        slow.reset();
        require(Clock::now()-shutdown<std::chrono::seconds(2),"Shutdown did not cancel the blocked open");
        std::cout<<"Original worker queue, duplicate, audio-only, file identity, retention, shutdown and no output passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
