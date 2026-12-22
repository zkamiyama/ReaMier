// SPDX-License-Identifier: GPL-3.0-or-later
// Real native X11 window and Viewer input/presentation loop with a deliberately
// tiny deterministic premultiplied image. This isolates picking from codecs/MLT.
#include "viewer.hpp"
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace reamier {
class Renderer::Impl {};
Renderer::Renderer(RendererOptions,std::string) {}
Renderer::~Renderer()=default;
bool Renderer::present(const Scene&,Time,const PreviewSink&){return false;}
Frame Renderer::render(const Scene& scene,Time) {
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
    rv::shutdown();
    XCloseDisplay(display);
    std::cout<<"Native X11 Viewer press/release, stale, transparent, outside, straight RGB and Escape passed\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
