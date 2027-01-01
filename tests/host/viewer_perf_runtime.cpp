// SPDX-License-Identifier: GPL-3.0-or-later
// Production Viewer tick and async worker against an offscreen mock window.
#include "viewer.hpp"
#include "reamier/viewer_perf.hpp"
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

using namespace reamier;
namespace {
using Clock=std::chrono::steady_clock;
std::atomic<bool> entered{false},release{false};
int paints=0,wrong_paints=0;
unsigned expected=0x0000ff;
bool old_error=false,previewTest=false,expose=false,rawKey=false,previewIssue=false;
std::vector<unsigned> previewPixels;
rv::meter::Reading footer;
void ticks_until(const std::function<bool()>& test,const std::function<void()>& tick,const char* why) {
    const auto bound=Clock::now()+std::chrono::seconds(3);
    while(!test() && Clock::now()<bound){
        tick();std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if(!test())throw std::runtime_error(why);
}
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
}
namespace reamier::host {
std::optional<double> SampledParameter::sample(double) const {return {};} // No automation in this fixture.
}
namespace rv {
void Window::open(){w=96;h=64;canvas=1;}
void Window::poll(){
    if(expose){dirty=true;expose=false;}
    if(rawKey){keys+="u";rawKey=false;}
}
bool Window::paint(const std::vector<unsigned>& frame,const std::string&,const chrome::State& ui){
    footer=ui.playback;
    old_error=old_error || ui.status.find("Stale synthetic A error")!=std::string::npos;
    if(ui.issue && ui.status.find("RAM")!=std::string::npos)previewIssue=true;
    if(frame.empty()) return false;
    if(previewTest){previewPixels=frame;return true;}
    if(frame.size()!=96u*64u || frame[32u*96u+48u]!=expected) ++wrong_paints;
    else ++paints;
    return true;
}
Window::~Window()=default;
bool present(const Target&,VulkanPreview,int,int,const PresentAdmission&){return false;}
bool edit(Settings&,char){return false;}
void lock(){}
}
namespace {
template<class Done,class Tick> void waitIdle(Done done,Tick tick,const char* why) {
    const auto end=Clock::now()+std::chrono::seconds(9);
    while(!done() && Clock::now()<end){tick();std::this_thread::sleep_for(std::chrono::milliseconds(8));}
    require(done(),why);
}
void idlePlayback() {
    constexpr auto bytes=96*64*4;
    auto snap=std::make_shared<host::PreparedProject>();
    auto& s=snap->scene;s.width=96;s.height=64;s.frame_rate=10;
    VideoTrack tr;tr.id="idle";
    for(unsigned i=0;i<6;++i) {
        Clip c;c.kind=LayerKind::solid;c.rgb=0xff0000u+(i+1)*13;
        c.id=c.take_id=c.participant_id="plane-"+std::to_string(i);
        c.range={Time(i,10),Time(i+1,10)};tr.clips.push_back(c);
    }
    s.tracks={tr};
    auto renders=std::make_shared<std::atomic<unsigned>>(0);
    s.cancelled=[renders]{++*renders;return false;};
    RendererOptions opt;opt.backend=RenderBackend::cpu;
    auto q=opt.preview_quota=std::make_shared<preview_ram::Quota>();
    q->configure(3*bytes,false);q->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
    int owner=0;
    rv::IdleInput idle{.6,.2,.5,true};
    const auto tick=[&](int frame,bool playing=false) {
        rv::tick(&owner,&owner,snap,frame/10.,opt,false,false,{},nullptr,playing,{},{},idle);
    };
    const auto bar=[&]{return rv::native_history_coverage(&owner,0,.6,600,"");};
    rv::show();
    std::vector<std::vector<unsigned>> reference;
    for(int i=0;i<6;++i) {
        previewPixels.clear();
        ticks_until([]{return !previewPixels.empty();},[&]{tick(i);},"No uncached CPU reference");
        reference.push_back(previewPixels);
    }
    for(int i=0;i<6;++i)require(reference[i]!=reference[(i+1)%6],"Indistinct reference");
    // At the end of a loop a positive 1 ms offset wraps the first
    // sample to 0.499 s. Rounding to 0.5 would render outside [0.2,0.5).
    // Exercise the real per-tick fallback independently of GPU pacing.
    {
        auto loop=idle;
        loop.speed=1;loop.loop_start=.2;loop.loop_end=.5;loop.syncMs=1;
        previewPixels.clear();
        ticks_until([]{return !previewPixels.empty();},[&] {
            rv::tick(&owner,&owner,snap,.499,opt,false,false,{},nullptr,true,{},{},loop);
        },"No loop boundary frame in the CPU fallback");
        require(previewPixels==reference[4],"Playing Viewer rounded beyond the loop");
        previewPixels.clear();
        ticks_until([]{return !previewPixels.empty();},[&]{tick(5);},"No stopped frame after loop test");
        require(previewPixels==reference[5],"Loop clamped a stopped cursor");
    }
    auto until=Clock::now()+std::chrono::milliseconds(900);
    while(Clock::now()<until) {tick(5);std::this_thread::sleep_for(std::chrono::milliseconds(15));}
    require(!q->used(preview_ram::Tier::history),"Busy host admitted a background frame");
    require(rv::idle_preview_status().find("busy")!=std::string::npos,"Missing host busy reason");
    idle.busy=false;
    previewPixels.clear();
    const auto selected=[&]{return bar().find("r\t200\t500\n")!=std::string::npos;};
    waitIdle(selected,[&]{tick(5);},
         "Stopped Viewer did not autonomously fill the selection");
    require(previewPixels.empty() && rv::ram_preview_status().empty(),"Background work stole the canvas or started transport");
    require(q->used(preview_ram::Tier::history)==3*bytes,"Idle exceeded selected memory allowance");
    require(rv::idle_preview_status().find("3 frames")!=std::string::npos,"Missing idle frame inventory");
    unsigned before=*renders;
    for(int lap=0;lap<2;++lap)for(int i=2;i<5;++i) {
        previewPixels.clear();
        ticks_until([]{return !previewPixels.empty();},[&]{tick(i,true);},"Ordinary CPU playback missed");
        require(previewPixels==reference[i],"Idle cache changed an ordinary playback pixel");
    }
    require(before==*renders,"Playing idle frames ran the compositor");
    require(!footer.stopped && !footer.dropped,"An ordinary loop was counted as a drop");
    previewPixels.clear();
    ticks_until([]{return !previewPixels.empty();},[&]{tick(2,true);},"Missing first CPU frame");
    previewPixels.clear();
    ticks_until([]{return !previewPixels.empty();},[&]{tick(4,true);},"Missing CPU frame after a skip");
    tick(4,true);
    require(footer.dropped==1 && footer.warning,"One skipped CPU frame did not turn the meter red");
    tick(4);
    require(footer.stopped && footer.dropped==1,"Stop did not preserve the latest drop total");
    const auto edit=[&](int plane) {
        auto next=std::make_shared<host::PreparedProject>(*snap);
        ++next->revision;
        next->scene.tracks[0].clips[plane].rgb=0x00ff00;
        snap=std::move(next);
        idle.busy=true;
        previewPixels.clear();tick(5);
        require(bar().find("r\t")==std::string::npos,"Old revision remained visible after an edit");
        ticks_until([]{return !previewPixels.empty();},[&]{tick(5);},"Edited caret did not render");
        require(previewPixels==reference[5],"Edit changed an unrelated foreground frame");
        before=*renders;
        idle.busy=false;
        waitIdle(selected,[&]{tick(5);},"Edited selection failed to become ready");
    };
    edit(0); // no edit support in the selected interval
    require(before==*renders,"Idle worker recomputed unaffected coverage after a local edit");
    edit(3);
    require(before<*renders,"Edited frame was incorrectly carried over");
    before=*renders;
    for(int i=2;i<5;++i) {
        previewPixels.clear();
        ticks_until([]{return !previewPixels.empty();},[&]{tick(i,true);},"Edited playback stalled");
        require(i==3 ? previewPixels.at(32*96+48)==0x00ff00 : previewPixels==reference[i],
                "Edited idle image differs from expected pixels");
    }
    require(before==*renders,"Edited idle frames missed on playback");
    int other=0;
    idle.busy=true;
    const auto swap=[&]{rv::tick(&other,&other,snap,.5,opt,false,false,{},nullptr,true,{},{},idle);};
    swap();
    waitIdle([&]{return !q->used(preview_ram::Tier::history);},swap,
             "Idle history still charged after switching to a playing tab");
    idle.busy=false;
    waitIdle(selected,[&]{tick(5);},"Failed to refill after tab switch");
    q->observe([]{return preview_ram::HostRam{8*preview_ram::GiB,preview_ram::GiB};});
    require(bar()=="unavailable","Pressured history stayed visible");
    waitIdle([&]{return !q->used(preview_ram::Tier::history);},[&]{tick(5);},"Pressure did not retire idle history");
    q->observe([]{return preview_ram::HostRam{8*preview_ram::GiB,5*preview_ram::GiB};});
    waitIdle(selected,[&]{tick(5);},"Failed to resume after pressure");
    before=*renders;
    q->configure(0,false);
    previewPixels.clear();
    waitIdle([&]{return !previewPixels.empty() && !q->used(preview_ram::Tier::history);},[&]{tick(2);},"Idle storage not released at zero");
    require(*renders>before && previewPixels==reference[2],"Zero quota did not use ordinary rendering");
    rv::shutdown();
    std::cout<<"Idle CPU: selection first, no unsolicited paint, full quota, ordinary two laps identical, release passed\n";
}
void idlePreemption() {
    auto a=std::make_shared<host::PreparedProject>();
    auto& scene=a->scene;scene.width=96;scene.height=64;scene.frame_rate=10;
    VideoTrack tr;tr.id="idle";
    for(int i=0;i<3;++i) {
        Clip c;c.kind=LayerKind::solid;c.rgb=0xff0000u>>(8*i);
        c.id=c.participant_id=c.take_id="plane-"+std::to_string(i);
        c.range={Time(i,10),Time(i+1,10)};tr.clips.push_back(c);
    }
    scene.tracks={tr};
    auto b=std::make_shared<host::PreparedProject>(*a);
    auto armed=std::make_shared<std::atomic<bool>>(false);
    auto reads=std::make_shared<std::atomic<unsigned>>(0);
    entered=false;release=false;
    scene.cancelled=[armed,reads] {
        ++*reads;
        if(armed->exchange(false)) {
            entered=true;
            while(!release.load())std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    };
    RendererOptions opt;opt.backend=RenderBackend::cpu;
    auto q=opt.preview_quota=std::make_shared<preview_ram::Quota>();
    q->configure(3*96*64*4,false);q->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
    int first=0,second=0;
    rv::IdleInput idle{.3,.1,.2,true};
    auto tick=[&](bool other,int frame,bool playing) {
        auto* owner=other?&second:&first;
        rv::tick(owner,owner,other?b:a,frame/10.,opt,false,false,{},nullptr,playing,{},{},idle);
    };
    auto paint=[&](bool other,int frame,bool playing,unsigned rgb) {
        previewPixels.clear();
        ticks_until([]{return !previewPixels.empty();},[&]{tick(other,frame,playing);},
                    "Idle worker blocked a foreground request");
        require(previewPixels.at(32*96+48)==rgb,"Idle work changed the foreground pixel");
    };
    rv::show();
    paint(false,0,false,0xff0000);
    *armed=true;idle.busy=false;
    waitIdle([]{return entered.load();},[&]{tick(false,0,false);},"Idle renderer never entered");
    require(q->used(preview_ram::Tier::history)>0 &&
            rv::native_history_coverage(&first,0,.3,300,"").find("r\t")==std::string::npos,
            "An unfinished idle render was published");
    paint(false,2,true,0x0000ff);
    idle.busy=true;
    paint(true,0,false,0xff0000);
    release=true;
    previewPixels.clear();
    ticks_until([&]{return !q->used(preview_ram::Tier::history);},[&]{tick(true,0,false);},
                "Obsolete idle bytes remained charged");
    tick(true,0,false);
    require(previewPixels.empty() &&
            rv::native_history_coverage(&second,0,.3,300,"").find("r\t")==std::string::npos,
            "An obsolete idle result crossed tabs");
    const auto before=reads->load();
    paint(false,1,true,0x00ff00);
    require(*reads>before,"A cancelled idle image was reused");
    rv::shutdown();
    std::cout<<"Idle CPU: ordinary playback and tab change preempt a blocked render, stale result discarded\n";
}
void staticBudget() {
    constexpr auto bytes=96*64*4;
    auto p=std::make_shared<host::PreparedProject>();
    auto& s=p->scene;s.width=96;s.height=64;s.frame_rate=30;
    Clip c;c.id=c.take_id=c.participant_id="card";c.range={0,3600};c.kind=LayerKind::solid;
    VideoTrack track;track.id="title";track.clips={c};s.tracks={track};
    RendererOptions opts;opts.backend=RenderBackend::cpu;opts.preview_bytes=bytes;
    auto q=opts.preview_quota=std::make_shared<preview_ram::Quota>();
    q->configure(bytes,false);q->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
    int owner=0;
    rv::show();
    const auto tick=[&] {rv::tick(&owner,&owner,p,0,opts,false,false);};
    for(int duration:{1,3600}) {
        require(rv::toggle_ram_preview(0,duration),"Static preview start");
        ticks_until([]{return rv::ram_preview_status().find("RAM loop")!=std::string::npos;},
                    tick,"Static preview did not loop");
        require(rv::ram_preview_status().find("RAM loop "+std::to_string(30*duration)+" / ")==0,
                "Static selection used more than one physical frame");
        require(q->used(preview_ram::Tier::history)==bytes,"Static preview charged per frame");
        require(rv::native_history_coverage(&owner,0,duration,100,"").find("r\t0\t100\n")!=std::string::npos,
                "Held coverage incomplete");
        require(rv::toggle_ram_preview(0,duration),"Static preview stop");
        tick();
    }
    rv::shutdown();
    require(!q->used(preview_ram::Tier::history),"Static reference leaked after close");
    // No time selection. A stopped caret inside a long hold must cover
    // both directions without requiring two physical display allocations.
    auto calls=std::make_shared<std::atomic<unsigned>>(0);
    s.cancelled=[calls]{++*calls;return false;};
    const auto automatic=[&](double pos,bool playing) {
        rv::tick(&owner,&owner,p,pos,opts,false,false,{},nullptr,playing,{},{},{3600,0,0,false});
    };
    rv::show();
    previewPixels.clear();
    ticks_until([]{return !previewPixels.empty();},[&]{automatic(1800,false);},"No initial static frame");
    const auto reference=previewPixels;
    waitIdle([&]{return rv::native_history_coverage(&owner,0,3600,100,"").find("r\t0\t100\n")!=std::string::npos;},
             [&]{automatic(1800,false);},"No-selection idle hold did not cover both sides of the caret");
    require(q->used(preview_ram::Tier::history)==bytes,"Static idle hold was not stored exactly once");
    const auto before=calls->load();
    for(double at:{0.,3600.-1./30}) {
        previewPixels.clear();
        ticks_until([]{return !previewPixels.empty();},[&]{automatic(at,true);},"Idle hold playback stalled");
        require(previewPixels==reference && *calls==before,"Static idle range missed at a boundary");
    }
    rv::shutdown();
    require(!q->used(preview_ram::Tier::history),"Idle hold leaked after close");
}
void cpuPreview(int capacity,const std::filesystem::path& base) {
    using namespace preview_ram;
    constexpr std::size_t bytes=96*64*4;
    auto snap=std::make_shared<host::PreparedProject>();
    auto& scene=snap->scene;scene.width=96;scene.height=64;scene.frame_rate=10;
    // Only the three interior frames belong to the half-open selection.
    const unsigned colors[]={0xffffff,0xff0000,0x00ff00,0x0000ff,0xffff00};
    VideoTrack track;track.id="preview";
    for(int i=0;i<5;++i) {
        Clip clip;clip.kind=LayerKind::solid;clip.rgb=colors[i];
        clip.id=clip.take_id=clip.participant_id="color-"+std::to_string(i);
        clip.range={Time(i,10),Time(i+1,10)};track.clips.push_back(clip);
    }
    scene.tracks={track};
    auto replace=std::make_shared<std::atomic<bool>>(false);
    if(capacity==2 || capacity==0) {
        // A dependency changes between validation and publication of an
        // uncached stopped seek. Never paint that result or stall the caret.
        const auto path=base/"dependency";
        std::ofstream(path)<<"before";
        MediaAsset asset;asset.path=path.u8string();asset.id="prepared:dependency";
        asset.width=96;asset.height=64;asset.is_still_image=true;asset.content_hash=std::string(64,'a');
        asset.verified_mtime=std::filesystem::last_write_time(path).time_since_epoch().count();
        scene.media={asset};
        scene.cancelled=[path,replace]{
            if(replace->exchange(false))std::ofstream(path)<<"changed";
            return false;
        };
    }
    int editor=0;
    RendererOptions opt;
    opt.backend=RenderBackend::cpu;opt.preview_bytes=bytes*capacity;
    opt.preview_quota=std::make_shared<Quota>();
    opt.preview_quota->configure(opt.preview_bytes,false);
    opt.preview_quota->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
    rv::show();
    if(!capacity) {
        previewPixels.clear();*replace=true;
        ticks_until([]{return !previewPixels.empty();},[&]{
            rv::tick(&editor,&editor,snap,.4,opt,false,false);
        },"Stopped source replacement stalled without display history");
        require(!*replace && previewPixels[32*96+48]==colors[4],"Wrong replacement frame without history");
        require(!opt.preview_quota->used(Tier::scratch),"Disabled RAW held memory after replacement");
        rv::shutdown();
        return;
    }
    require(rv::toggle_ram_preview(.1,.4) && rv::toggle_ram_preview(.1,.4) &&
            rv::ram_preview_status().empty(),"Repeated command left queued RAM preview active");
    require(rv::toggle_ram_preview(.1,.4),"RAM preview did not start");
    std::vector<std::vector<unsigned>> seen;
    const auto tick=[&] {
        previewPixels.clear();
        rv::tick(&editor,&editor,snap,0,opt,false,false);
        if(rv::ram_preview_status().find("RAM loop")==std::string::npos || previewPixels.empty())return;
        // A chrome refresh may repaint the same image while waiting for the next time slot.
        if(seen.empty() || seen.back()!=previewPixels)seen.push_back(previewPixels);
    };
    ticks_until([&]{return seen.size()>=size_t(2*capacity);},tick,"CPU RAM loop did not paint two passes");
    for(int i=0;i<capacity;++i) {
        require(seen[i].size()==bytes/4 && seen[i][32*96+48]==colors[i+1],"Wrong CPU RAM preview frame");
        require(seen[i]==seen[i+capacity],"CPU RAM replay changed display pixels");
    }
    expose=true;tick();
    require(rv::ram_preview_status().find("RAM loop")!=std::string::npos,
            "Same-geometry expose cancelled RAM playback");
    require(opt.preview_quota->used(Tier::history)==bytes*capacity,"Wrong CPU preview charge");
    const auto coverage=rv::native_history_coverage(&editor,.1,.1*(1+capacity),100,"");
    require(coverage.find("r\t0\t100\n")!=std::string::npos && coverage.find("g\t")==std::string::npos,
            "CPU RAM interval is missing from native timeline");
    const auto gap=rv::native_history_coverage(&editor,(1+capacity)/10.,.5,100,"");
    require(gap.find("r\t")==std::string::npos,"CPU RAM coverage extends past the retained prefix");
    if(capacity==3) {
        rv::tick(&editor,&editor,snap,0,opt,false,false,{},nullptr,true);
        require(rv::ram_preview_status().empty(),"Transport did not preempt RAM playback");
    } else {
        rv::toggle_ram_preview(.1,.4);
        require(rv::ram_preview_status().empty(),"RAM preview did not stop");
        // Stopped seeks receive Result.cached->canvas, not a new display transform.
        previewPixels.clear();
        ticks_until([]{return !previewPixels.empty();},[&]{
            rv::tick(&editor,&editor,snap,.1,opt,false,false);
        },"Stopped CPU cache hit did not reach paint");
        require(previewPixels==seen.front(),"Stopped CPU cache hit lost its canvas");
        previewPixels.clear();*replace=true;
        ticks_until([]{return !previewPixels.empty();},[&]{
            rv::tick(&editor,&editor,snap,.4,opt,false,false);
        },"Source change during stopped seek stalled the caret");
        require(!*replace && previewPixels[32*96+48]==colors[4],"Replacement did not retry the selected frame");
        require(rv::native_history_coverage(&editor,.1,.5,100,"").find("r\t")==std::string::npos,
                "Changed dependency left an obsolete interval");
    }
    rv::shutdown();
    require(!opt.preview_quota->used(Tier::history),"CPU preview retained image after close");
    std::cout<<"CPU RAM preview: "<<capacity<<"/3 frames, two pixel-identical paint passes, exact coverage and release\n";
    if(capacity!=3)return;
    // Repeat on fresh sessions so pressure or a failed start cannot inherit
    // a previous frame, footer or retained range.
    const auto begin=[&] {
        rv::show();previewIssue=false;previewPixels.clear();
        require(rv::toggle_ram_preview(.1,.4,&editor),"Failed to queue cancellation fixture");
    };
    const auto loop=[&] {
        begin();
        ticks_until([]{return rv::ram_preview_status().find("RAM loop")!=std::string::npos;},
                    tick,"Cancellation fixture failed to start");
    };
    const auto ordinary=[&](unsigned color) {
        previewPixels.clear();
        ticks_until([]{return rv::ram_preview_status().empty() && !previewPixels.empty();},
                    tick,"Invalidated preview did not return to the stopped caret");
        require(previewPixels.size()==bytes/4 && previewPixels[32*96+48]==color,"Invalidated frame replaced ordinary display");
        require(rv::native_history_coverage(&editor,.1,.4,100,"").find("r\t")==std::string::npos,
                "Invalidated frames stayed visible in timeline");
        rv::shutdown();
        require(!opt.preview_quota->used(Tier::history),"Invalidated preview leaked retained bytes");
    };
    rv::show();
    auto stale=std::make_shared<host::PreparedProject>(*snap);
    require(rv::toggle_ram_preview(.1,.4,&editor,stale),"Could not queue prior revision");
    ordinary(colors[0]);
    loop();rawKey=true;ordinary(colors[0]);
    loop();
    auto edited=std::make_shared<host::PreparedProject>(*snap);
    ++edited->revision;edited->scene.tracks.front().clips.front().rgb=0x00ffff;
    snap=std::move(edited);ordinary(0x00ffff);
    loop();opt.preview_quota->observe([]{return preview_ram::HostRam{4*GiB,MiB};});ordinary(0x00ffff);
    opt.preview_quota->observe([]{return preview_ram::HostRam{8*GiB,6*GiB};});opt.preview_quota->configure(0,false);
    begin();ordinary(0x00ffff);
    require(previewIssue,"Zero quota did not explain the failed preview in the Viewer footer");
}
}
int main(){
    const auto base=std::filesystem::temp_directory_path()/("reamier-viewer-trace-test-"+std::to_string(perf::ns()));
    struct Clean {
        std::filesystem::path path;
        ~Clean(){release=true;rv::shutdown();std::error_code ignored;std::filesystem::remove_all(path,ignored);}
    } cleanup{base};
    try {
        std::filesystem::create_directory(base);
        auto a=std::make_shared<host::PreparedProject>();
        auto& scene=a->scene;scene.width=96;scene.height=64;scene.frame_rate=30;
        Clip clip;clip.kind=LayerKind::solid;clip.id=clip.take_id=clip.participant_id="solid";
        clip.rgb=0xff0000;clip.range={0,1};
        VideoTrack track;track.id="sample";track.clips={clip};scene.tracks={track};
        scene.cancelled=[] {
            entered=true;
            while(!release.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return false;
        };
        auto b=std::make_shared<host::PreparedProject>(*a);
        b->scene.cancelled={};b->scene.tracks[0].clips[0].rgb=0x0000ff;
        int owner_a=1,owner_b=2;
        rv::show();rv::start_performance_capture();
        // The new worker may still own its mailbox during the first tick.
        ticks_until([]{return entered.load();},[&]{rv::tick(&owner_a,&owner_a,a,0,RendererOptions{},false,false);},
                    "worker never entered compositor");
        // Change the generation while the earlier render is still blocked.
        rv::tick(&owner_b,&owner_b,b,0,RendererOptions{},false,false);
        rv::tick(&owner_b,&owner_b,b,0,RendererOptions{},false,false); // B queued behind blocked A.
        release=true;
        auto limit=Clock::now()+std::chrono::seconds(2);
        while(!paints && Clock::now()<limit) {
            rv::tick(&owner_b,&owner_b,b,0,RendererOptions{},false,false);
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        require(paints==1,"stale frame was painted or new frame not painted");
        rv::tick(&owner_b,&owner_b,b,0,RendererOptions{},false,false);
        const auto saved=rv::save_performance_capture(base.u8string().c_str());
        const auto split=saved.find('\n');
        require(split!=std::string::npos,"Viewer trace not saved");
        std::ifstream input(std::filesystem::u8path(saved.substr(split+1)));
        std::string line;std::getline(input,line);
        const auto csvline=[](std::string s){
            std::vector<std::string> out;std::istringstream in(std::move(s));
            std::string one;while(std::getline(in,one,','))out.push_back(one);
            return out;
        };
        const auto header=csvline(line);
        const auto worker=std::size_t(std::find(header.begin(),header.end(),"worker_count")-header.begin());
        require(worker<header.size(),"missing phases");
        std::string initial,subsequent;
        bool busy=false,stale=false,accepted=false,repeat=false;
        while(std::getline(input,line)){
            const auto row=csvline(line);
            require(row.size()==header.size(),"Viewer trace CSV row shape");
            if(row[2]=="submitted"){
                if(initial.empty())initial=row[1];else subsequent=row[1];
            }else if(row[2]=="busy")busy=true;
            else if(row[2]=="repeat")repeat=true;
            else if(row[2]=="stale")stale=row[1]==initial && row[worker]=="1" && row[15]=="0";
            else if(row[2]=="accepted")accepted=row[1]==subsequent && row[worker]=="1" && row[15]=="1" &&
                std::stoull(row[18])>=std::stoull(row[17]) && std::stoull(row[19])>=std::stoull(row[18]);
        }
        require(busy && stale && accepted && repeat,"Viewer correlation or CPU handoff mismatch");
        rv::shutdown();entered=false;release=false;paints=0;expected=0x00ff00;
        // Same root, project and Snapshot. The *caret* supersedes A. In the
        // old path this kept the generation number and painted stale red.
        auto scrub=std::make_shared<host::PreparedProject>(*a);
        auto& scr= scrub->scene.tracks[0].clips;
        scr[0].range={0,Time(1,2)};
        auto green=scr[0];green.rgb=0x00ff00;green.range={Time(1,2),1};
        green.id=green.take_id=green.participant_id="later";
        scr.push_back(green);
        rv::show();
        const auto tick_red=[&]{rv::tick(&owner_a,&owner_a,scrub,0,RendererOptions{},false,false);};
        const auto tick_green=[&]{rv::tick(&owner_a,&owner_a,scrub,.5,RendererOptions{},false,false);};
        ticks_until([]{return entered.load();},tick_red,"Earlier cursor frame did not reach compositor");
        tick_green();release=true;
        ticks_until([]{return paints==1;},tick_green,"Same-context newest cursor did not paint green");
        rv::shutdown();entered=false;release=false;paints=0;expected=0x0000ff;
        // A renderer can fail after a UI request becomes obsolete. Its
        // diagnostic must not replace the still-current Viewer B footer.
        auto fails=std::make_shared<host::PreparedProject>(*a);
        fails->scene.cancelled=[]{
            entered=true;
            while(!release.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            throw std::runtime_error("Stale synthetic A error");
            return false;
        };
        rv::show();
        ticks_until([]{return entered.load();},[&]{rv::tick(&owner_a,&owner_a,fails,0,RendererOptions{},false,false);},
                    "Stale error fixture did not reach renderer");
        const auto tick_blue=[&]{rv::tick(&owner_a,&owner_a,b,0,RendererOptions{},false,false);};
        tick_blue();release=true;
        ticks_until([]{return paints==1;},tick_blue,"New blue frame did not replace stale renderer error");
        require(wrong_paints==0,"A stale red frame or incorrect dimensions reached actual Viewer paint");
        require(!old_error,"Stale renderer error entered the Viewer footer");
        std::cout<<"Actual Viewer tick: queued, busy, stale generation, accepted CPU handoff, exact same-context scrub, stale error suppressed, repeat; CSV IDs and worker timeline matched\n";
        rv::shutdown();
        // Cancel while the very first preview frame is inside the compositor.
        // The timer must still admit another tab without waiting for it.
        entered=false;release=false;paints=0;
        RendererOptions opt;opt.preview_quota=std::make_shared<preview_ram::Quota>();
        opt.preview_quota->configure(preview_ram::MiB,false);opt.preview_quota->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
        rv::show();require(rv::toggle_ram_preview(0,.1,&owner_a),"Could not queue blocked preview");
        ticks_until([]{return entered.load();},[&]{rv::tick(&owner_a,&owner_a,a,0,opt,false,false);},
                    "RAM preparation never reached compositor");
        const auto pending=rv::native_history_coverage(&owner_a,0,.1,100,"");
        require(pending.find("r\t")==std::string::npos && pending.find("g\t")==std::string::npos,
                "Pending frame counted as generated");
        const auto other=[&]{rv::tick(&owner_b,&owner_b,b,0,opt,false,false);};
        other();release=true;
        require(rv::ram_preview_status().empty(),"Switching tabs kept an old RAM job");
        ticks_until([]{return paints==1;},other,"Tab switch failed to resume ordinary display");
        require(!wrong_paints,"Obsolete RAM frame painted over the new tab");
        rv::shutdown();previewTest=true;
        idlePlayback();idlePreemption();cpuPreview(3,base);cpuPreview(0,base);cpuPreview(2,base);staticBudget();
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
