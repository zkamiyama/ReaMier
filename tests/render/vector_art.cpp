// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "vector_art.hpp"
#include <cassert>
using namespace reamier;
using namespace reamier::detail::art;

int main() {
    Effect box,zoom,ellipse,clone,gain,text;
    box.service="reamier.shape_fill";
    box.parameters={{"width",.0625},{"height",.125}};
    const int points[8]={-1,-1,1,-1,1,1,-1,1};
    for(int i=0;i<24;++i)
        box.parameters["vertex_"+std::to_string(i)]=i%6<2?points[i/6*2+i%6]:0;
    zoom.service="reamier.transform";
    zoom.parameters={{"scale_x",8},{"scale_y",4},{"translate_x",.25}};
    auto check=[](){};
    auto plan=prepare({box,zoom},64,64,check);
    assert(plan.used==2);
    std::vector<RGBA> pixels(4096);
    paint(plan,64,0,64,pixels.data(),check);
    // A magnified edge must remain a single partially covered pixel wide.
    auto alpha=[&](int x,int y){return pixels[y*64+x].w;};
    assert(alpha(15,25)==0 && alpha(16,25)==.75f && alpha(17,25)==1);
    assert(alpha(47,25)==1 && alpha(48,25)==.25f && alpha(49,25)==0);
    std::vector<RGBA> tile(8*64);
    paint(plan,64,20,8,tile.data(),check);
    for(int i=0;i<512;++i) assert(tile[i].w==pixels[1280+i].w);
    ellipse.service="reamier.ellipse";
    ellipse.parameters={{"radius_x",.25},{"radius_y",.25},{"style",0},{"width_px",2}};
    gain.service="reamier.opacity";
    gain.parameters={{"value",.5}};
    paint(prepare({ellipse,gain,box},64,64,check),64,0,64,pixels.data(),check);
    assert(alpha(32,32)==1 && alpha(32,24)==0 && alpha(32,16)>.47f && alpha(32,16)<=.5f);
    clone.service="reamier.cloner";
    clone.parameters={{"mode",0},{"count",3},{"offset_x",.25},{"offset_y",0},{"scale",1}};
    paint(prepare({box,clone},64,64,check),64,0,64,pixels.data(),check);
    assert(alpha(16,31)==1 && alpha(32,31)==1 && alpha(48,31)==1 && !alpha(24,31));
    clone.parameters["count"]=2147483647;
    assert(prepare({box,clone},64,64,check).used==1);
    text.service="reamier.readout";
    assert(!prepare({text,zoom},64,64,check).used);
    assert(prepare({box,text,zoom},64,64,check).used==1);
    bool cancelled=false;
    try {paint(plan,64,0,64,pixels.data(),[]{throw 1;});}
    catch(int){cancelled=true;}
    assert(cancelled);
}
