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
void Window::paint(const std::vector<unsigned>& frame,const std::string&,const chrome::State& ui){
    old_error=old_error || ui.status.find("Stale synthetic A error")!=std::string::npos;
    if(ui.issue && ui.status.find("RAM")!=std::string::npos)previewIssue=true;
    if(frame.empty()) return;
    if(previewTest){previewPixels=frame;return;}
    if(frame.size()!=96u*64u || frame[32u*96u+48u]!=expected) ++wrong_paints;
    else ++paints;
}
Window::~Window()=default;
bool present(const Target&,VulkanPreview,int,int,const PresentAdmission&){return false;}
bool edit(Settings&,char){return false;}
void lock(){}
}
namespace {
void staticBudget() {
    constexpr auto bytes=96*64*4;
    auto p=std::make_shared<host::PreparedProject>();
    auto& s=p->scene;s.width=96;s.height=64;s.frame_rate=30;
    Clip c;c.id=c.take_id=c.participant_id="card";c.range={0,3600};c.kind=LayerKind::solid;
    VideoTrack track;track.id="title";track.clips={c};s.tracks={track};
    RendererOptions opts;opts.backend=RenderBackend::cpu;opts.preview_bytes=bytes;
    auto q=opts.preview_quota=std::make_shared<preview_ram::Quota>();
    q->configure(bytes,false);q->claim_sample(UINT64_MAX);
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
    opt.preview_quota->claim_sample(UINT64_MAX);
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
    loop();opt.preview_quota->observe({4*GiB,MiB});ordinary(0x00ffff);
    opt.preview_quota->observe({8*GiB,6*GiB});opt.preview_quota->configure(0,false);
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
        rv::tick(&owner_a,&owner_a,a,0,RendererOptions{},false,false);
        auto limit=Clock::now()+std::chrono::seconds(2);
        while(!entered && Clock::now()<limit)std::this_thread::sleep_for(std::chrono::milliseconds(2));
        require(entered,"worker never entered compositor");
        // Change the generation while the earlier render is still blocked.
        rv::tick(&owner_b,&owner_b,b,0,RendererOptions{},false,false);
        rv::tick(&owner_b,&owner_b,b,0,RendererOptions{},false,false); // B queued behind blocked A.
        release=true;
        limit=Clock::now()+std::chrono::seconds(2);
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
        opt.preview_quota->configure(preview_ram::MiB,false);opt.preview_quota->claim_sample(UINT64_MAX);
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
        cpuPreview(3,base);cpuPreview(0,base);cpuPreview(2,base);staticBudget();
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
