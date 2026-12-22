// SPDX-License-Identifier: GPL-3.0-or-later
#include <fstream>
#include <cstdio>
#include <cstdlib>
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
    requests::Admission admission;
    requests::Count seq=0;
    const auto viewerDraw=[&](reamier::Time time,std::shared_ptr<Image> b={}) {
        return engine.draw(Work{project,time,opts,target,s,std::move(b),
                               {admission.epoch(),++seq,0,false},{}},admission);
    };
    for(int i=0;i<2;++i){
        auto first=viewerDraw(reamier::Time(i,25));
        if(!first.gpu || !first.pixels.empty()) throw std::runtime_error("Presentation failed: "+engine.renderer->diagnostics().active_backend);
    }
    auto d=static_cast<::Display*>(window.platform);
    XSync(d,False);
    auto screen=XGetImage(d,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0xff0000) throw std::runtime_error("Wrong Vulkan pixel");
    XDestroyImage(screen);
    auto canvasPixel=[&]{
        XSync(d,False);
        auto image=XGetImage(d,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
        if(!image)throw std::runtime_error("Native video surface unavailable");
        const auto rgb=XGetPixel(image,0,0)&0xffffff;XDestroyImage(image);return rgb;
    };
    // Invalidate after real acquisition and transfer, immediately at the
    // present boundary, not just before entering the renderer. This rejected
    // native buffer must never overwrite the last completed native pixels.
    scene.tracks[0].clips[0].rgb=0x0000ff;
    requests::Stamp rejected{admission.epoch(),++seq,0,false};
    bool reached=false,stalePresented=false;
    engine.renderer->present(scene,reamier::Time(2,25),[&](VulkanPreview out,int width,int height){
        stalePresented=present(target,out,width,height,[&]{
            reached=true;admission.invalidate();return admission.commit(rejected,perf::ns());
        });
    });
    if(!reached || stalePresented || canvasPixel()!=0xff0000)
        throw std::runtime_error("Late stale Vulkan buffer reached the canvas or erased the prior frame");
    scene.tracks[0].clips[0].rgb=0x00ff00;
    if(!viewerDraw(reamier::Time(3,25)).gpu || canvasPixel()!=0x00ff00)
        throw std::runtime_error("Rejected acquired swapchain image prevented later green presentation");
    scene.tracks[0].clips[0].rgb=0xff0000;
    if(!viewerDraw(reamier::Time(4,25)).gpu || canvasPixel()!=0xff0000)
        throw std::runtime_error("Replacement swapchain did not continue presenting");
    // Exercise the visible chrome on the same native window and prove that
    // hovering and repainting it cannot enqueue a rendering input, nor overwrite
    // the existing direct Vulkan surface.
    auto captureChrome=[&](const char* suffix){
        const auto prefix=std::getenv("REAMIER_VIEWER_CAPTURE");
        if(!prefix || !*prefix)return;
        XSync(d,False);
        auto image=XGetImage(d,window.handle,0,0,window.w,window.bar(),AllPlanes,ZPixmap);
        if(!image)throw std::runtime_error("Couldn't capture native synthetic toolbar");
        std::ofstream file(std::string(prefix)+suffix+".ppm",std::ios::binary);
        file<<"P6\n"<<window.w<<" "<<window.bar()<<"\n255\n";
        for(int y=0;y<window.bar();++y)for(int x=0;x<window.w;++x){
            const auto px=XGetPixel(image,x,y);
            const char channels[]={char((px>>16)&255),char((px>>8)&255),char(px&255)};
            file.write(channels,3);
        }
        XDestroyImage(image);
        if(!file)throw std::runtime_error("Couldn't write native synthetic toolbar");
    };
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
    captureChrome("-wide");
    const auto selected=toolbarPixel(firstButton.x+1,firstButton.y+1);
    const auto idle=toolbarPixel(secondButton.x+1,secondButton.y+1);
    window.pointer(secondButton.x+1,secondButton.y+1,0);
    if(!window.chromeDirty || !window.keys.empty() || window.dirty)
        throw std::runtime_error("Hover invalidated image or generated a key");
    window.paint({},"Viewer smoke",state);
    const auto hover=toolbarPixel(secondButton.x+1,secondButton.y+1);
    // Check physically presented native UI pixels, not just the cached mask.
    const auto compareIcon=std::find_if(chromeLayout.buttons.begin(),
        chromeLayout.buttons.begin()+chromeLayout.count,[](const auto& box){
            return box.id>=0 && chrome::controls[box.id].icon==chrome::Icon::difference;
        });
    if(compareIcon==chromeLayout.buttons.begin()+chromeLayout.count)
        throw std::runtime_error("Difference icon not present in wide toolbar");
    const int size=chrome::scaled(chrome::icon_logical_size,window.dpi);
    const int x=compareIcon->x+(compareIcon->w-size)/2,y=compareIcon->y+(compareIcon->h-size)/2;
    XSync(d,False);
    auto iconImage=XGetImage(d,window.handle,x,y,size,size,AllPlanes,ZPixmap);
    if(!iconImage)throw std::runtime_error("Native icon surface unavailable");
    int intermediate=0;
    for(int j=0;j<size-1;++j)
        for(int i=0;i<size;++i){
            const auto rgb=XGetPixel(iconImage,i,j)&0xffffff;
            if(rgb!=0x262a2f && rgb!=0xe7ebf0)++intermediate;
        }
    XDestroyImage(iconImage);
    if(intermediate<3 || canvasPixel()!=0xff0000)
        throw std::runtime_error("No native SVG edge coverage, or modified Vulkan canvas");
    std::cout<<"Native Viewer SVG "<<size<<" px: "<<intermediate<<" intermediate edge pixels\n";

    if(selected==idle || idle==hover || selected==hover || canvasPixel()!=0xff0000)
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
    window.paint({},"Viewer smoke",state);
    captureChrome("-narrow");
    window.page=0;window.resize(originalWidth,originalHeight);
    target.guide.points={{window.w/2,window.h/2},{window.w/4,window.h/4}};
    auto guide=viewerDraw(reamier::Time(0));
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
    auto diagnostic=viewerDraw(reamier::Time(0));
    if(!diagnostic.gpu || diagnostic.image || !diagnostic.pixels.empty()) throw std::runtime_error("Overlay forced readback");
    XSync(d,False);
    screen=XGetImage(d,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0xffffff) throw std::runtime_error("Missing alpha overlay");
    XDestroyImage(screen);
    s.overlayMode=6;
    auto custom=viewerDraw(reamier::Time(0));
    if(!custom.gpu || custom.image || !custom.pixels.empty()) throw std::runtime_error("Package guide forced readback");
    XSync(d,False);
    screen=XGetImage(d,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0xffffff) throw std::runtime_error("Missing Invert guide");
    XDestroyImage(screen);
    s.overlayMode=4;
    auto hist=viewerDraw(reamier::Time(0));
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
    auto motion=viewerDraw(reamier::Time(1,25));
    if(!motion.gpu || motion.image || !motion.pixels.empty()) throw std::runtime_error("Motion guide forced readback");
    XSync(d,False);
    screen=XGetImage(d,window.canvas,(window.w-span)/2+7*span/32,(window.h-span)/2+7*span/32,1,1,AllPlanes,ZPixmap);
    if(!screen || (XGetPixel(screen,0,0)&0xffffff)!=0x00ffff) throw std::runtime_error("Missing motion guide");
    XDestroyImage(screen);
    project->automation.clear();
    scene.tracks[0].effects.clear();s.overlayId.clear();s.overlayMode=0;
    s.inspect=true;
    auto a=viewerDraw(reamier::Time(0));
    if(!a.image || a.image->at(1,1)[0]!=1.f) throw std::runtime_error("Working pixel missing");
    s.mode=3;
    auto diff=viewerDraw(reamier::Time(0),a.image);
    if(diff.pixels[size_t(window.h/2)*window.w+window.w/2]) throw std::runtime_error("A-A is not black");
    s.mode=0;s.roi=true;s.x1=s.y1=2;
    auto cropped=viewerDraw(reamier::Time(0));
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
