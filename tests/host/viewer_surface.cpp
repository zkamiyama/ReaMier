// SPDX-License-Identifier: GPL-3.0-or-later
#include <fstream>
#include <cstdio>
// Keep the session and frame internals private in production.
#include "../../src/host/viewer.cpp"
#include <iostream>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
namespace rv {
bool edit(Settings&,char){return false;}
void lock(){}
void smoke(){
    rv::Window window;window.open();window.poll();
    auto project=std::make_shared<host::PreparedProject>();
    auto& scene=project->scene;scene.width=scene.height=16;
    Clip c;c.id=c.take_id=c.participant_id="one";c.source_id="generated";
    c.range={reamier::Time(0),reamier::Time(1)};c.kind=LayerKind::solid;c.rgb=0xff0000;
    VideoTrack tr;tr.id="video";tr.clips.push_back(c);scene.tracks.push_back(tr);
    {
        auto& clip=scene.tracks.front().clips.front();
        clip.effects={Effect{"anchor","reamier.vignette",true,{},{}},
                      Effect{"move","reamier.transform",true,{{"translate_x",2}}, {}}};
        scene.tracks.front().effects={Effect{"resize","reamier.transform",true,{{"scale_x",2}}, {}}};
        auto matrix=guideMatrix(*project,reamier::Time(0),"anchor");
        if(!matrix || map_handle(*matrix,.75,.5,16,16).first!=.5 ||
           guideMatrix(*project,reamier::Time(0),"absent"))
            throw std::runtime_error("Viewer transform chain");
        clip.effects.clear();
        scene.tracks.front().effects.clear();
    }
    Target target{window.platform,window.canvas,window.w,window.h};
    RendererOptions opts;opts.backend=RenderBackend::gpu;opts.allow_software_vulkan=opts.software_only=true;
    Settings s;
    Engine engine;
    for(int i=0;i<2;++i){
        auto first=engine.draw(project,reamier::Time(i,25),opts,target,s,{});
        if(!first.gpu || !first.pixels.empty()) throw std::runtime_error("Presentation failed: "+engine.renderer->diagnostics().active_backend);
    }
    auto d=static_cast<::Display*>(window.platform);
    XSync(d,False);
    auto screen=XGetImage(d,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0xff0000) throw std::runtime_error("Wrong Vulkan pixel");
    XDestroyImage(screen);
    target.guide.points={{window.w/2,window.h/2},{window.w/4,window.h/4}};
    auto guide=engine.draw(project,reamier::Time(0),opts,target,s,{});
    if(!guide.gpu || guide.image || !guide.pixels.empty()) throw std::runtime_error("Guide forced readback");
    XSync(d,False);
    screen=XGetImage(d,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0x00ffff) throw std::runtime_error("Missing GPU guide");
    XDestroyImage(screen);
    screen=XGetImage(d,window.canvas,window.w/4,window.h/4,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0x00ffff) throw std::runtime_error("Missing second GPU guide");
    XDestroyImage(screen);
    target.guide={};
    scene.tracks[0].effects={Effect{"probe","reamier.invert",true,{}, {}}};
    s.overlayId="probe";s.overlayMode=1;
    auto diagnostic=engine.draw(project,reamier::Time(0),opts,target,s,{});
    if(!diagnostic.gpu || diagnostic.image || !diagnostic.pixels.empty()) throw std::runtime_error("Overlay forced readback");
    XSync(d,False);
    screen=XGetImage(d,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0xffffff) throw std::runtime_error("Missing alpha overlay");
    XDestroyImage(screen);
    s.overlayMode=6;
    auto custom=engine.draw(project,reamier::Time(0),opts,target,s,{});
    if(!custom.gpu || custom.image || !custom.pixels.empty()) throw std::runtime_error("Package guide forced readback");
    XSync(d,False);
    screen=XGetImage(d,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0xffffff) throw std::runtime_error("Missing Invert guide");
    XDestroyImage(screen);
    s.overlayMode=4;
    auto hist=engine.draw(project,reamier::Time(0),opts,target,s,{});
    if(!hist.gpu || hist.image || !hist.pixels.empty()) throw std::runtime_error("Histogram forced readback");
    XSync(d,False);
    // Inverted solid red is cyan. Peak RGB is one, so only the last bin is lit.
    const int span=std::min(window.w,window.h);
    for(int bin:{8,15}) {
        screen=XGetImage(d,window.canvas,(window.w-span)/2+(2*bin+1)*span/32,window.h/2,1,1,AllPlanes,ZPixmap);
        if(!screen || ((XGetPixel(screen,0,0)&0xffffff)==0x00ffff)!=(bin==15))
            throw std::runtime_error("Histogram peak bin");
        XDestroyImage(screen);
    }
    scene.frame_rate=25;
    scene.tracks[0].effects={Effect{"ramp","reamier.gradient_ramp",true,{{"offset",0}},{}},
                             Effect{"motion","reamier.stabilization",true,{{"similarity",1}}, {}}};
    project->automation.push_back({"ramp","offset",0,std::make_shared<const std::vector<double>>(std::vector<double>{0,.125})});
    s.overlayId="motion";s.overlayMode=5;
    auto motion=engine.draw(project,reamier::Time(1,25),opts,target,s,{});
    if(!motion.gpu || motion.image || !motion.pixels.empty()) throw std::runtime_error("Motion guide forced readback");
    XSync(d,False);
    screen=XGetImage(d,window.canvas,(window.w-span)/2+7*span/32,(window.h-span)/2+7*span/32,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0x00ffff) throw std::runtime_error("Missing motion guide");
    XDestroyImage(screen);
    project->automation.clear();
    scene.tracks[0].effects.clear();s.overlayId.clear();s.overlayMode=0;
    s.inspect=true;
    auto a=engine.draw(project,reamier::Time(0),opts,target,s,{});
    if(!a.image || a.image->at(1,1)[0]!=1.f) throw std::runtime_error("Working pixel missing");
    s.mode=3;
    auto diff=engine.draw(project,reamier::Time(0),opts,target,s,a.image);
    if(diff.pixels[size_t(window.h/2)*window.w+window.w/2]) throw std::runtime_error("A-A is not black");
    s.mode=0;s.roi=true;s.x1=s.y1=2;
    auto cropped=engine.draw(project,reamier::Time(0),opts,target,s,{});
    if(cropped.pixels[size_t(window.h/2)*window.w+window.w/2]!=0x121417) throw std::runtime_error("ROI leak");
#ifdef REAMIER_VIEWER_OCIO
    const char* path="reamier-viewer-test.ocio";
    std::ofstream(path)<<R"(ocio_profile_version: 2
roles:
  default: ACEScg
  scene_linear: ACEScg
displays:
  Monitor:
    - !<View> {name: Grade, colorspace: output}
looks:
  - !<Look>
    name: Dim
    process_space: ACEScg
    transform: !<MatrixTransform> {matrix: [0.5,0,0,0,0,0.5,0,0,0,0,0.5,0,0,0,0,1]}
colorspaces:
  - !<ColorSpace>
    name: ACEScg
    bitdepth: 32f
    isdata: false
  - !<ColorSpace>
    name: output
    bitdepth: 32f
    isdata: false
    from_scene_reference: !<MatrixTransform> {matrix: [0.5,0,0,0,0,0.5,0,0,0,0,0.5,0,0,0,0,1]}
)";
    Settings grade;grade.path=path;grade.display="Monitor";grade.view="Grade";
    auto red=[&](){return ColorDisplay(grade).color({1,0,0,1},4,grade,false)>>16;};
    if(red()!=128)throw std::runtime_error("Display and view not applied");
    grade.look="Dim";
    if(red()!=64)throw std::runtime_error("Look not applied");
    grade.exposure=1;grade.gamma=2;
    if(red()!=180)throw std::runtime_error("Exposure and gamma order");
    grade.channel=4;
    if(red()!=255)throw std::runtime_error("OCIO changed alpha");
    if(!scene.ocio_config.empty() || !scene.ocio_view.empty())throw std::runtime_error("Viewer changed scene");
    std::remove(path);
#endif
    std::cout<<"Vulkan surface, FP32, difference and ROI passed\n";
}
}
int main(){try{rv::smoke();}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
