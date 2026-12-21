// SPDX-License-Identifier: GPL-3.0-or-later
#include <fstream>
#include <cstdio>
// Keep the session and frame internals private in production.
#include "../../src/host/viewer.cpp"
#include <iostream>
#include <thread>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
namespace rv {
bool edit(Settings&,char){return false;}
void lock(){}
template<class Expected>
bool presentedPixel(::Display* d, const Window& window,int x,int y,Expected expected){
    // X11 can expose the previous WSI image briefly after queue presentation.
    // Wait for the observed image, without relaxing any pixel expectation.
    for(int retry=0;retry<25;++retry){
        XSync(d,False);
        auto* screen=XGetImage(d,window.canvas,x,y,1,1,AllPlanes,ZPixmap);
        if(screen){
            const unsigned rgb=XGetPixel(screen,0,0)&0xffffff;
            XDestroyImage(screen);
            if(expected(rgb)) return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}
void smoke(const char* video){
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
    // Exercise the visible chrome on the same native window and prove that
    // hovering and repainting it cannot enqueue a rendering input, nor overwrite
    // the existing direct Vulkan surface.
    const auto chromeLayout=chrome::layout(window.w,window.bar(),window.dpi,0);
    const auto firstButton=chromeLayout.buttons[0];
    const auto secondButton=chromeLayout.buttons[1];
    chrome::State state;
    state.status="sRGB display";state.meta="100% fit   |   F 1   |   Vulkan";
    window.paint({},"Viewer smoke",state);
    window.dirty=false; // The session has received the initial configure/expose.
    auto toolbarPixel=[&](int x,int y) {
        XSync(d,False);
        auto frame=XGetImage(d,window.handle,x,y,1,1,AllPlanes,ZPixmap);
        if(!frame)throw std::runtime_error("Native toolbar surface unavailable");
        auto rgb=XGetPixel(frame,0,0)&0xffffff;
        XDestroyImage(frame);
        return rgb;
    };
    const auto selected=toolbarPixel(firstButton.x+1,firstButton.y+1);
    const auto idle=toolbarPixel(secondButton.x+1,secondButton.y+1);
    window.pointer(secondButton.x+1,secondButton.y+1,0);
    if(!window.chromeDirty || !window.keys.empty() || window.dirty)
        throw std::runtime_error("Hover invalidated image or generated a key");
    window.paint({},"Viewer smoke",state);
    const auto hover=toolbarPixel(secondButton.x+1,secondButton.y+1);
    if(selected==idle || idle==hover || selected==hover ||
       !presentedPixel(d,window,window.w/2,window.h/2,[](unsigned px){return px==0xff0000;}))
        throw std::runtime_error("Chrome repaint changed presented image or did not mark state");
    window.pointer(secondButton.x+1,secondButton.y+1,1);
    window.pointer(secondButton.x+2,secondButton.y+1,1);
    window.pointer(secondButton.x+1,window.bar()+4,1);
    if(window.keys!="b" || window.buttons)throw std::runtime_error("Toolbar click leaked into canvas drag");
    window.pointer(secondButton.x+1,window.bar()+4,0);window.keys.clear();
    const int originalWidth=window.w,originalHeight=window.h+2*window.bar();
    window.resize(235,originalHeight);
    const auto narrow=chrome::layout(window.w,window.bar(),window.dpi,0);
    const auto pager=narrow.buttons[narrow.count-1];
    if(pager.id!=chrome::more || narrow.pages<2)throw std::runtime_error("Missing narrow-toolbar paging");
    window.pointer(pager.x,pager.y,1);
    window.pointer(pager.x,pager.y,0);
    if(window.page!=1 || !window.keys.empty() || window.h!=target.h)
        throw std::runtime_error("Pager action changed canvas height or queued render input");
    window.page=0;window.resize(originalWidth,originalHeight);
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
    if(!presentedPixel(d,window,window.w/2,window.h/2,[](unsigned pixel){return pixel==0xffffff;}))
        throw std::runtime_error("Missing alpha overlay");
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
    auto movie=std::make_shared<host::PreparedProject>();
    movie->scene.width=32;movie->scene.height=18;movie->scene.frame_rate=24;
    MediaAsset asset;
    asset.id="movie";asset.path=video;asset.content_hash="synthetic-mp4";
    asset.width=32;asset.height=18;asset.frame_rate=24;
    asset.logical_extent=TimeRange{0,1};asset.normalized_frame_count=24;
    movie->scene.media={asset};
    Clip item;item.id=item.take_id=item.participant_id="mp4-item";
    item.source_id=asset.id;item.range={0,1};item.kind=LayerKind::media;
    VideoTrack mediaTrack;mediaTrack.id="mp4-video";mediaTrack.clips={item};
    movie->scene.tracks={mediaTrack};
    auto checkColor=[](unsigned rgb,bool red) {
        return ((rgb>>(red?16:8))&255u)>240u &&
               ((rgb>>(red?8:16))&255u)<8u && (rgb&255u)<8u;
    };
    Engine mp4;
    for(auto backend:{RenderBackend::cpu,RenderBackend::gpu}) {
        opts.backend=backend;
        for(auto t:{reamier::Time(1,4),reamier::Time(3,4)}) {
            auto frame=mp4.draw(movie,t,opts,target,Settings{},{});
            if(frame.mediaNotice!=MediaNotice::picture)throw std::runtime_error("Prepared MP4 not ready");
            unsigned rgb=0;
            if(backend==RenderBackend::gpu) {
                if(!frame.gpu || frame.image)throw std::runtime_error("Prepared MP4 did not reach direct Presenter");
                if(!presentedPixel(d,window,window.w/2,window.h/2,
                    [&](unsigned pixel){return checkColor(pixel,t==reamier::Time(1,4));}))
                    throw std::runtime_error("Wrong prepared MP4 Vulkan surface pixel");
            } else {
                if(frame.gpu || !frame.image)throw std::runtime_error("Prepared MP4 did not reach CPU Viewer");
                rgb=frame.pixels.at(size_t(window.h/2)*window.w+window.w/2);
                if(!checkColor(rgb,t==reamier::Time(1,4)))throw std::runtime_error("Wrong prepared MP4 CPU Viewer pixel");
            }
        }
    }
    std::cout<<"Vulkan surface, FP32, difference, ROI and prepared H.264 MP4 passed\n";
}
}
int main(int argc,char** argv){if(argc!=2)return 2;try{rv::smoke(argv[1]);}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
