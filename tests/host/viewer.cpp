// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include "viewer_math.hpp"
#include <cmath>
#include <stdexcept>
static void expect(bool b){if(!b) throw std::runtime_error("Viewer contract failed");}
int main(){
    for(int i=0;i<16;i++) expect(rm_workspace::panel_mode(i&1,i&2,i&4,i&8)==((i&3)!=2?0:(i==10?2:1)));
    expect(rm_workspace::dock_rank(2,3,3)>rm_workspace::dock_rank(0,1,3));
    expect(rm_workspace::dock_rank(2,1,3)<rm_workspace::dock_rank(0,2,3));
    for(int mask=0;mask<16;++mask)
        expect(rv::direct(mask&1,mask&2,mask&4,mask&8)==(mask==7));
    expect(rv::side(2,49,50)==0 && rv::side(2,50,50)==1 && rv::side(3,99,50)==2);
    expect(!rv::inside(5,5,5) && !rv::inside(0,4,-1));
    rv::Pixel a{2,-1,.25f,.5f}, b{1,1,.125f,.25f};
    expect(rv::sample_rgb(a).value()[0]==4 && rv::sample_rgb(a).value()[1]==-2);
    expect(!rv::sample_rgb({1,1,1,0}) && !rv::sample_rgb({INFINITY,1,1,1}));
    auto delta=rv::select(2,a,b);
    expect(delta[0]==1 && delta[1]==2 && delta[3]==.25f);
    expect(rv::channel(a,4)[0]==.5f && rv::channel(a,1)[2]==2);
    expect(rv::grade(.25f,2)==.5f && rv::grade(-1,1)==0);
    rv::View view{200,100,100,100,1,0,0,0};
    expect(view.source(49,0).first==-1 && view.source(50,0).first==0);
    view.overscan=.5;
    auto uv=view.normalized(100,50);
    auto screen=view.screen(uv.first,uv.second);
    expect(screen.first==100 && screen.second==50);
    expect(!rv::guide_edit(true,true,false,false));
    auto mapped=rv::map_handle({0,-1,10,1,0,-10},.75,.5,200,100);
    expect(std::abs(mapped.first-.55)<1e-8 && std::abs(mapped.second-.9)<1e-8);
    rv::Guide handles;
    handles.points={{10,10},{18,10},{18,10}};
    expect(handles.hit(17,10)==1 && handles.hit(10,10)==0 && handles.hit(40,10)==-1);
    int painted=0;
    handles.paint(16,16,[&](int,int,int,int){++painted;});
    expect(painted==1);
    // At half scale, output pixel center 100.5 maps one source pixel right of center.
    expect(view.source(100,50).first==51 && view.source(50,0).first<0);
}
