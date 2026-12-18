// SPDX-License-Identifier: GPL-3.0-or-later
// Keep the session and frame internals private in production.
#include "viewer.cpp"
#include <iostream>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
namespace rv {
bool edit(Settings&,char){return false;}
void lock(){}
void smoke(){
    Window window;window.open();window.poll();
    auto project=std::make_shared<host::PreparedProject>();
    auto& scene=project->scene;scene.width=scene.height=16;
    Clip c;c.id=c.take_id=c.participant_id="one";c.source_id="generated";
    c.range={reamier::Time(0),reamier::Time(1)};c.kind=LayerKind::solid;c.rgb=0xff0000;
    VideoTrack tr;tr.id="video";tr.clips.push_back(c);scene.tracks.push_back(tr);
    Target target{window.platform,window.canvas,window.w,window.h};
    RendererOptions opts;opts.backend=RenderBackend::gpu;opts.allow_software_vulkan=opts.software_only=true;
    Settings s;
    Engine engine;
    for(int i=0;i<2;++i){
        auto first=engine.draw(project,reamier::Time(i,25),opts,target,s,{});
        if(!first.gpu || !first.pixels.empty()) throw std::runtime_error("Presentation failed: "+engine.renderer->diagnostics().active_backend);
    }
    auto d=static_cast<Display*>(window.platform);
    XSync(d,False);
    auto screen=XGetImage(d,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0xff0000) throw std::runtime_error("Wrong Vulkan pixel");
    XDestroyImage(screen);
    s.inspect=true;
    auto a=engine.draw(project,reamier::Time(0),opts,target,s,{});
    if(!a.image || a.image->at(1,1)[0]!=1.f) throw std::runtime_error("Working pixel missing");
    s.mode=3;
    auto diff=engine.draw(project,reamier::Time(0),opts,target,s,a.image);
    if(diff.pixels[size_t(window.h/2)*window.w+window.w/2]) throw std::runtime_error("A-A is not black");
    s.mode=0;s.roi=true;s.x1=s.y1=2;
    auto cropped=engine.draw(project,reamier::Time(0),opts,target,s,{});
    if(cropped.pixels[size_t(window.h/2)*window.w+window.w/2]!=0x121417) throw std::runtime_error("ROI leak");
    std::cout<<"Vulkan surface, FP32, difference and ROI passed\n";
}
}
int main(){try{rv::smoke();}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
