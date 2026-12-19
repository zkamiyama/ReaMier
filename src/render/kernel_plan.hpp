// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fusion.hpp"
#include "kernel_layout.hpp"
#include "render_parameters.hpp"
#include <algorithm>
#include <utility>

namespace reamier::detail {
inline Constants canvas(int width,int height,int depth=4) {
    Constants k{};
    k.canvas[0]=float(width); k.canvas[1]=float(height);
    k.formats[0]=k.formats[1]=k.formats[2]=4;
    k.formats[3]=depth;
    k.amount=1;
    return k;
}

// Solid colors are authored as opaque sRGB bytes. Convert during the fill.
inline Constants solid_kernel(int w,int h,unsigned rgb,bool managed,Working work) {
    auto k=canvas(w,h,managed?work.depth:4);
    k.operation=managed?14:9;
    k.managed=managed;
    k.in_space=1;
    k.out_space=work.space;
    k.depth_code=work.depth;
    k.color[0]=float((rgb>>16)&255)/255;
    k.color[1]=float((rgb>>8)&255)/255;
    k.color[2]=float(rgb&255)/255;
    k.color[3]=1;
    return k;
}

// Compute the hard half-pixel edges once in double precision on both paths.
inline Constants fit_kernel(int width,int height,int w,int h,FitMode mode,
                            int x,int y,int cols,int rows,bool hdr) {
    auto k=canvas(cols,rows);
    k.operation=hdr?10:0;
    double sx=double(width)/w,sy=double(height)/h;
    if(mode==FitMode::contain) sx=sy=std::min(sx,sy);
    else if(mode==FitMode::cover) sx=sy=std::max(sx,sy);
    else if(mode==FitMode::original) sx=sy=1;
    auto cover=[&](int axis,int size,int count,double scale,int start) {
        k.translation[axis]=float(start);
        k.parent_offset[axis]=float(size);
        k.source_size[axis]=count;
        k.inverse_scale[axis]=float(1/scale);
        k.bounds[axis]=k.bounds[axis+2]=size;
        for(int i=0;i<size;++i) {
            double at=(i+.5-size*.5)/scale+count*.5-.5;
            if(at>=-.5 && at<count-.5) {
                k.bounds[axis]=std::min(k.bounds[axis],i);
                k.bounds[axis+2]=i+1;
            }
        }
    };
    cover(0,width,w,sx,x); cover(1,height,h,sy,y);
    return k;
}

inline bool set_transform(Constants& k,const Effect& fx) {
    check_parameters(fx,{"translate_x","translate_y","scale_x","scale_y","rotation_degrees"});
    auto tx=parameter(fx,"translate_x",0,-16384,16384);
    auto ty=parameter(fx,"translate_y",0,-16384,16384);
    auto sx=parameter(fx,"scale_x",1,.01,16);
    auto sy=parameter(fx,"scale_y",1,.01,16);
    auto angle=parameter(fx,"rotation_degrees",0,-3600,3600)*3.14159265358979323846/180;
    const bool parent=fx.service=="reamier.parent";
    if(!parent && !tx && !ty && sx==1 && sy==1 && !angle) return false;
    double c=std::cos(angle),s=std::sin(angle);
    const auto m=parent?fx.affine:Affine{c/sx,s/sx,0,-s/sy,c/sy,0};
    k.operation=3;
    k.translation[0]=float(tx); k.translation[1]=float(ty);
    k.inverse_transform[0]=float(m[0]); k.inverse_transform[1]=float(m[1]);
    k.inverse_transform[2]=float(m[3]); k.inverse_transform[3]=float(m[4]);
    k.parent_offset[0]=float(m[2]); k.parent_offset[1]=float(m[5]);
    return true;
}

// Scope is one evaluated graph prefix at one time, ROI and working format.
// Sampling starts a new pass. External consumers must see a complete prefix.
// The optional final Over reads a separate, immutable background.
template<class Emit,class External>
void plan_effects(const std::vector<Effect>& effects,double opacity,bool composite,
                  Emit emit,External external) {
    Constants plan{};
    unsigned slots=0;
    auto flush=[&] {
        if(plan.operation) emit(plan);
        plan={}; slots=0;
    };
    auto append=[&](unsigned op,float amount) {
        if(!kernel_append(slots,op)) flush();
        if(!plan.operation) plan.operation=chain_source;
        plan.operation=int(kernel_code(plan.operation,slots,op));
        plan.color[slots++]=amount;
    };
    for(const auto& fx:effects) {
        if(!fx.enabled) continue;
        if(fx.service=="reamier.opacity") {
            check_parameters(fx,{"value"});
            auto value=parameter(fx,"value",1,0,1);
            if(value!=1) append(1,float(value));
        } else if(fx.service=="reamier.brightness") {
            check_parameters(fx,{"gain"});
            append(2,float(parameter(fx,"gain",1,0,4)));
        } else if(fx.service=="reamier.transform" || fx.service=="reamier.parent") {
            Constants next{};
            if(set_transform(next,fx)) { flush(); plan=next; }
        } else {
            flush();
            external(fx);
        }
    }
    validate_opacity(opacity);
    if(opacity!=1) append(1,float(opacity));
    if(composite) plan.operation=plan.operation ? int(plan.operation | terminal_over) : 6;
    flush();
}
}
