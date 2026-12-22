// SPDX-License-Identifier: GPL-3.0-or-later
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <future>
// Keep the session and frame internals private in production.
#include "../../src/host/viewer.cpp"
#include <iostream>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
namespace rv {
bool edit(Settings&,char){return false;}
void lock(){}
void smoke(){
    XInitThreads();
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
    const auto compose=[&](reamier::Time time,std::shared_ptr<Image> b={}) {
        return engine.draw(Work{project,time,opts,target,s,std::move(b),
                               {admission.epoch(),++seq,0,false},{}},admission);
    };
    const auto viewerDraw=[&](reamier::Time time,std::shared_ptr<Image> b={}) {
        auto result=compose(time,std::move(b));
        if(result.completed) result.gpu=std::move(result.completed).consume([&](VulkanPreview v,int width,int height){
            return present(target,v,width,height);
        });
        return result;
    };
    for(int i=0;i<2;++i){
        auto first=viewerDraw(reamier::Time(i,25));
        if(!first.gpu || !first.pixels.empty()) throw std::runtime_error("Presentation failed: "+engine.renderer->diagnostics().active_backend);
    }
    auto d=static_cast<::Display*>(window.platform);
    const auto canvasPixel=[&](int x,int y){
        XSync(d,False);
        auto image=XGetImage(d,window.canvas,x,y,1,1,AllPlanes,ZPixmap);
        if(!image)throw std::runtime_error("Native video surface unavailable");
        const auto rgb=XGetPixel(image,0,0)&0xffffff;XDestroyImage(image);return rgb;
    };
    const auto center=[&]{return canvasPixel(window.w/2,window.h/2);};
    const auto waitPixel=[&](int x,int y,unsigned long want){
        // vkQueuePresentKHR success is submission, not X11 scan-out. Keep
        // the production WSI worker nonblocking on presentation completion.
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        do {
            if(canvasPixel(x,y)==want)return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }while(std::chrono::steady_clock::now()<until);
        return false;
    };
    const auto waitCenter=[&](unsigned long want){return waitPixel(window.w/2,window.h/2,want);};
    if(!waitCenter(0xff0000))throw std::runtime_error("Wrong Vulkan pixel");
    // Invalidate after real acquisition and transfer, immediately at the
    // present boundary, not just before entering the renderer. This rejected
    // native buffer must never overwrite the last completed native pixels.
    scene.tracks[0].clips[0].rgb=0x0000ff;
    auto blue=compose(reamier::Time(2,25));
    if(!blue.completed || !engine.renderer->preview_busy() || center()!=0xff0000)
        throw std::runtime_error("Completion did not reserve an unpresented native frame");
    requests::Stamp rejected{admission.epoch(),++seq,0,false};
    std::promise<void> reached,proceed;
    auto reachedGate=reached.get_future();
    auto proceedGate=proceed.get_future();
    auto ws=std::async(std::launch::async,[&,lease=std::move(blue.completed)]() mutable {
        return std::move(lease).consume([&](VulkanPreview out,int width,int height){
            return present(target,out,width,height,[&]{
                reached.set_value();
                if(proceedGate.wait_for(std::chrono::seconds(4))!=std::future_status::ready) return false;
                return admission.commit(rejected,perf::ns());
            });
        });
    });
    if(reachedGate.wait_for(std::chrono::seconds(4))!=std::future_status::ready)
        throw std::runtime_error("WSI did not reach its post-copy admission gate");
    // The lease must reject reuse promptly but keep diagnostics accessible.
    // Use a timer bound so a regression cannot deadlock the test.
    auto inspect=std::async(std::launch::async,[&]{
        (void)engine.renderer->diagnostics();
        try { engine.renderer->complete_preview(scene,reamier::Time(3,25)); }
        catch(const RenderError& e){return e.code()==RenderErrorCode::media_not_ready;}
        return false;
    });
    const bool available=inspect.wait_for(std::chrono::milliseconds(700))==std::future_status::ready;
    admission.invalidate();proceed.set_value();
    if(!available || !inspect.get() || ws.get() || engine.renderer->preview_busy() || center()!=0xff0000)
        throw std::runtime_error("Blocked WSI retained frame lock, reused the slot early or presented stale blue");
    scene.tracks[0].clips[0].rgb=0x00ff00;
    if(!viewerDraw(reamier::Time(3,25)).gpu || !waitCenter(0x00ff00))
        throw std::runtime_error("Rejected acquired swapchain image prevented later green presentation");
    scene.tracks[0].clips[0].rgb=0xff0000;
    if(!viewerDraw(reamier::Time(4,25)).gpu || !waitCenter(0xff0000))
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
    if(intermediate<3 || center()!=0xff0000)
        throw std::runtime_error("No native SVG edge coverage, or modified Vulkan canvas");
    std::cout<<"Native Viewer SVG "<<size<<" px: "<<intermediate<<" intermediate edge pixels\n";

    if(selected==idle || idle==hover || selected==hover || center()!=0xff0000)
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
    if(!waitCenter(0x00ffff) || !waitPixel(window.w/4,window.h/4,0x00ffff))
        throw std::runtime_error("Missing Vulkan guides");
    target.guide={};
    scene.tracks[0].effects={Effect{"probe","reamier.invert",true,{}, {}}};
    s.overlayId="probe";s.overlayMode=1;
    auto diagnostic=viewerDraw(reamier::Time(0));
    if(!diagnostic.gpu || diagnostic.image || !diagnostic.pixels.empty()) throw std::runtime_error("Overlay forced readback");
    if(!waitCenter(0xffffff))throw std::runtime_error("Missing alpha overlay");
    s.overlayMode=6;
    auto custom=viewerDraw(reamier::Time(0));
    if(!custom.gpu || custom.image || !custom.pixels.empty()) throw std::runtime_error("Package guide forced readback");
    if(!waitCenter(0xffffff))throw std::runtime_error("Missing Invert guide");
    s.overlayMode=4;
    auto hist=viewerDraw(reamier::Time(0));
    if(!hist.gpu || hist.image || !hist.pixels.empty()) throw std::runtime_error("Histogram forced readback");
    // Inverted solid red is cyan. Wait for the positive witness before
    // checking that the unrelated bin did not also change.
    const int span=std::min(window.w,window.h);
    const auto histogramX=[&](int bin){return (window.w-span)/2+(2*bin+1)*span/32;};
    if(!waitPixel(histogramX(15),window.h/2,0x00ffff) ||
       canvasPixel(histogramX(8),window.h/2)==0x00ffff)
        throw std::runtime_error("Histogram peak bin");
    scene.frame_rate=25;
    scene.tracks[0].effects={Effect{"ramp","reamier.gradient_ramp",true,{{"offset",0}},{}},
                             Effect{"motion","reamier.stabilization",true,{{"similarity",1}}, {}}};
    project->automation.push_back({"ramp","offset",0,std::make_shared<const std::vector<double>>(std::vector<double>{0,.125})});
    s.overlayId="motion";s.overlayMode=5;
    auto motion=viewerDraw(reamier::Time(1,25));
    if(!motion.gpu || motion.image || !motion.pixels.empty()) throw std::runtime_error("Motion guide forced readback");
    if(!waitPixel((window.w-span)/2+7*span/32,(window.h-span)/2+7*span/32,0x00ffff))
        throw std::runtime_error("Missing motion guide");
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
    s.inspect=false;s.roi=false;s.mode=0;
    auto unusable=compose(reamier::Time(5,25));
    if(!unusable.completed || std::move(unusable.completed).consume([&](VulkanPreview v,int w,int h){
        auto no_window=target;no_window.canvas=0;return present(no_window,v,w,h);
    }) || engine.renderer->preview_busy())
        throw std::runtime_error("A missing native target leaked its completed frame");
    auto last=compose(reamier::Time(6,25));
    engine.renderer.reset(); // Destroy the wrapper while the completed frame is still owned.
    if(!last.completed || !std::move(last.completed).consume([&](VulkanPreview v,int w,int h){
        return present(target,v,w,h);
    }) || std::move(last.completed).consume([](VulkanPreview,int,int){return true;}))
        throw std::runtime_error("A live lease lost its renderer or was consumed twice");
    std::cout<<"Vulkan surface, detached lease/reuse/teardown, FP32, difference and ROI passed\n";
}
void viewerRails(){
    auto fixture=std::make_shared<host::PreparedProject>();
    fixture->scene.width=96;fixture->scene.height=64;fixture->scene.frame_rate=25;
    Clip clip;clip.kind=LayerKind::solid;clip.id=clip.participant_id=clip.take_id="rail-solid";
    clip.range={0,1};clip.rgb=0xff0000;
    VideoTrack track;track.id="rail-track";track.clips={clip};fixture->scene.tracks={track};
    auto changed=std::make_shared<host::PreparedProject>(*fixture);
    changed->scene.tracks[0].clips[0].rgb=0x00ff00;
    struct Close {~Close(){rv::shutdown();}} close;
    RendererOptions opt;opt.backend=RenderBackend::gpu;opt.allow_software_vulkan=opt.software_only=true;
    int owner=0;
    const auto* previousFlag=std::getenv("REAMIER_EXPERIMENTAL_GPU_VIEWPORT");
    struct RestoreFlag {
        std::optional<std::string> value;
        ~RestoreFlag(){
            if(value)setenv("REAMIER_EXPERIMENTAL_GPU_VIEWPORT",value->c_str(),1);
            else unsetenv("REAMIER_EXPERIMENTAL_GPU_VIEWPORT");
        }
    } restore{previousFlag?std::optional<std::string>(previousFlag):std::nullopt};
    setenv("REAMIER_EXPERIMENTAL_GPU_VIEWPORT","1",1);
    show();
    const auto visible=[&](const Snapshot& snap,unsigned long rgb){
        const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(12);
        do {
            tick(&owner,&owner,snap,0,opt,false,false);
            if(session && session->gpu && session->shown==snap &&
               session->lastAccepted!=0 && session->lastAccepted==session->wanted.id){
                const auto& window=session->window;
                auto* display=static_cast<::Display*>(window.platform);
                XSync(display,False);
                auto* pixel=XGetImage(display,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
                if(pixel){
                    const auto value=XGetPixel(pixel,0,0)&0xffffff;XDestroyImage(pixel);
                    if(value==rgb) return;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }while(std::chrono::steady_clock::now()<limit);
        throw std::runtime_error("Production Viewer did not accept the detached native presentation");
    };
    visible(fixture,0xff0000);
    auto& window=session->window;
    auto* display=static_cast<::Display*>(window.platform);
    const auto root=DefaultRootWindow(display);
    XSetInputFocus(display,window.handle,RevertToParent,CurrentTime);
    XEvent key{};key.xkey.type=KeyPress;key.xkey.display=display;key.xkey.window=window.handle;
    key.xkey.root=root;key.xkey.same_screen=True;key.xkey.keycode=XKeysymToKeycode(display,XK_1);
    XSendEvent(display,window.handle,False,KeyPressMask,&key);XSync(display,False);
    visible(fixture,0xff0000);
    if(!window.focused || session->settings.zoom==1 || session->image)
        throw std::runtime_error("Focused native 1:1 key did not stay on Vulkan");
    // Wait for the new matte off the center: the old Fit image was red here,
    // so merely observing red at the center would not establish the zoom.
    const auto matteLimit=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    for(;;){
        auto* pixel=XGetImage(display,window.canvas,window.w/2-100,window.h/2,1,1,AllPlanes,ZPixmap);
        if(!pixel)throw std::runtime_error("Native zoom matte witness unavailable");
        const auto color=XGetPixel(pixel,0,0)&0xffffff;XDestroyImage(pixel);
        if(color==0x121417)break;
        if(std::chrono::steady_clock::now()>=matteLimit)throw std::runtime_error("The 1:1 frame never reached the native window");
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    const auto pickTick=[&](const Snapshot& snap){
        std::string reply;tick(&owner,&owner,snap,0,opt,false,false,{},&reply,false,{},"navigation-pick");
        return reply;
    };
    const auto waitWorking=[&](const Snapshot& snap){
        const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(4);
        do {
            if(!pickTick(snap).empty())throw std::runtime_error("Delayed native pick");
            if(!session->gpu && session->shown==snap && session->image &&
               session->lastAccepted==session->wanted.id) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }while(std::chrono::steady_clock::now()<limit);
        throw std::runtime_error("Armed picker did not obtain working pixels");
    };
    const auto click=[&]{
        for(int type:{ButtonPress,ButtonRelease}){
            XEvent click{};click.xbutton.type=type;click.xbutton.display=display;
            click.xbutton.window=window.handle;click.xbutton.root=root;click.xbutton.same_screen=True;
            click.xbutton.button=1;click.xbutton.x=window.w/2;click.xbutton.y=window.bar()+window.h/2;
            XSendEvent(display,window.handle,False,type==ButtonPress?ButtonPressMask:ButtonReleaseMask,&click);
        }
        XSync(display,False);
    };
    waitWorking(fixture);
    click();
    if(!pickTick(changed).empty())throw std::runtime_error("Navigation pick sampled an obsolete frame");
    waitWorking(changed);
    click();
    const auto picked=pickTick(changed);
    if(picked.rfind("@pick ",0)!=0 || picked.size()<6 || picked.substr(picked.size()-6)!=" 0 1 0")
        throw std::runtime_error("Navigation pick did not return the current green: "+picked);
    visible(changed,0x00ff00);
    toggle();
    const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while(active() && std::chrono::steady_clock::now()<limit){
        tick(&owner,&owner,changed,0,opt,false,false);
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    if(active())throw std::runtime_error("Detached Viewer failed to finish asynchronous close");
    std::cout<<"Production Viewer tick: focused native 1:1, working-space pick/stale protection, red/green handoff and asynchronous close passed\n";
}

void viewportGeometry(){
    Window w;w.open();w.poll();
    Target target{w.platform,w.canvas,w.w,w.h,{}};
    auto fixture=std::make_shared<host::PreparedProject>();
    fixture->scene.width=17;fixture->scene.height=11;fixture->scene.frame_rate=25;
    Clip comp;comp.kind=LayerKind::composition;comp.id=comp.take_id=comp.participant_id="pattern";
    comp.source_id="pattern-source";comp.range={0,1};
    Clip child=comp;child.id=child.take_id=child.participant_id="pattern-child";
    child.owner=comp.source_id;child.kind=LayerKind::solid;child.source_id.clear();
    VideoTrack t;t.id="pattern-track";t.clips={comp,child};fixture->scene.tracks={t};
    fixture->preview_bake=[](const Clip&,reamier::Time,int& width,int& height) {
        width=17;height=11;std::vector<std::uint8_t> data;
        for(int y=0;y<height;++y)for(int x=0;x<width;++x){
            data.insert(data.end(),{std::uint8_t(19*(x+5*y)%256),std::uint8_t(37*(y+3*x)%256),
                std::uint8_t(73*(x+7*y)%256),std::uint8_t((x+3*y)%5==0?0:(x+y)%3==0?143:255)});
        }
        return data;
    };
    RendererOptions options;options.backend=RenderBackend::gpu;
    options.allow_software_vulkan=options.software_only=true;
    requests::Admission gate;
    requests::Count id=0;
    Engine engine;engine.experimentalViewport=true;
    auto input=[&](Settings s,bool force=false,bool pinned=false,std::shared_ptr<Image> b={}){
        return Work{fixture,reamier::Time(0),options,target,std::move(s),std::move(b),
                    {gate.epoch(),++id,0,false},{},force,{},pinned};
    };
    const double fit=std::min(double(w.w)/fixture->scene.width,double(w.h)/fixture->scene.height);
    unsigned comparisons=0,worst=0,totalReadbacks=0;
    for(const auto [factor,px,py]:std::array<std::array<double,3>,4>{{
        {1,3,-2},{2,w.w*.5-1,-5},{4,1-w.w*.5,1-w.h*.5},{1,double(w.w),0}
    }}){
        Settings shift;shift.zoom=factor/fit;shift.panX=px;shift.panY=py;
        // A physical CPU display of the same Vulkan working frame is the
        // reference, not another expression of the GPU blit coordinates.
        perf::Sample cpu;Result reference;
        {
            perf::Binding bind(&cpu);
            reference=engine.draw(input(shift,true),gate);
        }
        const auto transfers=cpu.read()[unsigned(perf::Stage::gpu_readback_copy)].count;
        if(!reference.image || reference.pixels.size()!=std::size_t(w.w)*w.h || !transfers)
            throw std::runtime_error("Reference did not use Vulkan working pixels and CPU display");
        totalReadbacks+=unsigned(transfers);
        perf::Sample gpu;Result transformed;
        {
            perf::Binding bind(&gpu);
            transformed=engine.draw(input(shift),gate);
            if(!transformed.completed || !transformed.transformed || transformed.image)
                throw std::runtime_error("Representable viewport did not obtain a display lease");
            auto view=target;view.transformed=transformed.transformed;
            if(!std::move(transformed.completed).consume([&](VulkanPreview out,int width,int height){
                return present(view,out,width,height);
            }))throw std::runtime_error("Viewport native transfer/present failed");
        }
        const auto phases=gpu.read();
        if(phases[unsigned(perf::Stage::viewport_plan)].count!=1 ||
           phases[unsigned(perf::Stage::viewport_gpu)].count!=1 ||
           phases[unsigned(perf::Stage::gpu_readback_copy)].count ||
           phases[unsigned(perf::Stage::display_cpu)].count)
            throw std::runtime_error("Viewport trace did not distinguish GPU-only geometry from CPU fallback");
        unsigned peak=255;
        const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        do {
            auto* d=static_cast<::Display*>(w.platform);
            XSync(d,False);
            auto* frame=XGetImage(d,w.canvas,0,0,w.w,w.h,AllPlanes,ZPixmap);
            if(!frame)throw std::runtime_error("Could not inspect the physically displayed viewport");
            peak=0;
            for(int y=0;y<w.h;++y)for(int x=0;x<w.w;++x){
                const auto a=XGetPixel(frame,x,y), b=(unsigned long)reference.pixels[std::size_t(y)*w.w+x];
                for(int c:{0,8,16})peak=std::max(peak,unsigned(std::abs(int((a>>c)&255)-int((b>>c)&255))));
            }
            XDestroyImage(frame);
            if(peak>1)std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }while(peak>1 && std::chrono::steady_clock::now()<limit);
        if(peak>1)throw std::runtime_error("Physical GPU viewport deviated from CPU display: "+std::to_string(peak));
        worst=std::max(worst,peak);++comparisons;
    }
    Settings shift;shift.zoom=1/fit;shift.panX=3;
    auto requiredCPU=[&](Settings controls,bool pinned=false,std::shared_ptr<Image> b={}){
        const auto r=engine.draw(input(controls,false,pinned,std::move(b)),gate);
        if(r.completed || r.transformed || !r.image)
            throw std::runtime_error("Unsupported viewport mode bypassed required working pixels");
    };
    auto control=shift;control.inspect=true;requiredCPU(control);
    control=shift;control.roi=true;control.x1=4;control.y1=5;requiredCPU(control);
    control=shift;control.channel=4;requiredCPU(control);
    control=shift;control.exposure=.25;requiredCPU(control);
    control=shift;control.gamma=2;requiredCPU(control);
    control=shift;control.zoom=1.25/fit;requiredCPU(control);
    requiredCPU(shift,true);
    auto previous=engine.draw(input(shift,true),gate);
    control=shift;control.mode=3;requiredCPU(control,false,previous.image);
    auto prior=engine.experimentalViewport;engine.experimentalViewport=false;requiredCPU(shift);engine.experimentalViewport=prior;
    std::cout<<comparisons<<" physical GPU/CPU viewport cases max byte delta "<<worst
             <<"; GPU readbacks 0, CPU comparison readbacks "<<totalReadbacks
             <<"; pinned/pick/ROI/channel/grade/fraction/A-B/default-off gates passed\n";
}

}
int main(){try{rv::smoke();rv::viewerRails();rv::viewportGeometry();}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
