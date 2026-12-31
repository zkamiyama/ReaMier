// SPDX-License-Identifier: GPL-3.0-or-later
// Real native X11 window and Viewer input/presentation loop with a deliberately
// tiny deterministic premultiplied image. This isolates picking from codecs/MLT.
#include "viewer.hpp"
#include "reamier/original_media.hpp"
#include "command_log.hpp"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <atomic>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#ifdef REAMIER_VIEWER_OCIO
#include <OpenColorIO/OpenColorIO.h>
#endif
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace reamier {
// Synthetic pick frames have no backing file. Never certify a media cache hit.
original::SourceStamp original::file_identity(const std::string&) { return std::nullopt; }
std::atomic<unsigned> renders{};
std::atomic<bool> blocked{},releaseBlocked{};
class Renderer::Impl {
public:
    RendererDiagnostics diagnostic;
};
Renderer::Renderer(RendererOptions opts,std::string):impl_(std::make_unique<Impl>()) {
    impl_->diagnostic.requested_backend=opts.backend;
}
Renderer::~Renderer()=default;
RendererDiagnostics Renderer::diagnostics() const {return impl_->diagnostic;}
bool Renderer::preview_busy() const noexcept {return false;}
CompletedPreview Renderer::complete_preview(const Scene& scene,Time time,std::uint64_t,bool,DisplayTransfer){
    present(scene,time,{});
    return {};
}
bool Renderer::present(const Scene& scene,Time,const PreviewSink&){
    if(scene.viewed_source=="test:gpu-fallback") ++impl_->diagnostic.gpu_decode_jobs;
    return false;
}
Frame Renderer::render(const Scene& scene,Time t) {
    const auto& tag=scene.viewed_source;
    const bool red=tag=="test:red",green=tag=="test:green" && t.to_double()>=1.0;
    if(tag=="test:blocked"){
        blocked=true;
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(3);
        while(!releaseBlocked && std::chrono::steady_clock::now()<until)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if(red || green || tag=="test:blocked" || tag=="test:gpu-fallback") ++impl_->diagnostic.cpu_decode_frames;
    ++renders;
    std::vector<float> pixels(std::size_t(scene.width)*scene.height*4,0.f);
    for(int y=0;y<scene.height;++y) for(int x=0;x<scene.width/2;++x) {
        auto* p=pixels.data()+4*(std::size_t(y)*scene.width+x);
        if(tag.rfind("test:",0)==0) {
            p[0]=red?1.f:0.f;p[1]=green?1.f:0.f;p[3]=(red||green)?1.f:0.f;
        } else if(scene.profile("").space==4) {
            p[0]=2.5f;p[1]=-.0625f;p[2]=4.f;p[3]=1.f;
        } else {p[0]=.125f;p[1]=.25f;p[2]=.375f;p[3]=.5f;}
    }
    scene.capture(std::move(pixels));
    return {};
}
Affine compose(const Affine&,const Affine&) {return identity_affine;}
Affine inverse(const Affine&) {return identity_affine;}
Affine transform_matrix(const Effect&) {return identity_affine;}
Affine parent_matrix(const Scene&,const Clip&,Time,const ParameterEvaluator&) {return identity_affine;}
namespace host {
std::optional<double> SampledParameter::sample(double) const {return {};}
}
}
namespace rv {
bool present(const Target&,reamier::VulkanPreview,int,int,const PresentAdmission&){return false;}
bool edit(Settings& s,char field) {
    if(field=='e') s.exposure=1;
    else if(field=='g') s.gamma=2;
    else if(field=='o') s.look="Warm";
    else return false;
    return true;
}
void lock(){}
}

int main() try {
    auto* display=XOpenDisplay(nullptr);
    if(!display) throw std::runtime_error("X11 display unavailable");
    const auto root=DefaultRootWindow(display);
    auto snap=std::make_shared<reamier::host::PreparedProject>();
    snap->scene.width=snap->scene.height=320;
    int owner{};
    void* active=&owner;
    reamier::RendererOptions opts;
    double time=0;
    auto tick=[&](const std::string& token="") {
        std::string reply;
        rv::tick(active,active,snap,time,opts,false,false,{},&reply,false,{},token);
        return reply;
    };
    auto wait=[&](const std::string& token="") {
        for(int j=0;j<70;++j) {
            if(!tick(token).empty()) throw std::runtime_error("A click was delayed into a later frame");
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    };
    rv::toggle();
    wait();
    ::Window viewer=0,parent,returnedRoot,*children=nullptr;
    unsigned count=0;
    if(XQueryTree(display,root,&returnedRoot,&parent,&children,&count)) {
        for(unsigned i=0;i<count;++i) {
            char* name=nullptr;
            if(XFetchName(display,children[i],&name) && name) {
                if(std::string(name).rfind("ReaMier Viewer",0)==0) viewer=children[i];
                XFree(name);
            }
        }
        if(children) XFree(children);
    }
    if(!viewer) throw std::runtime_error("Native Viewer window not painted");
    auto click=[&](int x,int y) {
        // Put both events in one queue batch. The press must not vanish when
        // the final button mask is already zero at the timer tick.
        for(int type:{ButtonPress,ButtonRelease}) {
            XEvent event{};
            event.xbutton.type=type;event.xbutton.display=display;event.xbutton.window=viewer;
            event.xbutton.root=root;event.xbutton.x=x;event.xbutton.y=y;
            event.xbutton.same_screen=True;event.xbutton.button=1;
            XSendEvent(display,viewer,False,type==ButtonPress?ButtonPressMask:ButtonReleaseMask,&event);
        }
        XSync(display,False);
    };
    auto check=[](bool ok,const char* why) {if(!ok) throw std::runtime_error(why);};
    click(330,220);
    check(tick().empty(),"Unarmed Viewer click produced RGB");
    click(330,220);
    check(tick("pick-1").empty(),"Pre-arm click leaked into the request");
    wait("pick-1");
    XWindowAttributes sizes{};
    check(XGetWindowAttributes(display,viewer,&sizes)!=0,"Could not read native Viewer bounds");
    auto capture = [&](::Window id) {
        XWindowAttributes dims{};
        check(XGetWindowAttributes(display,id,&dims)!=0,"Could not read window bounds");
        auto* image=XGetImage(display,id,0,0,dims.width,dims.height,AllPlanes,ZPixmap);
        check(image!=nullptr,"Could not read the native test window pixels");
        std::vector<unsigned long> out;
        out.reserve(std::size_t(dims.width)*dims.height);
        for(int y=0;y<dims.height;++y)for(int x=0;x<dims.width;++x)
            out.push_back(XGetPixel(image,x,y));
        XDestroyImage(image);
        return out;
    };
    check(XQueryTree(display,viewer,&returnedRoot,&parent,&children,&count)!=0 && count==1,
          "Could not isolate the Viewer canvas from the chrome");
    const auto canvas=children[0];XFree(children);
    const int bar=rv::chrome::toolbar_height;
    const auto dark=capture(viewer);
    const auto dark_image=capture(canvas);
    check(dark.at(std::size_t(2)*sizes.width+2)==reamier::appearance::dark.surface_panel,
          "Default native toolbar is not Studio Dark");
    const auto generation=reamier::renders.load();
    auto live=reamier::appearance::dark;
    for(unsigned panel:{0x243036u,0x20381fu}){
        live.surface_panel=panel;
        rv::set_theme(live);
        wait("pick-1");
        check(capture(viewer).at(std::size_t(2)*sizes.width+2)==panel,"Live theme did not repaint the toolbar");
        check(dark_image==capture(canvas) && generation==reamier::renders.load(),
              "Live theme change altered or rendered the canvas");
    }
    rv::set_theme(reamier::appearance::Theme::light);
    wait("pick-1");
    const auto light=capture(viewer);
    check(light.at(std::size_t(2)*sizes.width+2)==reamier::appearance::light.surface_panel,
          "Theme did not update the real toolbar wallpaper");
    check(light.at(std::size_t(sizes.height-bar+1)*sizes.width+2)==reamier::appearance::light.surface_app,
          "Theme did not update the status rail");
    check(dark_image==capture(canvas),"Chrome theme changed native canvas/matte pixels");
    check(generation==reamier::renders.load(),"Chrome theme scheduled a new render");
    XSetInputFocus(display,viewer,RevertToNone,CurrentTime);
    XSync(display,False);
    wait("pick-1");
    check(capture(viewer).at(0)==reamier::appearance::light.state_focus,"Missing focused-window line");
    check(generation==reamier::renders.load(),"Window focus scheduled a new render");
    click(sizes.width/2,2);
    check(tick("pick-1").empty(),"Toolbar click escaped into the armed image sampler");
    click(sizes.width/2,sizes.height-2);
    check(tick("pick-1").empty(),"Status rail click escaped into the armed image sampler");
    click(20,220);
    check(tick("pick-1").empty(),"Sidebar outside source image yielded RGB");
    click(760,220);
    check(tick("pick-1").empty(),"Fully transparent pixel yielded RGB");
    click(330,220);
    check(tick("pick-1")=="@pick srgb 0.25 0.5 0.75","Wrong straight working RGB from native Viewer press");
    // Change only the profile. The outer window and canvas identity must
    // survive while the child origin, extent and input boundary move together.
    for(const int percent:{75,200,100}){
        click(330,220); // Queued in the old viewport, before the scale change.
        rv::set_ui_scale(percent);
        wait("pick-1");
        XWindowAttributes child{};
        const int rail=(bar*percent+50)/100;
        check(XGetWindowAttributes(display,canvas,&child) && child.y==rail && child.x==0 &&
              child.height==sizes.height-2*rail && child.width==sizes.width,
              "UI scale did not reposition and resize the existing native canvas");
        click(330,rail-1);
        check(tick("pick-1").empty(),"Scaled toolbar escaped into the image sampler");
        click(330,rail+2);
        check(tick("pick-1")=="@pick srgb 0.25 0.5 0.75","Scaled canvas missed its first image rows");
    }
    wait();
    wait("pick-2");
    time=2;
    click(330,220);
    check(tick("pick-2").empty(),"Previous frame yielded stale RGB");
    wait("pick-2");
    click(330,220);
    check(tick("pick-2")=="@pick srgb 0.25 0.5 0.75","Could not pick the new frame after redraw");

    XEvent escape{};
    escape.xkey.type=KeyPress;escape.xkey.display=display;escape.xkey.window=viewer;
    escape.xkey.root=root;escape.xkey.same_screen=True;
    escape.xkey.keycode=XKeysymToKeycode(display,XK_Escape);
    XSendEvent(display,viewer,False,KeyPressMask,&escape);
    XSync(display,False);
    check(tick("pick-2")=="@pick cancel" && rv::active(),"Esc did not cancel without closing the Viewer");
    wait();
    // A/B selection must retain its actual state through light -> dark.
    const auto buttons=rv::chrome::layout(sizes.width,bar,100,0);
    check(buttons.count>=2 && buttons.buttons[1].id==1,"Expected wide native A/B toolbar");
    const auto b=buttons.buttons[1];
    click(b.x+b.w/2,b.y+b.h/2);
    wait();
    const auto afterPickCount=reamier::renders.load();
    const auto frozen=capture(canvas);
    const auto underline=std::size_t(b.y+b.h-1)*sizes.width+b.x+1;
    check(capture(viewer).at(underline)==reamier::appearance::light.accent_action,"B was not selected in Light");
    rv::set_theme(reamier::appearance::Theme::dark);
    wait();
    check(capture(viewer).at(underline)==reamier::appearance::dark.accent_action,"Switched palette lost selected B");
    check(frozen==capture(canvas) && afterPickCount==reamier::renders.load(),"Theme modified stored B/Viewer canvas");
    const auto aButton=buttons.buttons[0];
    click(aButton.x+aButton.w/2,aButton.y+aButton.h/2);
    wait();

    const std::array<double,6> chips{2.5,-.0625,4,3,.5,6};
    check(rv::hdr_color_chips(reinterpret_cast<void*>(1),chips)=="viewer","Wrong owner previews colors");
#ifdef REAMIER_VIEWER_OCIO
    namespace OC=OCIO_NAMESPACE;
    const auto path=std::filesystem::temp_directory_path()/("reamier-chip-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count())+".ocio");
    struct Cleanup {std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove(p,e);}} cleanup{path};
    auto config=OC::Config::Create();
    config->setMajorVersion(2);
    auto aces=OC::ColorSpace::Create();
    aces->setName("ACEScg");
    config->addColorSpace(aces);
    config->setRole(OC::ROLE_DEFAULT,"ACEScg");
    config->setRole(OC::ROLE_SCENE_LINEAR,"ACEScg");
    auto out=OC::ColorSpace::Create();
    out->setName("DisplayRGB");
    auto view=OC::MatrixTransform::Create();
    const double viewScale[]{.125,.25,.125,1};
    double matrix[16]{},offset[4]{};
    OC::MatrixTransform::Scale(matrix,offset,viewScale);
    view->setMatrix(matrix);
    out->setTransform(view,OC::COLORSPACE_DIR_FROM_REFERENCE);
    config->addColorSpace(out);
    config->addDisplayView("Fixture","Soft","DisplayRGB","");
    auto warm=OC::Look::Create();
    warm->setName("Warm"); warm->setProcessSpace("ACEScg");
    auto grade=OC::MatrixTransform::Create();
    const double lookScale[]{.5,.5,.5,1};
    const double lookOffset[]{.03125,.125,0,0};
    OC::MatrixTransform::Scale(matrix,offset,lookScale);
    grade->setMatrix(matrix);grade->setOffset(lookOffset);warm->setTransform(grade);
    config->addLook(warm);
    config->validate();
    {std::ofstream f(path);config->serialize(f);}
    auto previous=snap;
    snap=std::make_shared<reamier::host::PreparedProject>(*previous);
    snap->scene.working[""]={4,4};
    snap->scene.ocio_config=path.string();
    snap->scene.ocio_display="Fixture";
    snap->scene.ocio_view="Soft";
    tick();
    check(rv::hdr_color_chips(&owner,chips)=="pending","Old space/config after snapshot change");
    wait();
    auto key=[&](KeySym symbol) {
        XEvent event=escape;
        event.xkey.keycode=XKeysymToKeycode(display,symbol);
        XSendEvent(display,viewer,False,KeyPressMask,&event);
        XSync(display,False);
        tick();
        wait();
    };
    for(auto symbol:{XK_e,XK_g,XK_o}) key(symbol);
    const auto response=rv::hdr_color_chips(&owner,chips);
    std::string mode,space,originalChip,currentChip;
    float ev=0,gamma=0;
    std::istringstream answer(response);
    if(!(answer>>mode>>space>>originalChip>>currentChip>>ev>>gamma)) throw std::runtime_error("Malformed HDR response: "+response);
    check(mode=="ocio" && space=="ACEScg" && ev==1 && gamma==2 &&
        response.find("Fixture / Soft / Warm")!=std::string::npos,"View metadata differs after a change");
    auto expectedBest=[&](int i) {
        unsigned packed=0;
        for(int j=0;j<3;++j) {
            auto exact=(chips[i+j]*2*lookScale[j]+lookOffset[j])*viewScale[j];
            packed=(packed<<8)|unsigned(255*std::sqrt(std::clamp(exact,0.,1.))+.5);
        }
        return packed;
    };
    const auto aHex=std::stoul(originalChip,nullptr,16);
    check(aHex==expectedBest(0) && std::stoul(currentChip,nullptr,16)==expectedBest(3),
          "HDR/negative view, EV, Look, gamma and final display-code oracle differ");
    auto* pixel=XGetImage(display,canvas,330,180,1,1,AllPlanes,ZPixmap);
    if(!pixel) throw std::runtime_error("X11 could not read Viewer color");
    const auto shown=XGetPixel(pixel,0,0)&0xffffff;
    XDestroyImage(pixel);
    check(shown==aHex,"Scope chip disagrees with the actual native Viewer pixel");
    key(XK_c);
    check(rv::hdr_color_chips(&owner,chips)=="rgb","Channel mode was not rejected");
    for(int j=0;j<4;++j) key(XK_c);
    auto valid=snap;
    snap=std::make_shared<reamier::host::PreparedProject>(*valid);
    snap->scene.ocio_config=path.string()+"-missing";
    tick();
    check(rv::hdr_color_chips(&owner,chips)=="pending","Old config leaked before redraw");
    wait();
    check(rv::hdr_color_chips(&owner,chips)=="error","Missing OCIO config showed fallback as a precise chip");
    std::cout<<"Real OCIO HDR fixed color chips match Viewer pixels; EV, gamma, Look, wrong owner and same-owner invalidation passed\n";
#endif
    // Same CPU renderer across both owners: lifetime count from A must not
    // appear at the empty cursor of B; after B seeks, the fresh read must log.
    using namespace reamier::host::command_log;
    int cursor=0;
    auto journalDelta=[&]() {
        std::istringstream rows(journal.read(cursor));
        std::string line;
        int cpu=0,gpu=0;
        while(std::getline(rows,line)) {
            cursor=std::stoi(line);
            if(line.find("\tMLT source frame")!=std::string::npos) ++cpu;
            if(line.find("\tGPU decode work observed")!=std::string::npos) ++gpu;
        }
        return std::pair{cpu,gpu};
    };
    auto changeSource=[&](void* id,const char* tag,double pos) {
        active=id;
        auto next=std::make_shared<reamier::host::PreparedProject>();
        next->scene.width=next->scene.height=320;
        next->scene.viewed_source=tag;
        snap=next;time=pos;
    };
    auto probePixel=[&]() {
        const auto data=capture(canvas);
        return data.at(std::size_t(180)*sizes.width+330)&0xffffff;
    };
    opts.backend=reamier::RenderBackend::cpu;
    int redOwner{},greenOwner{},blockedOwner{},gapOwner{},fallbackOwner{};
    journalDelta();
    changeSource(&redOwner,"test:red",0);wait();
    check(journalDelta()==std::pair{1,0} && probePixel()==0xff0000,
          "A red pixel must be accompanied by one actual CPU read");
    changeSource(&greenOwner,"test:green",0);wait();
    check(journalDelta()==std::pair{0,0} && probePixel()==0,
          "A previous tab's lifetime counter was reported at B's gap");
    time=1.125;wait();
    check(journalDelta()==std::pair{1,0} && probePixel()==0x00ff00,
          "B green pixel did not get its own CPU decode report");
    wait();
    check(journalDelta()==std::pair{0,0} && probePixel()==0x00ff00,"Cached/repeated paint emitted a read");
    changeSource(&blockedOwner,"test:blocked",0);tick();
    for(int k=0;k<300 && !reamier::blocked;++k)std::this_thread::sleep_for(std::chrono::milliseconds(2));
    const bool pending=reamier::blocked;
    if(pending){changeSource(&gapOwner,"test:gap",0);tick();}
    reamier::releaseBlocked=true;
    check(pending,"Stale fixture never started work");
    wait();
    check(journalDelta()==std::pair{0,0} && probePixel()==0,
          "Superseded pending render or its lifetime count leaked into latest gap");
    opts.backend=reamier::RenderBackend::automatic;
    changeSource(&fallbackOwner,"test:gpu-fallback",0);wait();
    check(journalDelta()==std::pair{1,1},"Failed direct surface plus accepted CPU fallback did not trace both counters once");
    wait();
    check(journalDelta()==std::pair{0,0},"Repeated fallback duplicated the summary");
    std::cout<<"Viewer native X11: red read, another tab gap no trace, green read, repeat, stale and direct fallback passed\n";
    rv::shutdown();
    XCloseDisplay(display);
    std::cout<<"Native X11 Viewer Dark/Light chrome, unchanged canvas/render count, focus, A/B, press/release, picker and Escape passed\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
