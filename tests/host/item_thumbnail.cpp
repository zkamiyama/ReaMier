// SPDX-License-Identifier: GPL-3.0-or-later
#include "item_thumbnail.hpp"
#include "workspace.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <chrono>
#include <iostream>
#include <stdexcept>

using namespace reamier;
using namespace reamier::thumbnail;
using namespace std::chrono_literals;

template<class F> static void until(F ready) {
    const auto end=std::chrono::steady_clock::now()+5s;
    while(!ready()) {
        assert(std::chrono::steady_clock::now()<end);
        std::this_thread::sleep_for(1ms);
    }
}
static Request request(std::string key) {
    MediaAsset a;
    a.direct_original=true;
    a.path="fixture.mov";
    a.original_file_identity="v1";
    a.width=2;
    a.height=1;
    return {std::move(key),std::move(a),Time(1,2)};
}
static auto frame() {
    auto f=std::make_shared<DecodedFrame>();
    f->width=2;
    f->height=1;
    f->rgba={255,32,1,255,0,255,0,128};
    return f;
}

#ifdef _WIN32
static void shrink_colors() {
    // GDI's default monochrome reduction ANDs neighboring color bytes.
    // Adjacent 127 and 128 gray must never become black when shrinking.
    const auto dc=CreateCompatibleDC(nullptr);
    assert(dc);
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=2;
    info.bmiHeader.biHeight=-1;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    info.bmiHeader.biCompression=BI_RGB;
    void* bits=nullptr;
    const auto image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    assert(image && bits);
    const auto original=SelectObject(dc,image);
    const std::uint32_t pair[]={0xff7f7f7fu,0xff808080u};
    assert(SetStretchBltMode(dc,BLACKONWHITE));
    assert(prepare_blit(dc));
    assert(StretchDIBits(dc,0,0,1,1,0,0,2,1,pair,&info,DIB_RGB_COLORS,SRCCOPY)==1);
    const auto pixel=GetPixel(dc,0,0);
    assert(pixel==RGB(127,127,127) || pixel==RGB(128,128,128));
    SelectObject(dc,original);
    DeleteObject(image);
    DeleteDC(dc);
}
#endif

int main() {
    for(int mask=0;mask<16;++mask) {
        const bool reuse=rm_workspace::thumbnail_reuse(mask&1,mask&2,mask&4,mask&8);
        assert(reuse==(mask==11));
        if(reuse)assert(!rm_workspace::thumbnail_start(mask&1,mask&4,mask&8));
    }
    // Both the edit cursor and moving playhead retain their native pixels.
    for(int cursor:{-1,0,8,13,24,35})for(int play:{-1,1,9,15,23,37}) {
        std::array<int,32> covered{};
        uncovered(0,32,cursor,play,2,[&](int a,int b) {
            assert(a<b && a>=0 && b<=32);
            for(int x=a;x<b;++x)++covered[x];
        });
        for(int x=0;x<32;++x)
            assert(covered[x]==int((cursor<0 || std::abs(x-cursor)>2) && (play<0 || std::abs(x-play)>2)));
    }
#ifdef _WIN32
    shrink_colors();
#endif
    Scene scene;
    Clip clip;
    clip.range={Time(3,2),Time(6)};
    clip.mapping.timeline_origin=clip.range.start;
    clip.mapping.source_origin=Time(2);
    assert(sample_time(scene,clip,{})==Time(2));
    Effect remap;
    remap.id="take.remap";
    remap.service="reamier.time_remap";
    remap.parameters["source_time"]=0;
    clip.effects={remap};
    assert(sample_time(scene,clip,{})==Time(0));
    ParameterEvaluator captured=[&](const auto& effect,const auto& key,Time at) {
        assert(effect==remap.id && key=="source_time" && at==clip.range.start);
        return std::optional<double>(3.25);
    };
    assert(sample_time(scene,clip,captured)==Time(13,4));
    assert(!scene.animation && clip.effects.front().parameters.at("source_time")==0);
    const auto main=std::this_thread::get_id();
    std::atomic<int> calls{0};
    Worker worker([&](const Request& r,const original::Cancel&) {
        assert(main!=std::this_thread::get_id());
        ++calls;
        if(r.key=="bad" && r.asset.original_file_identity=="v1")throw std::runtime_error("invalid");
        auto f=frame();
        if(r.key=="truncated")f->rgba.pop_back();
        return f;
    });
    auto a=request("clip"),b=request("bad"),c=request("truncated");
    auto update=[&](const std::vector<Request>& rows){until([&]{return worker.update(rows);});};
    auto invalid=a;
    invalid.key="sound";invalid.asset.direct_original=false;
    update({a,a,b,c,invalid});
    until([&]{return worker.generation()>=3;});
    Image held;
    until([&]{return bool(held=worker.find(a.key));});
    assert(!worker.find(b.key) && !worker.find(c.key) && !worker.find(invalid.key));
    static_assert(width==160 && height==90 && capacity==48);
    assert((*held)[0]==0xff000000 && held->back()==0xff000000);
    assert((*held)[45*width+2]==0xffff2001 && (*held)[45*width+158]==0xff008000);
    for(int i=0;i<20;++i)update({a,b,c});
    // Both failed and successful entries are cached until the version or sample changes.
    b.asset.original_file_identity="v2";
    a.source=Time(3,2);
    update({b,a});
    until([&]{return worker.generation()>=5;});
    until([&]{const auto fresh=worker.find(a.key);return fresh && fresh!=held && worker.find(b.key);});
    assert(calls==5);
    // Playback may use already published pixels. A new trim, an external
    // replacement and a cache miss must not start another decoder job.
    worker.pause();
    auto trim=a,changed=a;
    trim.source=Time(4);
    changed.asset.original_file_identity="v3";
    auto playback=[&](const Request& r){
        Image cached;
        until([&]{return worker.cached(r,cached);});
        return cached;
    };
    assert(playback(a) && !playback(trim) && !playback(changed) && !playback(request("unseen")));
    assert(worker.generation()==5 && calls==5);
    update({});
    assert(!worker.find(b.key));
    assert(playback(b)); // Scrolled out of view, still in the bounded cache.
    update({a,b,c});
    until([&]{return bool(worker.find(b.key));});
    assert(calls==5);
    std::vector<Request> many;
    for(int i=0;i<capacity+4;++i)many.push_back(request(std::to_string(i)));
    update(many);
    until([&]{return worker.generation()>=5+capacity;});
    until([&]{return bool(worker.find("47"));});
    assert(calls==5+capacity && !worker.find("48") && !worker.find(a.key));
    assert(held->front()==0xff000000); // Drawing can outlive cache eviction.

    std::atomic<int> started{0},cancelled{0};
    {
        Worker slow([&](const Request& r,const original::Cancel& cancel) {
            ++started;
            if(r.key!="new") {
                until(cancel);
                ++cancelled;
            }
            // Even an uncooperative late result cannot replace the new image.
            return frame();
        });
        until([&]{return slow.update({a,b});});
        until([&]{return started==1;});
        for(int i=0;i<10;++i)until([&]{return slow.update({a,b});});
        assert(started==1 && cancelled==0);
        slow.pause();
        until([&]{return cancelled==1;});
        assert(!slow.find(a.key) && slow.generation()==0 && started==1);
        until([&]{return slow.update({a});});
        until([&]{return started==2;});
        until([&]{return slow.update({request("new")});});
        until([&]{return bool(slow.find("new"));});
        assert(!slow.find(a.key) && slow.generation()==1 && started==3 && cancelled==2);
        until([&]{return slow.update({b});});
        until([&]{return started==4;});
    }
    assert(cancelled==3); // Destruction joins before the decoder resolver is cleared.
    auto still=request("still");
    still.asset.is_still_image=true;
    assert(source_time(still.asset,scene,clip,captured)==Time(0));
    assert(source_time(a.asset,scene,clip,captured)==Time(13,4));
    std::cout<<"Item thumbnails: fit, alpha, deduplication, bounded cache, cancellation and shutdown passed\n";
}
