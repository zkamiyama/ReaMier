// SPDX-License-Identifier: GPL-3.0-or-later
#include <future>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <future>
// Keep the session and frame internals private in production.
#include "../../src/host/viewer.cpp"
#include <iostream>
#include "../../src/host/preview_archive.hpp"
#include "reamier/vulkan_heap_quota.hpp"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
namespace rv {
bool edit(Settings&,char){return false;}
void lock(){}
static unsigned long readCanvasPixel(rv::Window& window,int x,int y){
    auto d=static_cast<::Display*>(window.platform);
    XSync(d,False);
    auto image=XGetImage(d,window.canvas,x,y,1,1,AllPlanes,ZPixmap);
    if(!image)throw std::runtime_error("Native video surface unavailable");
    const auto rgb=XGetPixel(image,0,0)&0xffffff;XDestroyImage(image);return rgb;
}
static bool awaitCanvasPixel(rv::Window& window,int x,int y,unsigned long want){
    // vkQueuePresentKHR acknowledges submission before X11 makes it visible.
    // Poll the same submitted frame without redrawing or charging a new lease.
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    do {
        if(readCanvasPixel(window,x,y)==want)return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }while(std::chrono::steady_clock::now()<until);
    return false;
}
// Stopped seeks change the requested index within a context. Changes to
// either render inputs or display inputs invalidate the entire old history.
void previewScope() {
    auto p=std::make_shared<host::PreparedProject>();
    p->scene.width=96;p->scene.height=64;p->scene.frame_rate=25;
    int owner=1,other=2;
    Work w{};w.snap=p;w.target=Target{nullptr,1,96,64};
    w.root=w.project=&owner;w.display_cache=true;
    CoverageContext context;
    context.update(w,true);
    const auto first=context.epoch;
    w.time=reamier::Time(1,25);context.update(w,true);
    if(!first || first!=context.epoch)throw std::runtime_error("Seek changed preview namespace");
    const auto changed=[&](const char* field) {
        const auto before=context.epoch;
        context.update(w,true);
        if(!context.epoch || before==context.epoch)
            throw std::runtime_error(std::string("Stale preview namespace after ")+field);
    };
    ++p->revision;changed("edit generation");
    p->scene.frame_rate=30;changed("frame rate");
    p->scene.width*=2;changed("composition size");
    ++w.target.h;changed("canvas size");
    w.root=&other;changed("root");
    w.project=&other;changed("composition");
    w.settings.roi=true;changed("ROI");
    ++w.settings.y0;changed("ROI position");
    ++w.settings.colorRevision;changed("OCIO revision");
    w.settings.view="Other";changed("OCIO view");
    w.settings.exposure=1;changed("exposure");
    w.settings.gamma=2;changed("gamma");
    w.settings.channel=2;changed("channel");
    w.b=std::make_shared<Image>();w.settings.mode=2;changed("A/B");
    w.b=std::make_shared<Image>();changed("B replacement");
    w.settings.wipe=.75;changed("wipe");
    w.options.backend=RenderBackend::gpu;changed("backend");
    const auto previous=context.epoch;context.reset();context.update(w,true);
    if(!context.epoch || context.epoch==previous)throw std::runtime_error("Reset reused old namespace");
    VideoTrack t;Clip c;c.kind=LayerKind::composition;t.clips={c};p->scene.tracks={t};
    if(resident::predictable(*p,true))throw std::runtime_error("Unresolved precomp admitted to RAM preview");
    auto& child=p->scene.tracks.front().clips.front();
    child.kind=LayerKind::solid;
    child.effects={Effect{"history","reamier.echo",true,{},{}}};
    if(resident::predictable(*p,true))throw std::runtime_error("Unresolved temporal dependency admitted");
    child.id="sample";child.range={0,1};
    if(!resident::predictable(*p,true))throw std::runtime_error("Local temporal input rejected");
    child.effects.front().properties["upstream"]="@node:absent";
    if(resident::predictable(*p,true))throw std::runtime_error("Unknown temporal sibling admitted");
    child.effects.clear();child.kind=LayerKind::composition;child.source_id="child";child.composition_length=1;
    Clip member;member.kind=LayerKind::solid;member.owner="child";member.id="leaf";member.range={0,1};
    p->scene.tracks.front().clips.push_back(member);
    if(!resident::predictable(*p,true))throw std::runtime_error("Internal child denied");
    p->preview_bake=[](const Clip&,reamier::Time,int&,int&){return std::vector<std::uint8_t>{};};
    if(resident::predictable(*p,true))throw std::runtime_error("External child admitted");
}
static void transparencyGrid(Window& window,const host::PreparedProject& red,RendererOptions opts) {
    auto project=std::make_shared<host::PreparedProject>(red);
    project->scene.tracks[0].clips[0].opacity=128./255.;
    requests::Admission gate;
    Engine engine{false,false};
    Work w{};w.snap=project;w.options=opts;
    w.target={window.platform,window.canvas,window.w,window.h};
    w.stamp={gate.epoch(),1,0,false};
    w.settings.checker=true;
    const int x=(window.w/32)*16,y=(window.h/32)*16;
    const auto pos=std::size_t(y)*window.w+x;
    w.options.backend=RenderBackend::cpu;
    auto cpu=engine.draw(w,gate);
    if(!cpu.image || std::abs(cpu.image->at(1,1)[3]-128.f/255)>1.e-5f ||
       cpu.pixels.at(pos)!=0xb03030 || cpu.pixels.at(pos+8)!=0xc84848)
        throw std::runtime_error("Checker changed working alpha or blended incorrect CPU RGB");
    w.settings.channel=4;
    if(engine.draw(w,gate).pixels.at(pos)!=0x808080)
        throw std::runtime_error("Checker leaked into alpha inspection");
    w.settings.channel=0;
    w.options.backend=RenderBackend::gpu;
    for(bool packed:{false,true}) {
        w.continuous=packed;
        auto frame=engine.draw(w,gate);
        if(frame.image || !frame.pixels.empty() || !frame.completed ||
           !std::move(frame.completed).consume([&](VulkanPreview gpu,int width,int height) {
            // Toggle and crop the same immutable lease in native presentation.
            if(gpu.packed_rgba8!=packed)return false;
            auto& s=w.target.viewport;
            s=w.settings;
            if(!present(w.target,gpu,width,height) ||
               !awaitCanvasPixel(window,x,y,0xb03030) || !awaitCanvasPixel(window,x+8,y,0xc84848))return false;
            s.roi=true;s.x1=s.y1=1;
            if(!present(w.target,gpu,width,height) || !awaitCanvasPixel(window,x,y,0x121417))return false;
            s=Settings{};
            return present(w.target,gpu,width,height) && awaitCanvasPixel(window,x,y,0x800000);
        }))throw std::runtime_error("Native checker failed to preserve the GPU image");
    }
}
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
        const auto real=transformTarget(*project,reamier::Time(0),"move");
        if(!real || real->insert || real->frame.values.x!=2 ||
            real->frame.project(View{160,160,16,16,1,0,0,0}).points[0]!=std::make_pair(120,80) ||
            transformTarget(*project,reamier::Time(0),"one|@transform") ||
            transformTarget(*project,reamier::Time(0),"anchor"))
            throw std::runtime_error("Wrong Transform owner or downstream matrix");
        clip.effects.clear();
        scene.tracks.front().effects.clear();
        const auto pending=transformTarget(*project,reamier::Time(0),"one|@transform");
        const auto lane=transformTarget(*project,reamier::Time(0),"video|@transform");
        if(!pending || pending->type!="clip" || pending->id!=clip.id || !pending->insert ||
           !lane || lane->type!="track" || !lane->insert ||
           transformTarget(*project,reamier::Time(0),"other|@transform") ||
           transformTarget(*project,reamier::Time(1),"one|@transform") || !clip.effects.empty())
            throw std::runtime_error("Wrong virtual Transform lifetime");
    }
    Target target{window.platform,window.canvas,window.w,window.h};
    RendererOptions opts;opts.backend=RenderBackend::gpu;opts.allow_software_vulkan=opts.software_only=true;
    transparencyGrid(window,*project,opts);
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
    const auto canvasPixel=[&](int x,int y){return readCanvasPixel(window,x,y);};
    const auto center=[&]{return canvasPixel(window.w/2,window.h/2);};
    const auto waitPixel=[&](int x,int y,unsigned long want){return awaitCanvasPixel(window,x,y,want);};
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
    const auto firstButton=chromeLayout.find('a');
    const auto secondButton=chromeLayout.find('b');
    if(firstButton.id<0 || secondButton.id<0)throw std::runtime_error("Missing A/B controls");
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
    // The animated status changes only the footer. The last Vulkan image
    // must remain visible without setting a new rendering request.
    auto compiling=state;
    compiling.status="Compiling Gaussian Blur...";compiling.pin_status=true;
    const auto spoke=[&] {
        return toolbarPixel(window.w-chrome::scaled(17,window.dpi),
                            window.bar()+window.h+window.bar()/2-chrome::scaled(6,window.dpi));
    };
    compiling.spinner=0;
    window.paint({},"Viewer smoke",compiling);
    const auto firstSpoke=spoke();
    compiling.spinner=1;
    window.paint({},"Viewer smoke",compiling);
    if(firstSpoke==spoke() || window.dirty || center()!=0xff0000)
        throw std::runtime_error("Effect spinner did not animate independently of the Vulkan canvas");
    window.paint({},"Viewer smoke",state);
    if(firstSpoke==spoke())throw std::runtime_error("Effect spinner did not clear");
    const auto selected=toolbarPixel(firstButton.x+1,firstButton.y+1);
    const auto idle=toolbarPixel(secondButton.x+1,secondButton.y+1);
    window.pointer(secondButton.x+1,secondButton.y+1,0);
    if(!window.chromeDirty || !window.keys.empty() || window.dirty)
        throw std::runtime_error("Hover invalidated image or generated a key");
    // Neither hover help nor compilation status may displace the drop meter.
    const auto originalTheme=window.theme;
    for(auto footer:{state,compiling}) {
        // Simulate the nearly white error color from a medium gray REAPER theme.
        if(footer.spinner>=0) {
            window.theme.surface_app=0x696969;
            window.theme.status_error=0xffe2e1;
        }
        footer.playback={573,3,true,false};
        window.paint({},"Viewer smoke",footer);
        XSync(d,False);
        auto image=XGetImage(d,window.handle,0,window.bar()+window.h,window.w,window.bar(),AllPlanes,ZPixmap);
        if(!image)throw std::runtime_error("Missing native Viewer footer");
        bool red=false;
        for(int y=0;y<window.bar();++y)for(int x=window.w/2;x<window.w;++x)
            red|=(XGetPixel(image,x,y)&0xffffff)==reamier::appearance::dark.status_error;
        XDestroyImage(image);
        if(!red || window.dirty || center()!=0xff0000)
            throw std::runtime_error("Drop warning missing or Viewer canvas overwritten");
    }
    window.theme=originalTheme;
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
    {
        const auto q=chromeLayout.find('q'),t=chromeLayout.find('t');
        if(q.id<0 || t.id<0)throw std::runtime_error("Missing preview controls");
        const auto click=[&](int atX,int atY){
            window.pointer(atX,atY,1);
            window.pointer(atX,atY,0);
        };
        click(t.x,t.y);
        if(window.keys!="t" || window.leftPress)throw std::runtime_error("Grid toggle leaked into drag");
        window.keys.clear();
        click(q.x,q.y);
        XWindowAttributes attrs{};
        if(!window.keys.empty() || !window.popup || window.menuRow!=1 ||
           !XGetWindowAttributes(d,window.popup,&attrs) || attrs.map_state!=IsViewable)
            throw std::runtime_error("Resolution button failed to open a native popup");
        // The popup has its own X11 event queue entries. Select Half by
        // sending a complete click to that surface in one UI tick.
        for(int type:{ButtonPress,ButtonRelease}){
            XEvent e{};
            e.xbutton.type=type;
            e.xbutton.window=window.popup;
            e.xbutton.display=d;
            e.xbutton.root=DefaultRootWindow(d);
            e.xbutton.button=1;
            e.xbutton.x=attrs.width/2;
            e.xbutton.y=attrs.height/2;
            e.xbutton.same_screen=True;
            XSendEvent(d,window.popup,False,type==ButtonPress?ButtonPressMask:ButtonReleaseMask,&e);
        }
        XSync(d,False);
        window.poll();
        if(window.keys!="7" || window.menuRow!=-1 || window.leftPress || window.buttons || center()!=0xff0000)
            throw std::runtime_error("Half resolution click leaked into the canvas or selected wrong quality");
        window.keys.clear();
        click(q.x,q.y);
        const auto sendKey=[&](KeySym code){
            XEvent e{};
            e.xkey.type=KeyPress;e.xkey.window=window.handle;e.xkey.display=d;
            e.xkey.root=DefaultRootWindow(d);e.xkey.same_screen=True;
            e.xkey.keycode=XKeysymToKeycode(d,code);
            XSendEvent(d,window.handle,False,KeyPressMask,&e);
            XSync(d,False);window.poll();
        };
        sendKey(XK_Down);
        if(window.menuRow!=2)throw std::runtime_error("Arrow did not navigate resolution dropdown");
        sendKey(XK_Escape);
        if(window.menuRow!=-1 || window.close || !window.keys.empty())
            throw std::runtime_error("Esc in resolution menu escaped into Viewer");
        click(q.x,q.y);
        click(window.w/2,window.bar()+window.h/2);
        if(window.menuRow!=-1 || window.leftPress || !window.keys.empty())
            throw std::runtime_error("Dismissing resolution menu initiated a canvas action");
        window.poll(); // Drain popup unmap and owner crossing events.
        window.pointer(t.x,t.y,0);
        window.tooltipAt=1; // Expire the hover delay without sleeping.
        window.poll();
        if(window.tip!=t.id || !XGetWindowAttributes(d,window.popup,&attrs) || attrs.map_state!=IsViewable)
            throw std::runtime_error("Transparency grid has no tooltip");
        window.pointer(-1,-1,0);
        if(window.tip!=-1 || !window.keys.empty() || center()!=0xff0000)
            throw std::runtime_error("Tooltip dismissal modified canvas or input");
    }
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
    target.viewport.checker=true;
    target.guide.points={{window.w/2,window.h/2},{window.w/4,window.h/4}};
    auto guide=viewerDraw(reamier::Time(0));
    if(!guide.gpu || guide.image || !guide.pixels.empty()) throw std::runtime_error("Guide forced readback");
    if(!waitCenter(0x00ffff) || !waitPixel(window.w/4,window.h/4,0x00ffff))
        throw std::runtime_error("Missing Vulkan guides");
    {
        const int x=window.w/2,y=window.h/2;
        target.guide.shape=Guide::Shape::transform;
        target.guide.points={{x,y},{x-60,y-30},{x+60,y-30},{x+60,y+30},{x-60,y+30},{x,y-54}};
        auto frame=viewerDraw(reamier::Time(0));
        if(!frame.gpu || frame.image || !frame.pixels.empty() ||
           !waitPixel(x+26,y-30,0x00ffff) || !waitPixel(x,y-42,0x00ffff) ||
           !waitPixel(x+8,y,0x00ffff) || !waitPixel(x+26,y-29,Guide::halo))
            throw std::runtime_error("Missing Vulkan Transform gizmo or forced readback");
    }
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
    target.viewport.checker=false;
    s.inspect=true;s.checker=true;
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
    s.inspect=false;s.roi=false;s.mode=0;s.checker=false;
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
void viewerHistory(bool ram=false,bool shared=false){
    namespace fs=std::filesystem;
    auto path=fs::temp_directory_path()/("reamier-viewer-resident-"+std::to_string(perf::ns()));
    if(!fs::create_directory(path))throw std::runtime_error("Cannot create synthetic media directory");
    struct Cleanup { fs::path path;~Cleanup(){std::error_code ec;fs::remove_all(path,ec);} } cleanup{path};
    rv::Window window;window.open();window.poll();
    auto* d=static_cast<::Display*>(window.platform);
    Target target{window.platform,window.canvas,window.w,window.h};
    auto snap=std::make_shared<host::PreparedProject>();
    snap->revision=1; snap->scene.width=96;snap->scene.height=64;
    const auto write=[&](const fs::path& dest,int channel) {
        std::ofstream out(dest,std::ios::binary);
        out<<"P6\n96 64\n255\n";
        for(int i=0;i<96*64;++i)for(int c=0;c<3;++c)
            out.put(char(c==channel?(240+(i%4)):0));
        if(!out)throw std::runtime_error("Synthetic PPM write");
    };
    VideoTrack track;track.id="resident-track";
    for(int i=0;i<2;++i){
        const auto p=path/("original-"+std::to_string(i)+".ppm");
        write(p,i?2:0);
        MediaAsset a;a.id="prepared:resident-"+std::to_string(i);a.path=p.u8string();
        a.width=96;a.height=64;a.frame_rate=25;a.is_still_image=true;
        a.content_hash=std::string(64,i?'a':'b');
        a.verified_mtime=fs::last_write_time(p).time_since_epoch().count();
        snap->scene.media.push_back(a);
        Clip c;c.kind=LayerKind::media;c.source_id=a.id;c.id=c.take_id=c.participant_id=a.id;
        c.range={reamier::Time(i,25),i?reamier::Time(1):reamier::Time(1,25)};track.clips.push_back(c);
    }
    snap->scene.tracks={track};
    Engine engine{true,ram};
    RendererOptions opts;opts.backend=RenderBackend::gpu;opts.allow_software_vulkan=opts.software_only=true;
    using preview_ram::Tier;
    constexpr std::uint64_t bridge_bytes=96*64*4, display_bytes=96*64*16;
    std::shared_ptr<preview_ram::Quota> quota;
    std::unique_ptr<host::RenderWorker> bridge;
    std::shared_ptr<const Frame> held;
    auto bridge_scene=std::make_shared<host::PreparedProject>();
    bridge_scene->scene.width=96;bridge_scene->scene.height=64;
    Clip color;color.kind=LayerKind::solid;color.id=color.take_id=color.participant_id="bridge-solid";
    color.range={0,1};color.rgb=0x00ff00;
    VideoTrack bridge_track;bridge_track.id="bridge-test";bridge_track.clips={color};
    bridge_scene->scene.tracks={bridge_track};
    int bridge_owner=0;
    const auto bridge_frame=[&](double time) {
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(8);
        do {
            auto frame=bridge->preview_now(&bridge_owner,bridge_scene,time);
            if(frame && frame->width==96 && frame->height==64 && frame->rgba.size()==bridge_bytes &&
               frame->rgba[0]==0 && frame->rgba[1]==255 && frame->rgba[2]==0) return frame;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        } while(std::chrono::steady_clock::now()<until);
        throw std::runtime_error("Bridge did not publish real green pixels under the shared quota");
    };
    if(shared) {
        quota=std::make_shared<preview_ram::Quota>();
        quota->configure(display_bytes,false);
        // Fix the integration fixture's simulated memory measurement without
        // depending on what the hosted runner happens to have free.
        quota->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
        opts.preview_quota=quota;
        auto cpu=opts;cpu.backend=RenderBackend::cpu;cpu.disk_bytes=0;
        bridge=std::make_unique<host::RenderWorker>(cpu);
        bridge->publish(&bridge_owner,bridge_scene);
        held=bridge_frame(0);
        bridge->forget(&bridge_owner);
        if(quota->used(Tier::history)!=held->rgba.capacity() || bridge->preview_size()!=0)
            throw std::runtime_error("Bridge released a retained consumer's history charge too early");
    }
    requests::Admission admission;
    requests::Count seq=0;
    Settings settings;
    int root=0,project=1,other=2;
    auto draw=[&](const Snapshot& input,int frame,void* editor,void* source,bool playing=false){
        Work w{input,reamier::Time(frame,25),opts,target,settings,{},{admission.epoch(),++seq,playing?std::numeric_limits<std::uint64_t>::max():0,playing},{}};
        w.root=editor;w.project=source;
        return engine.draw(w,admission);
    };
    const auto submit=[&](Result& result,const PresentAdmission& gate={}) {
        return std::move(result.completed).consume([&](VulkanPreview v,int w,int h){return present(target,v,w,h,gate);});
    };
    const auto pixels=[&] {
        XSync(d,False);
        auto* img=XGetImage(d,window.canvas,0,0,window.w,window.h,AllPlanes,ZPixmap);
        if(!img)throw std::runtime_error("Cannot read X11 validation canvas");
        std::vector<unsigned long> result;
        for(int y=0;y<window.h;++y)for(int x=0;x<window.w;++x)result.push_back(XGetPixel(img,x,y)&0xffffff);
        XDestroyImage(img);
        return result;
    };
    const auto channel_pixel=[&](unsigned shift) {
        const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(3);
        while(std::chrono::steady_clock::now()<limit) {
            XSync(d,False);
            auto image=XGetImage(d,window.canvas,window.w/2,window.h/2,1,1,AllPlanes,ZPixmap);
            if(image) {
                const auto px=XGetPixel(image,0,0)&0xffffff;XDestroyImage(image);
                const auto primary=(px>>shift)&255u;
                const auto second=(px>>((shift+8)%24))&255u;
                const auto third=(px>>((shift+16)%24))&255u;
                if(primary>195 && second<=16 && third<=16)return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    auto a=draw(snap,0,&root,&project);
    if(!a.completed || a.completed.replayed() || !a.diagnostic.resident_viewer_copies ||
       !a.diagnostic.cpu_decode_frames || a.diagnostic.resident_viewer_bytes<96*64*16 ||
       a.diagnostic.active_backend!="vulkan-software" || !submit(a) || !channel_pixel(16))
        throw std::runtime_error("First resident capture was not a real decoded Vulkan picture");
    const auto red=pixels();
    if(shared) {
        auto blocked=draw(snap,0,&root,&project);
        if(!blocked.completed.replayed() || blocked.diagnostic.viewer_ram_pending_bytes ||
           blocked.diagnostic.viewer_ram_ready_bytes || quota->used(Tier::history)!=held->rgba.capacity() ||
           !submit(blocked))
            throw std::runtime_error("Native RAM ignored the held Bridge frame or blocked foreground Vulkan");
        held.reset();
        if(quota->used(Tier::history)) throw std::runtime_error("Dropped Bridge frame still owns history bytes");
        // Prior refused offer must not become a hit or prevent a fresh
        // stopped present. Reopen the exact scene as a new revision.
        snap=std::make_shared<host::PreparedProject>(*snap);
        ++snap->revision;
        auto retry=draw(snap,0,&root,&project);
        if(!retry.completed || retry.completed.replayed() || !submit(retry))
            throw std::runtime_error("Native Viewer did not present after the charge was returned");
    }
    if(ram){
        // Poll on ordinary demands instead of a waiting production method.
        // Each attempt releases its old lease before accepting another offer.
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        bool ready=false;
        do {
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            auto check=draw(snap,0,&root,&project);
            if(!check.completed.replayed() || check.completed.replayed_from_ram())
                throw std::runtime_error("RAM copy should not replace the resident hit");
            if(check.diagnostic.viewer_ram_ready_bytes==96*64*16 && check.diagnostic.viewer_ram_copies==1) {
                ready=true;break;
            }
            if(!submit(check))throw std::runtime_error("Viewer could not show the resident frame");
        } while(std::chrono::steady_clock::now()<deadline);
        if(!ready)throw std::runtime_error("Accepted paused Viewer offered no ready RAM copy");
    }
    if(shared) {
        if(quota->used(Tier::history)!=display_bytes)
            throw std::runtime_error("Exact Vulkan host allocation was not charged into the common pool");
        bridge->publish(&bridge_owner,bridge_scene);
        held=bridge_frame(1.0/25);
        // Viewer owns every history byte, while Bridge still delivers one
        // acknowledged picture through the independent foreground slot.
        if(quota->used(Tier::history)!=display_bytes || quota->used(Tier::delivery)!=held->rgba.capacity())
            throw std::runtime_error("Bridge double-spent history or failed its separate delivery");
        bridge->forget(&bridge_owner);held.reset();
        if(quota->used(Tier::delivery))throw std::runtime_error("Retired Bridge delivery remained charged");
    }
    auto b=draw(snap,1,&root,&project);
    if(!b.completed || b.completed.replayed() || !submit(b) || !channel_pixel(0))
        throw std::runtime_error("Second native request did not present blue");
    const auto blue=pixels();
    if(red==blue)throw std::runtime_error("History fixture did not change pixels");
    const auto prior=engine.renderer->diagnostics();
    auto hit=draw(snap,0,&root,&project);
    const auto actual=hit.diagnostic;
    if(!hit.completed.replayed() || !engine.renderer->preview_busy() || hit.decode.cpu || hit.decode.gpu ||
       actual.cpu_decode_frames!=prior.cpu_decode_frames || actual.gpu_decode_jobs!=prior.gpu_decode_jobs ||
       actual.gpu_dispatches!=prior.gpu_dispatches || actual.gpu_submissions!=prior.gpu_submissions ||
       actual.direct_presentations!=prior.direct_presentations || actual.cpu_frames!=prior.cpu_frames ||
       actual.gpu_frames!=prior.gpu_frames || actual.resident_viewer_copies!=prior.resident_viewer_copies ||
       actual.resident_viewer_hits!=prior.resident_viewer_hits+1)
        throw std::runtime_error("Resident Viewer hit repeated composition or source decode");
    bool reservation_held=false;
    try {(void)draw(snap,1,&root,&project);}catch(const ViewerLeaseBusy&){reservation_held=true;}
    if(!reservation_held)throw std::runtime_error("Cached presentation did not retain the short WSI reservation");
    const requests::Stamp stale{admission.epoch(),seq,0,false};
    if(submit(hit,[&]{admission.invalidate();return admission.commit(stale,perf::ns());}) ||
       pixels()!=blue || engine.renderer->preview_busy())throw std::runtime_error("Stale resident transfer modified the actual canvas");
    hit=draw(snap,0,&root,&project);
    if(!hit.completed.replayed() || !submit(hit) || !channel_pixel(16) || pixels()!=red)
        throw std::runtime_error("Resident replay changed displayed native pixels");

    // Move the cache past its four-slot budget. New times intentionally use
    // the same blue source, so frame identity cannot be inferred from pixels.
    for(int i=2;i<=5;++i){
        auto f=draw(snap,i,&root,&project,ram);
        if(!f.completed || f.completed.replayed() || !submit(f))throw std::runtime_error("Uncached frame was substituted");
    }
    const auto before_ram=engine.renderer->diagnostics();
    auto evicted=draw(snap,0,&root,&project);
    if(ram){
        auto after=evicted.diagnostic;
        if(!evicted.completed.replayed_from_ram() || !after.resident_viewer_evictions ||
           after.viewer_ram_hits!=before_ram.viewer_ram_hits+1 || after.viewer_ram_copies!=before_ram.viewer_ram_copies ||
           after.viewer_ram_host_peak>(64ULL<<20) || evicted.decode.cpu || evicted.decode.gpu ||
           after.gpu_dispatches!=before_ram.gpu_dispatches || after.gpu_submissions!=before_ram.gpu_submissions ||
           after.direct_presentations!=before_ram.direct_presentations || after.cpu_decode_frames!=before_ram.cpu_decode_frames)
            throw std::runtime_error("RAM did not replay the GPU-evicted frame without a new decode or dispatch");
        const requests::Stamp stale_ram{admission.epoch(),seq,0,false};
        if(submit(evicted,[&]{admission.invalidate();return admission.commit(stale_ram,perf::ns());}) ||
           pixels()!=blue || engine.renderer->preview_busy())
            throw std::runtime_error("Stale RAM transfer modified native output");
        auto replay=draw(snap,0,&root,&project);
        if(!replay.completed.replayed_from_ram() || !submit(replay) || !channel_pixel(16) || pixels()!=red)
            throw std::runtime_error("RAM replayed different actual displayed pixels");
    } else if(evicted.completed.replayed() || !evicted.diagnostic.resident_viewer_evictions || !submit(evicted))
        throw std::runtime_error("Evicted frame was incorrectly replayed");
    auto other_root=draw(snap,0,&other,&project);
    if(other_root.completed.replayed() || (ram && other_root.diagnostic.viewer_ram_ready_bytes) || !submit(other_root))
        throw std::runtime_error("Root identity reused the old scope");
    auto other_owner=draw(snap,0,&other,&other);
    if(other_owner.completed.replayed() || !submit(other_owner))throw std::runtime_error("Source owner reused the old scope");
    if(shared) {
        quota->configure(0,false);
        auto off=draw(snap,0,&other,&other);
        if(!off.completed || !submit(off) || !channel_pixel(16) || quota->used(Tier::history))
            throw std::runtime_error("Manual zero stopped foreground Viewer or retained freeable history");
        bridge->publish(&bridge_owner,bridge_scene);
        held=bridge_frame(2.0/25);
        if(!quota->used(Tier::delivery) || quota->used(Tier::history))
            throw std::runtime_error("Manual zero stopped Bridge or still cached a frame");
        bridge->forget(&bridge_owner);held.reset();
        if(quota->used(Tier::scratch))
            throw std::runtime_error("Manual zero retained RAW after a resident replay and Bridge draw: "+
                                     std::to_string(quota->used(Tier::scratch)));
        host::PreviewArchive archive;
        quota->configure(display_bytes,false);
        archive.reset(1,display_bytes,0,true,quota);
        Frame source;
        source.width=96;source.height=64;source.rgba.assign(bridge_bytes,97);
        archive.store(0,source);
        if(!archive.used() || archive.used()>=bridge_bytes ||
           quota->used(Tier::history)!=archive.used() || quota->used(Tier::scratch))
            throw std::runtime_error("Bridge archive did not charge compressed capacity exactly once");
        auto stored=archive.load(1,0);
        if(!stored || stored->rgba!=source.rgba || quota->used(Tier::scratch)!=stored->rgba.capacity())
            throw std::runtime_error("Decoded archive pixels or scratch lifetime were not retained");
        archive.reset(2,0,0,true,quota);
        if(quota->used(Tier::history) || quota->used(Tier::scratch)!=stored->rgba.capacity())
            throw std::runtime_error("Archive reset reclaimed a still-held decoded frame");
        stored.reset();
        if(quota->used(Tier::scratch))throw std::runtime_error("Released archive scratch left a stale charge");
        std::cout<<"Shared X11: retained Bridge capacity "<<bridge_bytes<<" B blocked "<<display_bytes
                 <<" B native offer; native replay after release, current Bridge delivery at full history and manual zero, archive lease passed\n";
    }
    auto new_revision=std::make_shared<host::PreparedProject>(*snap);
    new_revision->revision=snap->revision+1;
    auto edited=draw(new_revision,0,&other,&other);
    if(edited.completed.replayed() || !submit(edited))throw std::runtime_error("Edited snapshot reused the old scope");
    settings.colorRevision=1;
    auto display_changed=draw(new_revision,0,&other,&other);
    if(display_changed.completed.replayed() || !submit(display_changed))
        throw std::runtime_error("Display revision reused the old scope");
    settings.roi=true;settings.x1=settings.y1=2;
    auto roi=draw(new_revision,0,&other,&other);
    target.viewport=settings;
    if(!roi.completed || roi.completed.replayed() || roi.image || !roi.pixels.empty() || !submit(roi) ||
       !awaitCanvasPixel(window,window.w/2,window.h/2,0x121417))
        throw std::runtime_error("ROI reused stale display storage, read back or failed to clip");
    settings.roi=false;target.viewport=settings;

    auto prime=draw(new_revision,0,&other,&other);
    if(prime.completed.replayed() || !submit(prime) || !channel_pixel(16))
        throw std::runtime_error("Neutral view failed to reset its scope");
    const auto original=fs::u8path(new_revision->scene.media[0].path);
    const auto timestamp=fs::last_write_time(original);
    const auto replacement=path/"replacement.ppm";write(replacement,1);
    fs::last_write_time(replacement,timestamp);
    if(fs::file_size(original)!=fs::file_size(replacement))throw std::runtime_error("Incorrect media identity negative control");
    fs::rename(replacement,original);
    auto replaced=draw(new_revision,0,&other,&other);
    if(!replaced.completed || replaced.completed.replayed() || replaced.diagnostic.resident_viewer_bytes ||
       !submit(replaced) || !channel_pixel(8))throw std::runtime_error("Same-size/same-mtime replacement reused old pixels");

    opts.backend=RenderBackend::cpu;
    const auto cpu=draw(new_revision,0,&other,&other);
    if(cpu.completed || !cpu.image || cpu.diagnostic.active_backend!="cpu")
        throw std::runtime_error("Forced CPU depended on history");
    opts.backend=RenderBackend::gpu;
    const auto fresh=draw(new_revision,0,&other,&other);
    if(!fresh.completed || fresh.completed.replayed())throw std::runtime_error("New device reused old device storage");
    if(ram) {
        if(std::distance(fs::directory_iterator(path),fs::directory_iterator{})!=2)
            throw std::runtime_error("RAM Viewer changed files in the media directory");
        std::cout<<"RAM X11: accepted stopped-frame copy, playback bypass, actual GPU eviction, exact visible replay, stale gate, no new decode/dispatch, scope/media changes, no storage writes passed\n";
    } else
        std::cout<<"Resident X11: decoded cold red/blue, exact canvas replay with zero extra decode/dispatch, stale gate, LRU, roots, owners, revision, ROI, replacement and CPU/device passed\n";
}

void viewerHeapQuota() {
    namespace pr=preview_ram;
    rv::Window window;window.open();window.poll();
    auto owned=std::make_shared<gpu_memory::Pool>();
    auto ram=std::make_shared<pr::Quota>();
    ram->configure(8*pr::MiB,false);
    ram->observe([]{return preview_ram::HostRam{};},UINT64_MAX); // deterministic synthetic OS budget
    RendererOptions opts;opts.backend=RenderBackend::gpu;opts.software_only=opts.allow_software_vulkan=true;
    opts.heap_quota=owned;opts.preview_quota=ram;
    const auto project=std::make_shared<host::PreparedProject>();
    project->revision=1;project->scene.width=96;project->scene.height=64;
    Clip clip;clip.kind=LayerKind::solid;clip.id=clip.participant_id=clip.take_id="heap-red";
    clip.range={0,1};clip.rgb=0xff0000;
    VideoTrack track;track.id="heap-track";track.clips={clip};project->scene.tracks={track};
    auto bridge=std::make_unique<Renderer>(opts);
    const auto pixels=bridge->render(project->scene,reamier::Time(0));
    const auto bridge_bytes=owned->stats().working;
    if(pixels.rgba.empty() || pixels.rgba[0]!=255 || !bridge_bytes ||
       bridge->diagnostics().active_backend!="vulkan-software" || owned->stats().adapters!=1 ||
       ram->used(pr::Tier::gpu_working)!=bridge_bytes)
        throw std::runtime_error("First separate Vulkan device did not prove host-backed working charge");
    {
        Engine viewer{true,true};
        Target target{window.platform,window.canvas,window.w,window.h};
        requests::Admission admission;requests::Count seq=0;
        int owner=0;
        const auto draw=[&](int frame,const Snapshot& snapshot) {
            Work request{snapshot,reamier::Time(frame,25),opts,target,Settings{},{},{admission.epoch(),++seq,0,false},{}};
            request.root=&owner;request.project=&owner;
            return viewer.draw(request,admission);
        };
        const auto show=[&](Result& r) {
            if(!r.completed || r.diagnostic.active_backend!="vulkan-software" ||
               !std::move(r.completed).consume([&](VulkanPreview v,int w,int h){return present(target,v,w,h);}))
                throw std::runtime_error("Second independently created context did not present native Vulkan");
            if(!awaitCanvasPixel(window,window.w/2,window.h/2,0xff0000))
                throw std::runtime_error("Shared-quota native color changed");
        };
        auto first=draw(0,project);show(first);
        const auto both=owned->stats().working;
        if(owned->stats().adapters!=1 || both<=bridge_bytes || ram->used(pr::Tier::gpu_working)!=both ||
           owned->stats().optional<96*64*16)
            throw std::runtime_error("Separate VkDevices did not share identity/meters or history charge");
        bridge.reset();
        if(owned->stats().working!=both-bridge_bytes ||
           ram->used(pr::Tier::gpu_working)!=both-bridge_bytes)
            throw std::runtime_error("Destroying first context released the wrong working memory");
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(4);
        std::uint64_t charged=0;
        do {
            auto check=draw(0,project);show(check);
            charged=owned->stats().optional;
            if(check.diagnostic.viewer_ram_ready_bytes)break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }while(std::chrono::steady_clock::now()<deadline);
        // Two independent legacy copies are still charged to history. The
        // static working accumulator is a third optional allocation on the
        // same heap, charged exactly once to the shared scratch pool.
        constexpr auto image=96*64*16;
        const auto scratch=ram->used(pr::Tier::scratch);
        if(scratch!=image || ram->used(pr::Tier::history)!=2*image ||
           charged!=ram->used(pr::Tier::history)+scratch)
            throw std::runtime_error("Incorrect separate working and history charges: heap="+
                std::to_string(charged)+" history="+std::to_string(ram->used(pr::Tier::history))+
                " scratch="+std::to_string(scratch));
        ram->configure(0,false);
        const auto changed=std::make_shared<host::PreparedProject>(*project);++changed->revision;
        auto fresh=draw(1,changed);show(fresh);
        if(owned->stats().optional || ram->used(pr::Tier::history) || ram->used(pr::Tier::scratch) || !ram->used(pr::Tier::gpu_working))
            throw std::runtime_error("Manual zero should drain optional history without disabling working buffers");
        std::cout<<"Two software Vulkan contexts: one identity, "<<bridge_bytes<<" + "<<both-bridge_bytes
                 <<" B working, "<<charged<<" B optional with no double host charge, retirement and zero-cap native pixels passed\n";
    }
    if(owned->stats().working || owned->stats().optional || ram->used(pr::Tier::gpu_working) ||
       ram->used(pr::Tier::history) || ram->used(pr::Tier::scratch))
        throw std::runtime_error("A Vulkan context destruction leaked shared charges");
}

void viewerRails(bool ram=false){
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
    const char* variable=ram?"REAMIER_VIEWER_RAM_HISTORY":"REAMIER_VIEWER_GPU_HISTORY";
    setenv(variable,"1",1);
    show();
    if(!ram)session->pipelines.enabled=false;
    const auto visible=[&](const Snapshot& snap,int frame,unsigned long rgb){
        const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(12);
        do {
            tick(&owner,&owner,snap,double(frame)/25,opt,false,false);
            if(session && session->gpu && session->shown==snap &&
               session->stamp==reamier::Time(frame,25)){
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
    visible(fixture,0,0xff0000);
    // Do not spend the bounded trace on software-driver shader compilation.
    trace.start();
    const auto find_cell=[](const std::string& payload,char kind) {
        return payload.find(std::string(1,kind)+"\t0\t100\n")!=std::string::npos;
    };
    auto first_coverage=native_history_coverage(&owner,0,.04,100,"");
    if(!find_cell(first_coverage,'g') || find_cell(first_coverage,'r'))
        throw std::runtime_error("Native coverage API did not show the completed GPU-only frame");
    const auto token=first_coverage.substr(3,first_coverage.find(' ',3)-3);
    if(native_history_coverage(&owner,0,.04,100,token.c_str())!="same" && !ram)
        throw std::runtime_error("Unchanged Viewer coverage did not reuse its token");
    if(ram) {
        // Owner queue gets an idle window before we seek through more than
        // four distinct frames. Observing any final reuse is not enough:
        // assert the actual accepted product route is specifically RAM.
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        for(int i=1;i<=5;++i)visible(fixture,i,0xff0000);
        visible(fixture,0,0xff0000);
        if(!session->last_ram_replay)throw std::runtime_error("Production Viewer did not accept GPU-evicted RAM history");
        const auto extended=native_history_coverage(&owner,0,.04,100,"");
        if(find_cell(extended,'g') || !find_cell(extended,'r'))
            throw std::runtime_error("Evicted GPU frame was not visible exclusively in native RAM tier");
    } else {
        visible(fixture,1,0xff0000);visible(fixture,0,0xff0000);
    }
    bool replay=false;
    for(std::size_t i=0;i<trace.size();++i){
        const auto& row=trace[i];
        if(row.event==perf::Event::accepted && row.direct_api_ok && row.frame==0 && row.resident_viewer_hit)
            replay=true;
    }
    trace.stop();
    unsetenv(variable);
    if(!ram && !replay)throw std::runtime_error("Production Viewer native seek did not accept a resident frame");
    visible(changed,0,0x00ff00);
    const auto stale_coverage=native_history_coverage(&owner,.04,.08,100,"");
    if(find_cell(stale_coverage,'g') || find_cell(stale_coverage,'r'))
        throw std::runtime_error("Old snapshot frame survived native viewport coverage");
    if(session->last_ram_replay)throw std::runtime_error("Production Viewer accepted stale RAM after revision");
    if(!ram) {
        // Exercise the real Viewer -> foreground Engine -> Vulkan route.
        // Give the driver no speculative preparation before this edit.
        auto filtered=std::make_shared<host::PreparedProject>(*changed);
        filtered->scene.tracks[0].effects={Effect{"soft","reamier.gaussian_blur",true,
            {{"radius",2},{"sigma",1.35}}, {}}};
        auto& progress=session->pipelines;
        visible(filtered,0,0x00ff00);
        if(progress.rendering!=session->wanted.id || !progress.activity->demanded ||
           progress.activity->effect || progress.phase>=0 || progress.activity->allowed())
            throw std::runtime_error("Foreground effect progress missing or left active");
        progress.enabled=true;
        // No Viewer RAM quota or automatic frame caching in this fixture.
        progress.quiet_since=perf::ns()-900'000'000;
        tick(&owner,&owner,filtered,0,opt,false,false);
        if(!progress.activity->allowed())throw std::runtime_error("Idle effect preparation depends on frame cache");
        IdleInput busy;busy.busy=true;
        tick(&owner,&owner,filtered,0,opt,false,false,{},nullptr,false,{},{},busy);
        if(progress.activity->allowed())throw std::runtime_error("Busy host still grants effect preparation");
    }
    toggle();
    const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while(active() && std::chrono::steady_clock::now()<limit){
        tick(&owner,&owner,changed,0,opt,false,false);
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    if(active())throw std::runtime_error("Detached Viewer failed to finish asynchronous close");
    std::cout<<"Production Viewer tick: "<<(ram?"RAM":"resident")
             <<" seek, viewport-scoped committed coverage, revision and asynchronous close passed\n";
}

// Drive the actual detached Viewer timer, render worker and WSI path from a
// wall clock. A successful native submission does not prove panel scan-out.
static std::vector<unsigned> canvasRgb(rv::Window& w) {
    auto* display=static_cast<::Display*>(w.platform);
    XSync(display,False);
    auto* image=XGetImage(display,w.canvas,0,0,w.w,w.h,AllPlanes,ZPixmap);
    if(!image)throw std::runtime_error("Missing X11 surface");
    std::vector<unsigned> pixels;
    pixels.reserve(std::size_t(w.w)*w.h);
    for(int y=0;y<w.h;++y) for(int x=0;x<w.w;++x)
        pixels.push_back(static_cast<unsigned>(XGetPixel(image,x,y)&0xffffff));
    XDestroyImage(image);
    return pixels;
}
// Prepared stand-ins can be replaced even when the file size and mtime
// match. A warm ordinary decoder must not seed a new static preview.
void staticReplacement(bool fading) {
    namespace fs=std::filesystem;
    const auto root=fs::temp_directory_path()/("rm-replace-"+std::to_string(perf::ns()));
    if(!fs::create_directory(root))throw std::runtime_error("Static fixture directory");
    struct Cleanup {fs::path path;~Cleanup(){std::error_code ec;fs::remove_all(path,ec);}} cleanup{root};
    auto write=[](const fs::path& path,bool red) {
        std::ofstream file(path,std::ios::binary);
        file<<"P6\n96 64\n255\n";
        for(int i=0;i<96*64;++i)file.write(red?"\xff\0\0":"\0\xff\0",3);
    };
    auto source=root/"source.ppm",replacement=root/"new.ppm";
    write(source,true);write(replacement,false);
    fs::last_write_time(replacement,fs::last_write_time(source));
    auto p=std::make_shared<host::PreparedProject>();
    auto& scene=p->scene;scene.width=96;scene.height=64;scene.frame_rate=30;
    MediaAsset asset;asset.id="prepared:static";asset.path=source.u8string();
    asset.width=96;asset.height=64;asset.frame_rate=25;asset.is_still_image=true;
    asset.content_hash=std::string(64,'a');
    asset.verified_mtime=fs::last_write_time(source).time_since_epoch().count();
    scene.media={asset};
    Clip c;c.kind=LayerKind::media;c.id=c.take_id=c.source_id=c.participant_id=asset.id;c.range={0,1};
    if(fading)c.fade_in=TimeRange{0,reamier::Time(2,30)};
    VideoTrack tr;tr.id="track";tr.clips={c};scene.tracks={tr};
    Engine engine{false,false};
    int owner=0;requests::Admission gate;
    Work w{};w.snap=p;w.target={nullptr,1,96,64};w.root=w.project=&owner;
    w.options.backend=RenderBackend::cpu;
    auto q=w.options.preview_quota=std::make_shared<preview_ram::Quota>();
    q->configure(4*preview_ram::MiB,false);q->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
    w.stamp={gate.epoch(),1,0,false};w.time=reamier::Time(1,30);
    auto old=engine.draw(w,gate);
    constexpr auto center=32*96+48;
    if(!(old.pixels.at(center)&0xff0000))throw std::runtime_error("Old sample was not red");
    fs::rename(replacement,source);
    w.time=reamier::Time(2,30);w.display_cache=true;w.coverage_epoch=1;
    w.job=std::make_shared<PreviewJob>();w.job->range={2,28};
    w.stamp={gate.epoch(),2,0,false};
    Result fresh;
    try {fresh=engine.draw(w,gate);}
    catch(const ViewerCancelled&) {w.stamp={gate.epoch(),3,0,false};fresh=engine.draw(w,gate);}
    if(!fresh.cached || !fresh.report || fresh.report->frames!=28 ||
       !(fresh.cached->canvas.at(center)&0xff00) || (fresh.cached->canvas.at(center)&0xf00000))
        throw std::runtime_error("Stale source in new display span");
}
// Use the same frame grid and renderer as an ordinary stopped seek. Verify
// every RGB pixel independently of the native trace and its hit flags.
// Cross-session exercise: use a fresh worker, quota, revision, native
// handles and bank. The CPU and Vulkan paths have different pixel formats.
void diskRestart(bool gpu) {
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/("reamier-disk-restart-"+std::to_string(perf::ns()));
    if(!fs::create_directory(dir))throw std::runtime_error("Missing cache fixture directory");
    struct Remove {fs::path p; ~Remove(){std::error_code ec;fs::remove_all(p,ec);}} remove{dir};
    std::vector<unsigned> cpu;
    std::vector<std::uint8_t> rgba;
    for(int pass=0;pass<5;++pass) {
        auto snap=std::make_shared<host::PreparedProject>();
        auto& scene=snap->scene;scene.width=96;scene.height=64;scene.frame_rate=30;
        snap->revision=pass+1;
        Clip c;c.kind=LayerKind::solid;c.id=c.take_id=c.participant_id="red";
        c.range={0,1};c.rgb=pass==2?0x1122ef:0xf02211;
        VideoTrack tr;tr.id="track";tr.clips={c};scene.tracks={tr};
        auto bank=std::make_shared<IdleBank>();
        IdleRenderer worker;
        requests::Admission admission;
        IdleRequest request{};
        auto& w=request.work;
        w.snap=snap;w.target=Target{nullptr,uintptr_t(pass+1),96,64};
        w.bank=bank;w.coverage_epoch=pass+1;w.project=w.root=snap.get();
        w.stamp={admission.epoch(),1,0,false};
        auto& opt=w.options;
        opt.checkpoint_directory=(dir/"Feedback").u8string();opt.auto_viewer_disk=true;
        opt.backend=gpu?RenderBackend::gpu:RenderBackend::cpu;
        opt.software_only=opt.allow_software_vulkan=gpu;
        opt.preview_quota=std::make_shared<preview_ram::Quota>();
        opt.preview_quota->configure(32*preview_ram::MiB,false);
        opt.preview_quota->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
        request.end=30;request.cursor=0;request.selection={0,30};
        admission.invalidate();
        if(worker.run(request,admission).report || bank->epoch)
            throw std::runtime_error("Cancelled disk work ran");
        w.stamp.epoch=admission.epoch();
        if(pass==4) {
            opt.preview_quota->configure(96*64*4,false);
            opt.checkpoint_directory=(dir/"manual"/"Feedback").u8string();
            bank->key.assign(w);bank->previous=snap;bank->epoch=w.coverage_epoch;
            bank->stamps=std::make_shared<const IdleBank::Sources>();
            bank->frames.scope(bank->epoch,opt.preview_quota);
            auto held=bank->frames.reserve(96,64);
            held->gpu.rgba=rgba;held->canvas=cpu;
            if(!bank->frames.commit(0,held,true,true,10))throw std::runtime_error("Manual setup failed");
        }
        const auto deadline=perf::Clock::now()+std::chrono::seconds(8);
        IdleResult ready;
        do {
            ready=worker.run(request,admission);
            if(ready.report && ready.report->frames)break;
            std::this_thread::sleep_for(std::chrono::milliseconds(115));
        } while(perf::Clock::now()<deadline);
        if(pass==4 && (!ready.saved || ready.saved->spans!=disk::Spans{{0,10}} || worker.engine))
            throw std::runtime_error("Uncached tail pre-empted a full manual RAM prefix");
        auto hit=bank->find(w,0).entry;
        const bool restore=pass==1 || pass==3;
        if(!hit || !ready.saved || ready.saved->spans.empty() || ready.stats.hits!=unsigned(restore) ||
           ready.stats.writes!=unsigned(!restore) || (restore && worker.engine))
            throw std::runtime_error("Persistent disk reuse failed for pass "+std::to_string(pass));
        if(!pass){cpu=hit->canvas;rgba=hit->gpu.rgba;}
        else if((cpu==hit->canvas && rgba==hit->gpu.rgba)!=(restore || pass==4))
            throw std::runtime_error("Stale disk pixels or changed restart colors");
    }
}

void staticLaps(bool gpu,bool moving,bool folder=false) {
    auto snap=std::make_shared<host::PreparedProject>();
    auto& scene=snap->scene;scene.width=96;scene.height=64;scene.frame_rate=30;
    auto solid=[](std::string name,unsigned rgb){
        Clip c;c.kind=LayerKind::solid;c.id=c.take_id=c.participant_id=name;c.range={0,1};c.rgb=rgb;
        VideoTrack t;t.id=name+"-track";t.clips={c};return t;
    };
    auto back=solid("back",0x171925),middle=solid("middle",0xd0a54c);
    middle.clips[0].opacity=.35;
    middle.clips[0].effects={Effect{"shade","reamier.vignette",true,{},{}}};
    scene.tracks={middle,back};
    if(moving){
        auto front=solid("foreground",0xff2266);
        front.clips[0].fade_in=TimeRange{0,1};
        if(folder) {
            // The first root track moves. Only the independent folder in
            // front may be cached, never the accumulator beneath it.
            VideoTrack container;container.id="group";container.opacity=.6;
            back.folder=middle.folder=container.id;
            scene.tracks={container,middle,back,front};
        } else scene.tracks.insert(scene.tracks.begin(),front);
    }
    constexpr int count=30;
    Target target{nullptr,1,96,64};
    RendererOptions opt;opt.backend=gpu?RenderBackend::gpu:RenderBackend::cpu;
    opt.software_only=opt.allow_software_vulkan=gpu;
    opt.preview_quota=std::make_shared<preview_ram::Quota>();
    opt.preview_quota->configure(32*preview_ram::MiB,false);opt.preview_quota->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
    opt.heap_quota=std::make_shared<gpu_memory::Pool>();
    auto job=std::make_shared<PreviewJob>();job->range={0,ram::Bytes(count)};
    requests::Admission admission;requests::Count seq=0;
    int owner=0;
    const auto draw=[&](Engine& engine,int frame,bool cache,bool replay,bool allowRaw=true) {
        Work w{};w.snap=snap;w.time=reamier::Time(frame,30);w.options=opt;w.target=target;
        w.stamp={admission.epoch(),++seq,0,false};
        w.root=w.project=&owner;w.display_cache=cache;w.coverage_epoch=cache?7:0;
        // New independent RAW entries survive a display namespace reset.
        w.allow_raw=allowRaw;
        if(cache)w.job=job;
        w.replay_only=replay;
        return engine.draw(w,admission);
    };
    Engine engine{false,false},cold{false,false};
    ram::Saved first;
    for(int i=0;i<count;++i){
        auto r=draw(engine,i,true,false);
        if(!r.cached || !r.report)throw std::runtime_error("Incomplete static capture");
        if(!i)first=r.cached;
        if(!moving) {
            if(r.cached!=first || r.report->bytes!=96*64*4 || r.report->frames!=count ||
               r.composed!=(i==0))throw std::runtime_error("Static selection did not share one display image");
        } else {
            cold.resident.active=false;
            auto ref=draw(cold,i,true,false,false);
            if(ref.raw_hit)throw std::runtime_error("Uncached reference reused RAW");
            if(!ref.cached || r.cached->gpu.rgba!=ref.cached->gpu.rgba || r.cached->canvas!=ref.cached->canvas)
                throw std::runtime_error("Static prefix changed moving foreground");
            if((gpu?r.diagnostic.gpu_static_prefix_hits:r.diagnostic.static_prefix_hits)!=std::uint64_t(i))
                throw std::runtime_error("Static RAW group recomputed");
        }
    }
    for(int lap=0;lap<2;++lap)for(int i=0;i<count;++i){
        auto r=draw(engine,i,true,true);
        if(!r.display_hit || r.composed || r.decode.cpu || r.decode.original || r.decode.gpu ||
           (!moving && r.cached!=first))throw std::runtime_error("Static replay missed its saved image");
    }
}
// A stopped timer must populate the selected interval without ever starting
// a RAM loop. Then play through the normal request queue and actual WSI twice.
// The references are independently drawn without RAW or display history.
void idlePlayback(const Snapshot& snap,RendererOptions opt,
                  const std::vector<std::vector<unsigned>>& reference) {
    struct Close {~Close(){trace.stop();rv::shutdown();}} close;
    const auto count=int(reference.size());
    const int cursor=count-1;
    int owner=0;
    // No budget, device, decoder or pixel storage shared with the references.
    opt.preview_quota=std::make_shared<preview_ram::Quota>();
    opt.preview_quota->configure(32*preview_ram::MiB,false);
    opt.preview_quota->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
    opt.heap_quota=std::make_shared<gpu_memory::Pool>();
    show();
    auto& window=session->window;
    window.poll();window.resize(96,64+2*window.bar());
    IdleInput input{count/30.,0,count/30.,true};
    const auto step=[&](int frame,bool playing) {
        tick(&owner,&owner,snap,frame/30.,opt,false,false,{},nullptr,playing,{},{},input);
        if(!session || !session->error.empty() || !ram_preview_status().empty())
            throw std::runtime_error("Idle work closed the Viewer, failed or started a RAM loop");
    };
    const auto wait=[&](int frame,bool playing) {
        const auto deadline=perf::Clock::now()+std::chrono::seconds(12);
        do {
            step(frame,playing);
            if(session->gpu && session->shown==snap && session->stamp==reamier::Time(frame,30) &&
               session->wanted.playing==playing && session->lastAccepted==session->wanted.id) {
                if(!awaitCanvasPixel(window,48,32,reference[frame][32*96+48]) ||
                   canvasRgb(window)!=reference[frame])
                    throw std::runtime_error("Idle playback differs from uncached X11 pixels");
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        } while(perf::Clock::now()<deadline);
        throw std::runtime_error("Ordinary Vulkan request failed to reach the native canvas");
    };
    wait(cursor,false);
    const auto coverage=[&]{return native_history_coverage(&owner,0,input.end,600,"");};
    if(coverage().find("r\t")!=std::string::npos)
        throw std::runtime_error("Busy foreground request unexpectedly published idle RAM");
    input.busy=false;
    const auto deadline=perf::Clock::now()+std::chrono::seconds(20);
    while(coverage().find("r\t0\t600\n")==std::string::npos) {
        if(perf::Clock::now()>=deadline)
            throw std::runtime_error("Idle Viewer did not autonomously cache the VFR selection: "+coverage());
        step(cursor,false);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if(canvasRgb(window)!=reference[cursor])
        throw std::runtime_error("Idle rendering overwrote the stopped Viewer");
    trace.start();
    for(int lap=0;lap<2;++lap)for(int i=0;i<count;++i)wait(i,true);
    trace.stop();
    int hits=0;
    for(std::size_t i=0;i<trace.size();++i) {
        const auto& row=trace[i];
        if(row.event!=perf::Event::accepted)continue;
        if(!row.playing || !row.direct_api_ok || !row.resident_viewer_hit ||
           row.frame!=hits%count || row.phases[unsigned(perf::Stage::original_decode)].count ||
           row.phases[unsigned(perf::Stage::source_pull_mlt)].count)
            throw std::runtime_error("Normal transport decoded a source or failed to replay an idle image");
        ++hits;
    }
    if(hits!=2*count || session->idle_hits!=std::uint64_t(hits) || session->idle_decodes || session->idle_composes)
        throw std::runtime_error("Incomplete idle replay or repeated decode/composition");
    if(!toggle_ram_preview(0,input.end,&owner,snap))throw std::runtime_error("Manual preview not admitted");
    const auto limit=perf::Clock::now()+std::chrono::seconds(18);
    while(!session->observed) {
        tick(&owner,&owner,snap,0,opt,false,false,{},nullptr,false,{},{},input);
        if(perf::Clock::now()>=limit || !session->preview_error.empty())
            throw std::runtime_error("Manual preview could not take over idle capacity");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    wait(1,true);
    if(session->idle_hits!=std::uint64_t(hits+1))
        throw std::runtime_error("Starting transport discarded the prepared manual range");
    // Clocked playback can consume the handoff before the timer ever
    // observes the first ordinary result. No new idle job runs during play.
    session->idle_report.reset();
    if(coverage().find("r\t0\t600\n")==std::string::npos)
        throw std::runtime_error("Published RAM coverage was unavailable between ticks");
    step(1,true);
    if(coverage().find("r\t0\t600\n")==std::string::npos)
        throw std::runtime_error("The transferred manual range disappeared during playback");
    // Model host callbacks that are slower than 30 Hz. A tick can
    // skip a source index while both frames still have time to present.
    input.speed=1.;input.loop_end=input.end;
    const auto start=perf::Clock::now();
    trace.start();
    auto pulse=[&] {
        const auto elapsed=std::chrono::duration<double>(perf::Clock::now()-start).count();
        tick(&owner,&owner,snap,std::fmod(elapsed,input.end),opt,false,false,{},nullptr,true,{},{},input);
    };
    for(int i=0;i<12;++i) {
        pulse();
        std::this_thread::sleep_for(std::chrono::milliseconds(45));
    }
    // No UI heartbeat: bounded coast then stop, not free running.
    std::this_thread::sleep_for(std::chrono::milliseconds(170));
    input.speed=0;
    step(0,false);
    trace.stop();
    unsigned paced=0;
    for(std::size_t i=0;i<trace.size();++i) {
        const auto& row=trace[i];
        if(!row.playing || !row.direct_api_ok)continue;
        if(!row.resident_viewer_hit || row.decodes || row.composes)
            throw std::runtime_error("Clocked playback recalculated a cached frame");
        if(row.frame!=int(paced)%count || !row.clocked || row.sequence!=paced+1)
            throw std::runtime_error("Timer jitter lost a cached presentation at slot "+std::to_string(paced));
        if(!row.present_begin || row.present_end<row.present_begin)
            throw std::runtime_error("Presentation timing missing");
        if(row.present_begin>=row.ticket.tick+100000000ULL)
            throw std::runtime_error("Playback outlived the last transport heartbeat");
        ++paced;
    }
    if(paced<2u*unsigned(count))throw std::runtime_error("Native playback waited for timer ticks");
    if(!session->reading.stopped || session->reading.dropped || session->reading.tenths<=0)
        throw std::runtime_error("Timer jitter generated false drops or lost playback FPS");
    const auto stable=session->idle_hits;
    wait(0,false);
    for(int i=0;i<5;++i)step(0,false);
    if(session->idle_hits!=stable)throw std::runtime_error("Stopped clock kept presenting");
    // Repeated zero positions occur while a device is starting. A live
    // timer alone must not keep restarting playback on a stalled position.
    trace.start();input.speed=1;
    step(0,true);
    std::this_thread::sleep_for(std::chrono::milliseconds(64));
    for(int i=0;i<16;++i) {
        step(0,true);
        std::this_thread::sleep_for(std::chrono::milliseconds(14));
    }
    trace.stop();
    for(std::size_t i=0;i<trace.size();++i)
        if(trace[i].clocked && trace[i].direct_api_ok && (trace[i].sequence!=1 || trace[i].frame!=0))
            throw std::runtime_error("Playback ran ahead of a stationary audio device");
    if(session->transport)throw std::runtime_error("Stalled audio restarted autonomous playback");
    step(1,true);
    if(!session->transport)throw std::runtime_error("Moving audio never rearmed playback");
    const auto previous=session->admission.epoch();
    step(4,true);
    if(session->admission.epoch()==previous)throw std::runtime_error("Transport seek retained obsolete clock");
    input.speed=0;
    step(4,true);
    if(session->transport)throw std::runtime_error("Recording or xrun did not disarm playback");
    // Starting and stopping an edit does not change the host snapshot. Even
    // at a cached time, the transient value must bypass all display history.
    wait(0,false);
    trace.start();
    auto edit=input.scrub=std::make_shared<Scrub>();
    edit->effect="original|-";edit->key="translate_x";edit->type="clip";edit->id="original";
    edit->insert=Effect{edit->effect,"reamier.transform",true,{{"translate_x",0}},{}};
    edit->value=24;
    const auto scrubLimit=perf::ns()+5'000'000'000;
    do {
        edit->heartbeat=perf::ns();
        step(0,false);
        if(perf::ns()>scrubLimit)throw std::runtime_error("Native scrub not submitted by tick");
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
    } while(!edit->shown.load());
    while(canvasRgb(window)==reference[0] && perf::ns()<scrubLimit)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if(session->requested!=snap || !session->continuous || canvasRgb(window)==reference[0] ||
       !snap->scene.tracks.front().clips.front().effects.empty())
        throw std::runtime_error("Stale display hit or scrub edited the host snapshot");
    // A scrub presents without another tick, but the normal capture still
    // needs its submit/finish/queue times to distinguish observation loss.
    session->collect();
    trace.stop();
    bool measured=false;
    for(std::size_t i=0;i<trace.size();++i) {
        const auto& row=trace[i];
        if(row.sequence && !row.playing && row.direct_api_ok && row.submitted &&
           row.finished>=row.begin && row.queue_begin>=row.finished && row.present_end>=row.queue_begin)
            measured=true;
    }
    if(!measured)throw std::runtime_error("No scrub in the native performance capture");
    const auto gesture=session->admission.epoch();
    interrupt_idle();
    if(session->admission.epoch()==gesture || session->scrub)
        throw std::runtime_error("Host action retained a running scrub");
    edit->active=false;
    input.scrub.reset();
    wait(0,false);
    // A Viewer with a closed tab cannot wait for another idle window to
    // release the range transferred from manual to ordinary playback.
    const auto release=perf::Clock::now()+std::chrono::seconds(3);
    while(opt.preview_quota->used(preview_ram::Tier::history)) {
        tick(nullptr,nullptr,{},0,opt,false,false,{},nullptr,true,{},{},input);
        if(perf::Clock::now()>=release)throw std::runtime_error("Closed tab retained manual playback RAM");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::cout<<"Idle X11 Lavapipe: VFR, reverse B frames across long GOP, ordinary playback, "
             <<hits<<" native hits, RGB identical\n";
}
// Move a transform several times without giving REAPER another timer tick.
// Compare every settled canvas to an independent uncached Vulkan render.
void numericScrub(Window& window,const Snapshot& source,RendererOptions opt) {
    namespace fs=std::filesystem;
    auto snap=std::make_shared<host::PreparedProject>(*source);
    const auto dir=fs::temp_directory_path()/("rm-scrub-"+std::to_string(perf::ns()));
    if(!fs::create_directory(dir))throw std::runtime_error("Scrub fixture directory");
    struct Cleanup {fs::path dir;~Cleanup(){std::error_code ec;fs::remove_all(dir,ec);}} cleanup{dir};
    const auto path=dir/"local.mp4";
    auto& media=snap->scene.media.front();
    fs::copy_file(fs::u8path(media.path),path);
    media=original::inspect(path.u8string()).asset;media.id="original";
    auto& effects=snap->scene.tracks.front().clips.front().effects;
    effects.push_back(Effect{"drag","reamier.transform",true,{{"translate_x",0}},{}});
    Work work{};
    work.snap=snap;work.options=opt;
    work.target={window.platform,window.canvas,96,64};
    requests::Admission gate;
    work.stamp={gate.epoch(),1,0,false};
    std::vector<std::vector<unsigned>> expected;
    const double steps[]={12,-8,28,0};
    {
        Engine cold{false,false};
        work.allow_raw=false;
        for(const auto value:steps) {
            auto sample=std::make_shared<host::PreparedProject>(*snap);
            sample->scene.tracks.front().clips.front().effects.back().parameters["translate_x"]=value;
            work.snap=sample;
            auto image=cold.draw(work,gate);
            const auto prior=canvasRgb(window);
            if(!image.completed || !std::move(image.completed).consume([&](VulkanPreview v,int w,int h){
                return present(work.target,v,w,h);
            }))throw std::runtime_error("Missing uncached transform");
            const auto end=perf::ns()+2'000'000'000;
            while(canvasRgb(window)==prior) {
                if(perf::ns()>end)throw std::runtime_error("Transform control did not move");
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            expected.push_back(canvasRgb(window));
        }
    }
    work.snap=snap;work.allow_raw=true;
    auto input=work.scrub=std::make_shared<Scrub>();
    input->type="clip";input->id="original";input->effect="drag";input->key="translate_x";input->value=steps[0];input->heartbeat=perf::ns();
    Engine engine{false,false};
    auto task=std::async(std::launch::async,[&]{return run_scrub(engine,work,gate);});
    bool matched=true;
    for(unsigned i=0;i<expected.size();++i) {
        input->value=steps[i];
        const auto end=perf::ns()+5'000'000'000;
        while(canvasRgb(window)!=expected[i]) {
            input->heartbeat=perf::ns();
            if(perf::ns()>end){matched=false;break;}
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if(!matched)break;
    }
    input->active=false;input->value=steps[0];
    auto done=task.get();
    if(!matched || !done.scrub_end || done.scrub_failed || input->shown!=expected.size() ||
       canvasRgb(window)!=expected.back() || effects.back().parameters.at("translate_x")!=0)
        throw std::runtime_error("Scrub did not preserve native pixels, snapshot or release");
    // Simulate a source disappearing while a stopped result awaits WSI.
    work.prepared.reset();work.continuous=false;work.scalar=steps[0];
    input=work.scrub=std::make_shared<Scrub>();
    input->type="clip";input->id="original";input->effect="drag";input->key="translate_x";
    input->heartbeat=perf::ns();
    auto queued=render_work(engine,work,gate);
    if(!queued.result.completed)throw std::runtime_error("Missing stopped scrub lease");
    fs::rename(path,dir/"moved.mp4");
    input->heartbeat=perf::ns();
    if(present_work(std::move(queued),gate).result.gpu)
        throw std::runtime_error("Presented a scratch frame after its source moved");
}
#include "viewer_drag_surface.inc"
// Several interactions on the same completed lease. Compare the actual
// swapchain output with the pixel-center lookup of the full-sized frame.
void viewportMoves(Window& window,const Snapshot& snap,RendererOptions opt,const std::vector<unsigned>& reference) {
    requests::Admission admission;
    Engine engine{false,false};
    for(const bool packed:{false,true}) {
        Work w{};w.snap=snap;w.options=opt;w.stamp={admission.epoch(),1,0,false};
        w.target={window.platform,window.canvas,window.w,window.h};
        w.continuous=packed;
        w.target.interactive=true;
        w.settings.zoom=1.25;w.settings.panX=-15;w.settings.panY=9;
        w.target.viewport=w.settings;
        auto frame=engine.draw(w,admission);
        if(frame.image || !frame.pixels.empty() || !frame.completed ||
           !std::move(frame.completed).consume([&](VulkanPreview gpu,int width,int height) {
            if(gpu.packed_rgba8!=packed || width!=window.w || height!=window.h)return false;
            auto& s=w.target.viewport;
            for(int step=0;step<7;++step) {
                if(step==1) {s.zoom=.75;s.panY=-13;s.overscan=.15;}
                if(step==2) {s.roi=true;s.x0=17;s.x1=76;s.y0=5;s.y1=32;}
                if(step==3) {s.zoom=12;s.panX=4;w.target.guide.points={{21,17}};}
                if(step==4) {s.x1=s.x0;w.target.guide={};}
                // Return through 100% on the existing surface and zoom again.
                if(step==5)s=Settings{};
                if(step==6)s.zoom=1.25;
                const View view{window.w,window.h,width,height,s.zoom,s.panX,s.panY,s.overscan};
                std::vector<unsigned> expected(reference.size(),0x121417);
                for(int y=0;y<window.h;++y)for(int x=0;x<window.w;++x) {
                    const auto [u,v]=view.source(x,y);
                    if(!inside(0,width,u) || !inside(0,height,v))continue;
                    if(s.roi && (!inside(s.x0,s.x1,u) || !inside(s.y0,s.y1,v)))continue;
                    expected[y*window.w+x]=reference[v*width+u];
                }
                w.target.guide.paint(window.w,window.h,[&](int l,int t,int r,int b) {
                    for(int y=t;y<b;++y)for(int x=l;x<r;++x)expected[y*window.w+x]=0x00ffff;
                });
                if(!present(w.target,gpu,width,height))return false;
                const auto limit=perf::ns()+2'000'000'000;
                while(canvasRgb(window)!=expected) {
                    if(perf::ns()>=limit)throw std::runtime_error("GPU viewport pixel mismatch at step "+std::to_string(step));
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
            }
            return true;
        }))throw std::runtime_error("Pan, zoom or ROI did not reuse a direct GPU image");
    }
}
void previewLaps(Window& window,const std::string& path,bool gpu,int count) {
    Target target{window.platform,window.canvas,window.w,window.h};
    auto snap=std::make_shared<host::PreparedProject>();
    auto& scene=snap->scene;
    auto source=original::inspect(path).asset;
    if(!source.direct_original || source.width!=96 || source.height!=64)
        throw std::runtime_error("Expected a real 96x64 original");
    source.id="original";scene.media={source};
    scene.width=96;scene.height=64;scene.frame_rate=30;
    Clip c;c.kind=LayerKind::media;c.id=c.participant_id=c.take_id=c.source_id=source.id;
    c.range={0,1};c.opacity=.8;
    if(gpu) {
        // Reverse across the 120-sample GOP boundary (PTS 125/30).
        c.mapping.source_origin=reamier::Time(126,30);c.mapping.rate=-1;
    } else {
        // Trim both ends and jump nonmonotonically. PTS holds on [4,8)
        // and [11,14) must resolve identically through display history.
        c.range={reamier::Time(1,30),reamier::Time(7,30)};
        c.effects={Effect{"map","reamier.time_remap",true,{{"source_time",0}}, {}}};
        snap->automation.push_back({"map","source_time",0,
            std::make_shared<const std::vector<double>>(std::vector<double>{
                0.,4./30,7./30,126./30,11./30,13./30,8./30,0.})});
    }
    Clip base;base.kind=LayerKind::solid;base.id=base.participant_id=base.take_id="base";
    base.range={0,1};base.rgb=0x37214d;
    VideoTrack a,b;a.id="front";a.clips={c};b.id="back";b.clips={base};scene.tracks={a,b};
    RendererOptions opt;opt.backend=gpu?RenderBackend::gpu:RenderBackend::cpu;
    opt.software_only=opt.allow_software_vulkan=gpu;
    opt.preview_quota=std::make_shared<preview_ram::Quota>();
    opt.preview_quota->configure(32*preview_ram::MiB,false);opt.preview_quota->observe([]{return preview_ram::HostRam{};},UINT64_MAX);
    opt.heap_quota=std::make_shared<gpu_memory::Pool>();
    auto job=std::make_shared<PreviewJob>();job->range={0,ram::Bytes(count)};
    requests::Admission admission;requests::Count seq=0;
    int owner=0;
    const auto draw=[&](Engine& engine,int frame,bool cache,bool replay,bool allowRaw=true) {
        Work w{};w.snap=snap;w.time=reamier::Time(frame,30);w.options=opt;w.target=target;
        w.stamp={admission.epoch(),++seq,0,false};
        w.root=w.project=&owner;w.display_cache=cache;w.coverage_epoch=cache?7:0;
        // New independent RAW entries survive a display namespace reset.
        w.allow_raw=allowRaw;
        if(cache)w.job=job;
        w.replay_only=replay;
        return engine.draw(w,admission);
    };
    const auto submit=[&](Result& r,bool packed) {
        if(!r.completed || !std::move(r.completed).consume([&](VulkanPreview v,int w,int h){
            return v.packed_rgba8==packed && present(target,v,w,h);
        }))throw std::runtime_error("Missing native presentation or wrong display format");
    };
    std::vector<std::vector<unsigned>> reference;
    {
        Engine cold{false,false};
        for(int i=0;i<count;++i) {
            auto r=draw(cold,i,false,false,false);
            if(!gpu) {reference.push_back(std::move(r.pixels));continue;}
            const auto prior=readCanvasPixel(window,48,32);
            submit(r,false);
            // Every source sample in the reverse walk has a distinct flat color.
            const auto limit=perf::ns()+2'000'000'000ULL;
            while(readCanvasPixel(window,48,32)==prior) {
                if(perf::ns()>=limit)throw std::runtime_error("Ordinary seek failed to advance on X11");
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            reference.push_back(canvasRgb(window));
        }
    }
    if(!gpu && (reference[0]!=reference[7] || reference[0]==reference[1] ||
                reference[1]!=reference[2] || reference[4]!=reference[5] ||
                reference[2]==reference[3] || reference[1]==reference[6]))
        throw std::runtime_error("VFR hold, trim or time remap control did not select the expected samples");
    Engine engine{false,false};
    const auto started=perf::ns();
    for(int i=0;i<count;++i) {
        auto r=draw(engine,i,true,false);
        if(r.display_hit || !r.cached || !r.cached->valid() || !r.report || r.report->frames!=ram::Bytes(i+1))
            throw std::runtime_error("Incomplete cold display capture");
        if(gpu && (!r.completed || !r.diagnostic.gpu_dispatches || r.cached->gpu.rgba.size()!=96*64*4))
            throw std::runtime_error("Expected composed RGBA8 GPU capture");
        if(!gpu && r.cached->canvas!=reference[i])throw std::runtime_error("CPU cold canvas differs from ordinary render");
        // A precomputed native lease can be released without presenting.
    }
    const auto prepared=perf::ns();
    const auto cold=engine.renderer->diagnostics();
    if(!cold.original_decode_frames || (gpu ? cold.direct_presentations : cold.cpu_frames)!=ram::Bytes(count))
        throw std::runtime_error("Preparation did not read originals and render the selected interval exactly once");
    std::vector<double> times;
    std::uint64_t first=0;
    for(int lap=0;lap<2;++lap) {
        int ramHits=0,vramHits=0;
        for(int i=0;i<count;++i) {
            const auto before=engine.renderer->diagnostics();
            const auto begin=perf::ns();
            auto r=draw(engine,i,true,true);
            const auto& after=r.diagnostic;
            if(!r.display_hit || !r.cached || r.decode.original || r.decode.cpu || r.decode.gpu ||
               after.original_decode_frames!=cold.original_decode_frames ||
               after.cpu_decode_frames!=cold.cpu_decode_frames || after.source_worker_frames!=cold.source_worker_frames ||
               after.gpu_frames!=cold.gpu_frames || after.cpu_frames!=cold.cpu_frames)
                throw std::runtime_error("Preview hit repeated an original read or render");
            if(gpu) {
                if(!r.completed.replayed())throw std::runtime_error("Vulkan replay used the compositor");
                if(r.completed.replayed_from_ram()) {
                    if(after.gpu_dispatches || after.gpu_submissions)
                        throw std::runtime_error("RAM restore dispatched a shader");
                    ++ramHits;
                } else {
                    if(after.resident_viewer_hits!=before.resident_viewer_hits+1 ||
                       after.direct_presentations!=before.direct_presentations)
                        throw std::runtime_error("VRAM replay ran the ordinary renderer");
                    ++vramHits;
                }
                submit(r,true);
            } else {
                if(r.cached->canvas!=reference[i])throw std::runtime_error("CPU replay changed display pixels");
                ++ramHits;
            }
            const auto submitted=perf::ns();
            if(!first)first=submitted;
            if(lap)times.push_back(double(submitted-begin)/1e6);
            if(gpu && (!awaitCanvasPixel(window,48,32,reference[i][32*96+48]) ||
                       canvasRgb(window)!=reference[i]))
                throw std::runtime_error("Packed replay differs from ordinary X11 display pixels");
        }
        if(gpu && (count<=4 ? vramHits!=count : !ramHits || !cold.resident_viewer_evictions))
            throw std::runtime_error("Expected VRAM retention or actual eviction followed by RAM replay");
        if(lap) {
            std::sort(times.begin(),times.end());
            const auto pct=[&](double fraction){return times[std::size_t(std::ceil(fraction*times.size()))-1];};
            std::cout<<(gpu?"X11 Lavapipe":"CPU canvas")
                     <<" 96x64 source/comp/display, frames="<<count<<" cold_decodes="<<cold.original_decode_frames
                     <<" prepare_ms="<<double(prepared-started)/1e6<<" first_handoff_ms="<<double(first-started)/1e6
                     <<" replay_service_ms p50="<<pct(.5)<<" p95="<<pct(.95)<<" p99="<<pct(.99)
                     <<" VRAM="<<vramHits<<" RAM="<<ramHits<<" decoded=0 composed=0 RGB identical\n";
        }
    }
    if(gpu && count==6) {
        numericScrub(window,snap,opt);
        dragSurface(window,snap,opt);
        viewportMoves(window,snap,opt,reference.front());
        idlePlayback(snap,opt,reference);
    }
}
// This probe uses the production timer, queue, preview job and native WSI.
// Service times end at queue presentation and do not measure panel scanout.
void pacedPreview(const std::string& path,bool twoSamples) {
    auto snap=std::make_shared<host::PreparedProject>();
    auto& scene=snap->scene;
    auto asset=original::inspect(path).asset;asset.id="original";
    if(asset.width!=3840 || asset.height!=2160 || asset.frame_rate!=30)
        throw std::runtime_error("Expected 4K 30 fps source");
    scene.media={asset};scene.width=asset.width;scene.height=asset.height;scene.frame_rate=30;
    for(int layer=0;layer<2;++layer) {
        Clip c;c.kind=LayerKind::media;c.source_id=asset.id;c.id=c.participant_id=c.take_id="clip"+std::to_string(layer);
        c.range={0,3};c.opacity=layer?1.:.65;c.mapping.source_origin=reamier::Time(layer,2);
        if(layer && !twoSamples){c.kind=LayerKind::solid;c.rgb=0x244876;c.source_id.clear();}
        VideoTrack track;track.id="track"+std::to_string(layer);track.clips={c};
        scene.tracks.push_back(track);
    }
    RendererOptions opt;opt.backend=RenderBackend::gpu;
    opt.allow_software_vulkan=opt.software_only=true;
    opt.preview_quota=std::make_shared<preview_ram::Quota>();
    opt.preview_quota->configure(opt.preview_bytes,false);
    opt.heap_quota=std::make_shared<gpu_memory::Pool>();
    int owner=0;
    struct Close {~Close(){rv::shutdown();}} close;
    show();
    const auto requested=perf::ns();
    std::uint64_t firstObserved=0;
    if(!toggle_ram_preview(0.,.3))throw std::runtime_error("Could not queue UHD preview");
    const auto limit=perf::Clock::now()+std::chrono::seconds(120);
    Progress state;
    while(perf::Clock::now()<limit) {
        tick(&owner,&owner,snap,0,opt,false,false);
        if(!session)throw std::runtime_error("UHD preview unexpectedly closed");
        if(!session->preview_error.empty())throw std::runtime_error(session->preview_error);
        if(!session->preview && !session->selection)
            throw std::runtime_error("UHD preview invalidated before playback: "+session->error);
        if(session->observed && !firstObserved)firstObserved=perf::ns()-requested;
        if(session->preview && session->preview->read(state) && state.second &&
           state.shown+state.skipped>=3*state.loaded)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    if(!state.second || !state.loaded || !state.shown)
        throw std::runtime_error("UHD preview failed to advance through a second native loop");
    if(state.second->decodes || state.second->composes ||
       state.second->ram+state.second->gpu+state.second->drops!=state.loaded)
        throw std::runtime_error("UHD preview repeated work or miscounted the second loop");
    std::cout<<"UHD30 "<<(twoSamples?"two samples":"original over solid")<<", 3840x2160 source/comp, Xvfb "
             <<(session->preview_cpu?"CPU fallback ":"Lavapipe ")
             <<session->window.w<<"x"<<session->window.h<<" loaded="<<state.loaded<<"/9"
             <<" first_observation_ns="<<firstObserved<<" missed_timer_paints="<<session->missed_paints
             <<" "<<state.second->summary()<<std::endl;
}
void pacedUhd(const std::string& path,bool profileGraph) {
    using Clock=std::chrono::steady_clock;
    auto fixture=std::make_shared<host::PreparedProject>();
    auto& scene=fixture->scene;
    auto a=original::inspect(path).asset;
    if(a.width!=3840 || a.height!=2160 || a.frame_rate!=30)throw std::runtime_error("Expected 4K 30 fps");
    a.id="bench-media";scene.media={a};
    scene.width=3840;scene.height=2160;scene.frame_rate=30;
    Clip c;c.kind=LayerKind::media;c.source_id=a.id;c.id=c.take_id=c.participant_id="bench-clip";
    c.range={0,6};
    VideoTrack tr;tr.id="bench-track";tr.clips={c};scene.tracks={tr};
    RendererOptions opt;opt.backend=RenderBackend::gpu;
    opt.allow_software_vulkan=opt.software_only=true;
    int owner=0;
    struct Close {~Close(){rv::shutdown();}} close;
    show();
    const auto initial=Clock::now();
    const auto warm=initial+std::chrono::seconds(45);
    while(Clock::now()<warm) {
        tick(&owner,&owner,fixture,0,opt,false,false);
        if(session && session->shown==fixture && session->gpu)break;
        if(session && !session->error.empty())throw std::runtime_error(session->error);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if(!session || !session->gpu || session->shown!=fixture)
        throw std::runtime_error("4K warmup did not use native Vulkan");
    const auto firstMs=std::chrono::duration<double,std::milli>(Clock::now()-initial).count();
    const auto warmDecoded=session->latest_original_frames;
    // First capture the ordinary full graph on the same canvas. A blank
    // surface is not a reference image, even if submission succeeded.
    std::vector<unsigned> reference;
    const auto waitCanvas=Clock::now()+std::chrono::seconds(3);
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        reference=canvasRgb(session->window);
        if(std::count_if(reference.begin(),reference.end(),[](auto pixel) {
            return (pixel&0xff0000)>0xb00000 && (pixel&0xff)<80;
        })>100)break;
        reference.clear();
    } while(Clock::now()<waitCanvas);
    if(reference.empty() || session->last_packed)throw std::runtime_error("Invalid full-graph reference");
    constexpr int frames=120;
    std::array<bool,frames> delivered{},onTime{};
    int errors=0,late=0,packed=0;
    trace.start();
    const auto start=Clock::now();
    // Poll faster than the target cadence and skip clock positions already missed.
    while(true) {
        auto elapsed=Clock::now()-start;
        const int i=int(std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()*30/1000000000);
        if(i>=frames)break;
        tick(&owner,&owner,fixture,double(i+1)/30,opt,false,false,{},nullptr,true);
        if(!session) throw std::runtime_error("4K Viewer closed unexpectedly");
        if(!session->error.empty()) {++errors;break;}
        if(session->gpu && session->shown==fixture) {
            const auto index=(session->stamp*reamier::Time(30)).floor()-1;
            if(index>=0 && index<frames && !delivered[index]) {
                delivered[index]=true;
                if(session->last_packed)++packed;
                if(Clock::now()-start<=std::chrono::nanoseconds((index+1)*1000000000LL/30))
                    onTime[index]=true;
                else ++late;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(7));
    }
    trace.stop();
    const auto count=std::count(delivered.begin(),delivered.end(),true);
    const auto ok=std::count(onTime.begin(),onTime.end(),true);
    const auto seconds=std::chrono::duration<double>(Clock::now()-start).count();
    std::vector<double> worker,transfer,service;
    int stale=0,submitted=0;
    for(std::size_t n=0;n<trace.size();++n) {
        const auto& sample=trace[n];
        if(sample.event==perf::Event::submitted)++submitted;
        if(!sample.result_observed)continue;
        if(sample.event==perf::Event::stale)++stale;
        worker.push_back(perf::elapsed(sample.begin,sample.finished)/1e6);
        auto api=sample.phases[unsigned(perf::Stage::direct_present_api)];
        if(api.count)transfer.push_back(api.wall_ns/1e6);
        if(sample.direct_api_ok)service.push_back(worker.back()+api.wall_ns/1e6);
    }
    const auto pct=[](std::vector<double>& data,double p){
        if(data.empty())return -1.;
        std::sort(data.begin(),data.end());
        return data[std::size_t(std::ceil(p*data.size()))-1];
    };
    std::cout<<"UHD30 Viewer, 3840x2160 composition, Xvfb Lavapipe canvas "
             <<session->window.w<<"x"<<session->window.h
             <<" requested="<<frames<<" native_observed="<<count<<" on_time="<<ok
             <<" late="<<late<<" absent="<<frames-count<<" observed_fps="<<count/seconds
             <<" seconds="<<seconds<<" buffer_observed="<<session->have_playback_buffer<<" errors="<<errors
             <<" first_handoff_ms="<<firstMs<<" demand_decodes="<<session->latest_original_frames-warmDecoded
             <<" ahead_decodes="<<session->latest_worker_frames<<" ahead_hits="<<session->latest_ready_hits
             <<" service_p50_ms="<<pct(service,.5)<<" service_p95_ms="<<pct(service,.95)<<" service_p99_ms="<<pct(service,.99)
             <<" packed="<<packed<<" submitted="<<submitted<<" finished="<<worker.size()<<" stale="<<stale
             <<" worker_p50_ms="<<pct(worker,.5)<<" worker_p95_ms="<<pct(worker,.95)
             <<" present_p95_ms="<<pct(transfer,.95)<<" trace_full="<<trace.full()<<std::endl;
    if(errors || !submitted || worker.empty() || trace.full())throw std::runtime_error("4K Viewer probe did not complete");
    // Control probe records the cost of running the full graph on a slow
    // software driver. The packed playback test must advance on screen.
    if(profileGraph) {
        if(packed)throw std::runtime_error("Full graph control used packed output");
        return;
    }
    const auto* setting=std::getenv("REAMIER_VIEWER_READ_AHEAD");
    const bool ahead=!setting || std::string_view(setting)!="0";
    if(!count || packed!=count || ahead!=session->have_playback_buffer)
        throw std::runtime_error("No native 4K playback progress or wrong decode route");
    // Seek back during playback. Compare the actual X11 RGB pixels with
    // the first frame previously produced by the ordinary float graph.
    const auto seekEnd=Clock::now()+std::chrono::seconds(6);
    while(Clock::now()<seekEnd) {
        tick(&owner,&owner,fixture,0,opt,false,false,{},nullptr,true);
        if(!session || !session->error.empty())throw std::runtime_error("4K Viewer seek failed");
        if(session->last_packed && session->stamp==reamier::Time(0) &&
           session->lastAccepted==session->wanted.id && canvasRgb(session->window)==reference)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if(Clock::now()>=seekEnd)throw std::runtime_error("Packed Viewer pixels differ from full graph");
    // Switch formats again on stop and require a new, ordinary submission.
    const auto stopEnd=Clock::now()+std::chrono::seconds(15);
    while(Clock::now()<stopEnd) {
        tick(&owner,&owner,fixture,0,opt,false,false);
        if(!session || !session->error.empty())throw std::runtime_error("4K Viewer stop failed");
        if(!session->last_packed && session->gpu && session->lastAccepted==session->wanted.id &&
           canvasRgb(session->window)==reference) {
            std::cout<<"UHD30 canvas RGB equality at seek and stop: "<<reference.size()<<" pixels"<<std::endl;
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    throw std::runtime_error("Full graph did not resume after stopping");
}

}
#include "raw_tiles.hpp"
int main(int argc,char** argv){try{
    if(argc==2 && std::string_view(argv[1])=="--static") {
        rv::staticReplacement(false);rv::staticReplacement(true);
        for(bool gpu:{false,true})rv::diskRestart(gpu);
        for(bool gpu:{false,true})rv::staticLaps(gpu,true,true);
        rv::rawTiles();
        for(bool gpu:{false,true})for(bool moving:{true,false})rv::staticLaps(gpu,moving);
    }
    else if(argc==3 && std::string_view(argv[1])=="--preview") {
        XInitThreads();
        rv::Window window;window.open();window.poll();
        window.resize(96,64+2*window.bar());
        rv::previewLaps(window,argv[2],false,8);
        rv::previewLaps(window,argv[2],true,2);
        rv::previewLaps(window,argv[2],true,6);
    }
    else if(argc==3 && std::string_view(argv[1])=="--preview-uhd"){XInitThreads();rv::pacedPreview(argv[2],false);}
    else if(argc==3 && std::string_view(argv[1])=="--preview-uhd-two-samples"){XInitThreads();rv::pacedPreview(argv[2],true);}
    else if(argc==3 && std::string_view(argv[1])=="--paced-uhd"){XInitThreads();rv::pacedUhd(argv[2],false);}
    else if(argc==3 && std::string_view(argv[1])=="--profile-uhd-graph"){XInitThreads();rv::pacedUhd(argv[2],true);}
    else if(argc==2 && std::string_view(argv[1])=="--shared-vulkan-budget") {XInitThreads();rv::viewerHeapQuota();}
    else if(argc==2 && std::string_view(argv[1])=="--shared-preview-ram") {XInitThreads();rv::viewerHistory(true,true);}
    else if(argc==2 && std::string_view(argv[1])=="--ram-history") {rv::viewerHistory(true);rv::viewerRails(true);}
    else {rv::previewScope();rv::smoke();rv::viewerHistory();rv::viewerRails();}
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
