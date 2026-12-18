// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "runtime.hpp"
#include "viewer_math.hpp"
namespace rv {
struct Settings {
    std::string path,display,view,look;
    float exposure=0,gamma=1;
    int channel=0,mode=0;
    double wipe=.5,zoom=1,overscan=0,panX=0,panY=0;
    bool roi=false,inspect=false,raw=false;
    int x0=0,y0=0,x1=0,y1=0;
};
struct Window {
    void* platform=nullptr;
    uintptr_t handle=0,canvas=0;
    int w=0,h=0,mx=0,my=0,buttons=0;
    bool close=false,dirty=true;
    std::string keys;
    void open();
    void poll();
    void paint(const std::vector<unsigned>&,const std::string&,const std::string&);
    ~Window();
};
struct Target {void* platform; uintptr_t canvas; int w,h;};
bool present(const Target&,reamier::VulkanPreview,int,int);
void toggle();
bool active();
void shutdown();
void tick(void* root,void* project,std::shared_ptr<const reamier::host::PreparedProject>,double,
          reamier::RendererOptions,bool locked,bool hidden);
}
namespace rv {
bool edit(Settings&,char);
void lock();
}
