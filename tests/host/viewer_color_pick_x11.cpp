// SPDX-License-Identifier: GPL-3.0-or-later
// Real native X11 window and Viewer input/presentation loop with a deliberately
// tiny deterministic premultiplied image. This isolates picking from codecs/MLT.
#include "viewer.hpp"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <atomic>
#include <X11/keysym.h>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace reamier {
std::atomic<unsigned> renders{};
class Renderer::Impl {};
Renderer::Renderer(RendererOptions,std::string) {}
Renderer::~Renderer()=default;
bool Renderer::present(const Scene&,Time,const PreviewSink&){return false;}
Frame Renderer::render(const Scene& scene,Time) {
    ++renders;
    std::vector<float> pixels(std::size_t(scene.width)*scene.height*4,0.f);
    for(int y=0;y<scene.height;++y) for(int x=0;x<scene.width/2;++x) {
        auto* p=pixels.data()+4*(std::size_t(y)*scene.width+x);
        p[0]=.125f;p[1]=.25f;p[2]=.375f;p[3]=.5f;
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
bool present(const Target&,reamier::VulkanPreview,int,int){return false;}
bool edit(Settings&,char){return false;}
void lock(){}
}

int main() try {
    auto* display=XOpenDisplay(nullptr);
    if(!display) throw std::runtime_error("X11 display unavailable");
    const auto root=DefaultRootWindow(display);
    auto snap=std::make_shared<reamier::host::PreparedProject>();
    snap->scene.width=snap->scene.height=320;
    int owner{};
    double time=0;
    auto tick=[&](const std::string& token="") {
        std::string reply;
        rv::tick(&owner,&owner,snap,time,{},false,false,{},&reply,false,{},token);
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
    rv::shutdown();
    XCloseDisplay(display);
    std::cout<<"Native X11 Viewer Dark/Light chrome, unchanged canvas/render count, focus, A/B, press/release, picker and Escape passed\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
