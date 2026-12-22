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
int paints=0;
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
}
namespace reamier::host {
std::optional<double> SampledParameter::sample(double) const {return {};} // No automation in this fixture.
}
namespace rv {
void Window::open(){w=96;h=64;}
void Window::poll(){}
void Window::paint(const std::vector<unsigned>& frame,const std::string&,const chrome::State&){
    if(!frame.empty()){require(frame.size()==96u*64u && frame[32u*96u+48u]==0x0000ff,"bad dimensions or stale red painted");++paints;}
}
Window::~Window()=default;
bool present(const Target&,VulkanPreview,int,int){return false;}
bool edit(Settings&,char){return false;}
void lock(){}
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
        std::cout<<"Actual Viewer tick: queued, busy, stale generation, accepted CPU handoff, repeat; CSV IDs and worker timeline matched\n";
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
