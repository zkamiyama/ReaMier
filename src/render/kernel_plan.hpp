// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fusion.hpp"
#include "cloner.hpp"
#include "kernel_layout.hpp"
#include "render_parameters.hpp"
#include "ramp_options.hpp"
#include "reamier/point_registry.hpp"
#include "spatial_footprint.hpp"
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
    // Affine record: inverse linear part, translation, parent offset.
    // Any fused gains follow this prefix in evaluation order.
    k.values={float(m[0]),float(m[1]),float(m[3]),float(m[4]),
              float(tx),float(ty),float(m[2]),float(m[5])};
    k.parameter_span[1]=int(k.values.size());
    return true;
}

inline void set_gaussian_weights(Constants& k,int radius,double sigma) {
    // Normalized taps follow the three public controls in the same record.
    std::vector<double> weights(static_cast<std::size_t>(radius)+1);
    weights[0]=1.;
    double total=1.;
    for(int i=1;i<=radius;++i){
        weights[i]=std::exp(-double(i*i)/(2.*sigma*sigma));
        total+=2.*weights[i];
    }
    for(int i=0;i<=radius;++i) k.values.push_back(float(weights[i]/total));
}

inline void spatial_clock(Constants& k,double seconds,double fps) {
    if(k.operation!=spatial_dispatch) return;
    k.source_size[0]=int(std::clamp(std::round(seconds*1000.),-2147483647.,2147483647.));
    k.source_size[1]=int(std::clamp(std::round(fps*1000.),1.,1000000.));
}
inline int selected_track(const Constants& k,int index) {
    auto slot=package_input_slot(k.operation==spatial_dispatch,index,k.values.size());
    return slot ? int(k.scalar(*slot)) : 0;
}
inline int map_track(const Constants& k) {
    return selected_track(k,package_input(k.depth_code));
}
inline int gradient_track(const Constants& k) {
    return selected_track(k,package_gradient(k.depth_code));
}
// Binding 2 carries the separate gradient. Move the six controls into
// push constants, just as temporal passes do for three image inputs.
inline void bind_gradient(Constants& k) {
    k.operation=7;
    k.bounds[3]=-k.depth_code;
    k.color[0]=k.scalar(0);
    k.color[1]=k.scalar(1);
    k.color[2]=k.scalar(3);
    k.color[3]=k.scalar(4);
    k.inverse_scale[0]=k.scalar(5);
    k.inverse_scale[1]=k.scalar(2);
}
// Maps read raw sources only. A reference cannot recurse into another effect stack.
inline const Clip* map_clip(const Scene& scene,int track,Time at) {
    if(track<=0 || std::size_t(track)>scene.tracks.size()) return nullptr;
    for(const auto& c:scene.tracks[track-1].clips)
        if(c.enabled && c.range.contains(at) && (c.kind==LayerKind::media || c.kind==LayerKind::solid)) return &c;
    return nullptr;
}
inline Constants standalone_point(const Effect& fx, const PointEffect& spec) {
    Constants k{};
    k.operation=point_operation(int(spec.id),spec.count);
    k.depth_code=int(spec.id);
    k.stage_id=fx.id;
    if(!k.operation) throw RenderError(RenderErrorCode::unsupported_effect,"Invalid point effect manifest");
    std::set<std::string> names;
    bool neutral=spec.neutral;
    const bool cloner=spec.id==PointId::cloner;
    k.values.reserve(spec.count+(cloner?2:0));
    int highCount=0,highColumns=0;
    for(int i=0;i<spec.count;++i) {
        const auto& def=spec.parameters[i];
        auto value=parameter(fx,def.key,def.initial,def.low,def.high);
        if(def.discrete) value=std::floor(value+0.5);
        neutral=neutral && value==def.initial;
        if(cloner && (i==1 || i==4)) {
            // Count and Columns each remain one logical parameter. Split
            // before converting either exact double to the shader stream.
            const auto n=int(value);
            (i==1 ? highCount : highColumns)=clone_high(n);
            value=clone_low(n);
        }
        k.values.push_back(float(value));
        names.emplace(def.key);
    }
    if(cloner) {
        k.values.push_back(float(highCount));
        k.values.push_back(float(highColumns));
    }
    if(spec.id==PointId::gradient_ramp) {
        // Process-local Gradient Ramp options v1: Coverage bit 0, Edges bits
        // 1–2, in its pre-existing word 10. Serialized keys remain separate.
        // Do not move the legacy or tagged Color Ramp payload at word 11.
        if(k.values.size()!=12 || std::string_view(spec.parameters[10].key)!="coverage" ||
           std::string_view(spec.parameters[11].key)!="edge_mode")
            throw RenderError(RenderErrorCode::unsupported_effect,"Invalid Gradient Ramp option layout");
        k.values[10]=float(gradient_ramp_options(int(k.values[10]),int(k.values[11])));
        k.values.pop_back();
    }
    const auto format=payload(spec.id);
    if((format==Payload::warp || format==Payload::colors) && fx.parameters.count("grid_width")) {
        const int channels=format==Payload::warp ? 2 : 3;
        int words=channels;
        for(auto key:{"grid_width","grid_height"}) {
            double size=parameter(fx,key,0,2,64);
            if(size!=std::floor(size)) throw RenderError(RenderErrorCode::unsupported_effect,"Fractional mesh size");
            words*=int(size);
            k.values.push_back(float(size));
            names.insert(key);
        }
        for(int i=0;i<words;++i) {
            auto key="grid_"+std::to_string(i);
            k.values.push_back(float(parameter(fx,key.c_str(),-2,channels==2?-1:0,1)));
            names.insert(key);
        }
    }
    if((format==Payload::map || format==Payload::ramp) && fx.parameters.count("ramp_mode")) {
        const auto mode=fx.parameters.at("ramp_mode");
        if(mode!=0 && mode!=1)
            throw RenderError(RenderErrorCode::unsupported_effect,"Invalid ramp interpolation color space");
        names.insert("ramp_mode");
        k.values.push_back(mode==0 ? -1.f : -2.f);
        const auto count=k.values.size();
        k.values.push_back(0);
        float previous=-1;
        int n=0;
        for(;n<64;++n) {
            const auto prefix="ramp_"+std::to_string(n)+"_";
            if(!fx.parameters.count(prefix+"x")) break;
            const char* fields[]={"x","r","g","b","basis","u","v"};
            for(int j=0;j<7;++j) {
                const auto key=prefix+fields[j];
                if(!fx.parameters.count(key))
                    throw RenderError(RenderErrorCode::unsupported_effect,"Incomplete ramp point");
                const double value=parameter(fx,key.c_str(),0,0,j==4?2:1);
                const auto f=float(value);
                if((j==0 && (n==0 ? f!=0 : f<=previous)) || (j==4 && value!=std::floor(value)) ||
                   (j==6 && f<k.values.back()))
                    throw RenderError(RenderErrorCode::unsupported_effect,"Invalid ramp point, order, or interpolation");
                if(j==0) previous=f;
                names.insert(key);
                k.values.push_back(f);
            }
        }
        if(n<2 || previous!=1)
            throw RenderError(RenderErrorCode::unsupported_effect,"Ramp endpoints must be 0 and 1");
        k.values[count]=float(n);
    } else if(format==Payload::curve && fx.parameters.count("tone_mode")) {
        if(fx.parameters.at("tone_mode")!=1)
            throw RenderError(RenderErrorCode::unsupported_effect,"Invalid tone curve mode");
        names.insert("tone_mode");
        const int channels=fx.parameters.count("tone_4_0_x") ? 5 : 4;
        const auto tag=k.values.size();
        k.values.push_back(channels==5 ? -2.f : -1.f); // 4-channel packets retain the prior Mix path.
        const auto offsets=k.values.size();
        k.values.resize(offsets+channels);
        bool linearIdentity=true;
        for(int c=0;c<channels;++c) {
            k.values[offsets+c]=float(k.values.size());
            const auto start=k.values.size();
            k.values.push_back(0.f);
            float previous=-1;
            int n=0;
            for(;n<64;++n) {
                const auto prefix="tone_"+std::to_string(c)+"_"+std::to_string(n)+"_";
                const auto x=prefix+"x",y=prefix+"y";
                if(!fx.parameters.count(x)) break;
                if(!fx.parameters.count(y))
                    throw RenderError(RenderErrorCode::unsupported_effect,"Missing tone curve ordinate");
                const float px=float(parameter(fx,x.c_str(),0,0,1));
                if(n==0 ? px!=0 : px<=previous)
                    throw RenderError(RenderErrorCode::unsupported_effect,"Invalid tone curve order");
                previous=px;
                const float py=float(parameter(fx,y.c_str(),0,0,1));
                linearIdentity=linearIdentity && px==py;
                k.values.push_back(px);
                k.values.push_back(py);
                names.insert(x);
                names.insert(y);
            }
            if(n<2 || previous!=1)
                throw RenderError(RenderErrorCode::unsupported_effect,"Tone curve requires fixed input endpoints");
            k.values[start]=float(n);
        }
        if(channels==5 && linearIdentity) k.values[tag]=-3.f; // Exact identity, including transparent black.
    } else if(format==Payload::profile || format==Payload::palette || format==Payload::curve ||
       format==Payload::map || format==Payload::ramp) {
        float previous=-1;
        for(std::size_t i=0;;++i) {
            const auto prefix="stop_"+std::to_string(i)+"_";
            if(!fx.parameters.count(prefix+"x")) break;
            const char* fields[]={"x","r","g","b","size","opacity"};
            for(int n=0;n<stop_stride(spec.id)-2;++n) {
                const auto key=prefix+fields[n];
                k.values.push_back(float(parameter(fx,key.c_str(),-1,0,1)));
                names.insert(key);
            }
            const float x=k.values[k.values.size()-(stop_stride(spec.id)-2)];
            const auto out=prefix+"outgoing",in=prefix+"incoming";
            const auto automatic=prefix+"auto";
            double u=parameter(fx,out.c_str(),1./3,0,1);
            double v=parameter(fx,in.c_str(),2./3,0,1);
            if(fx.parameters.count(automatic)) {
                if(format!=Payload::curve || fx.parameters.at(automatic)!=1 || fx.parameters.count(out) ||
                   fx.parameters.count(in) || x==1.f)
                    throw RenderError(RenderErrorCode::unsupported_effect,"Invalid Auto curve segment");
                names.insert(automatic);
                u=v=-1; // Auto tag in the already validated handle slots; no layout change.
            }
            if(u>v) throw RenderError(RenderErrorCode::unsupported_effect,"Invalid Bezier handles");
            names.insert(out);
            names.insert(in);
            k.values.push_back(float(u));
            k.values.push_back(float(v));
            if(i==0 ? x!=0 : x<=previous)
                throw RenderError(RenderErrorCode::unsupported_effect,"Invalid stop order");
            previous=x;
        }
        if(previous>=0 && previous!=1)
            throw RenderError(RenderErrorCode::unsupported_effect,"Missing final stop");
    }
    if(fx.caption) {
        const auto& mask=*fx.caption;
        if(format!=Payload::caption || mask.width<1 || mask.width>1024 || mask.height<1 ||
           mask.height>128 || mask.alpha.size()!=std::size_t(mask.width*mask.height))
            throw RenderError(RenderErrorCode::unsupported_effect,"Invalid text mask");
        k.values.push_back(float(mask.width));
        k.values.push_back(float(mask.height));
        // Three 8-bit samples per exactly representable FP32 integer.
        for(std::size_t j=0;j<mask.alpha.size();j+=3) {
            unsigned word=0;
            for(unsigned n=0;n<3 && j+n<mask.alpha.size();++n) word|=unsigned(mask.alpha[j+n])<<(8*n);
            k.values.push_back(float(word));
        }
    }
    if(format==Payload::path) {
        std::vector<std::array<double,6>> path;
        while(path.size()<64 && fx.parameters.count("vertex_"+std::to_string(6*path.size()))) {
            std::array<double,6> v{};
            for(int j=0;j<6;++j) {
                auto key="vertex_"+std::to_string(6*path.size()+j);
                v[j]=parameter(fx,key.c_str(),-17,-16,16);
                names.insert(key);
            }
            path.push_back(v);
        }
        if(!path.empty() && !path_count(path.size()))
            throw RenderError(RenderErrorCode::unsupported_effect,"Invalid closed path");
        // Flatten once per parameter evaluation, outside the per-pixel loop.
        for(std::size_t n=0;n<path.size();++n) {
            const auto& a=path[n];
            const auto& b=path[(n+1)%path.size()];
            int steps=(a[4] || a[5] || b[2] || b[3])?16:1;
            for(int j=0;j<steps;++j) {
                double t=double(j)/steps,u=1-t;
                for(int c=0;c<2;++c)
                    k.values.push_back(float(u*u*u*a[c]+3*u*u*t*(a[c]+a[c+4])+
                                             3*u*t*t*(b[c]+b[c+2])+t*t*t*b[c]));
            }
        }
    }
    if(format==Payload::ghosts) {
        const char* fields[]={"axis","radius","gain","r","g","b"};
        const double upper[]={8,4,8,1,1,1};
        for(std::size_t i=0;ghost_count(i+1);++i) {
            const auto prefix="ghost_"+std::to_string(i)+"_";
            if(!fx.parameters.count(prefix+"axis")) break;
            for(int n=0;n<6;++n) {
                auto key=prefix+fields[n];
                k.values.push_back(float(parameter(fx,key.c_str(),-9,n==0?-8:0,upper[n])));
                names.insert(key);
            }
        }
    }
    if(weighted_time(time_mode(spec.id))) {
        for(int i=0;i<256;++i) {
            const auto key="weight_"+std::to_string(i);
            if(!fx.parameters.count(key)) break;
            k.values.push_back(float(parameter(fx,key.c_str(),0,0,1)));
            names.insert(key);
        }
    }
    if(format==Payload::audio) {
        // Dense optional band tail. Unknown or sparse keys still fail validation.
        for(std::size_t i=8;;++i) {
            const auto key="band_"+std::to_string(i);
            if(!fx.parameters.count(key)) break;
            k.values.push_back(float(parameter(fx,key.c_str(),0,-1,1)));
            names.insert(key);
        }
    }
    check_parameters(fx,names);
    if(package_ordered_pair(int(spec.id))>0 && !(k.values[1]>k.values[0]))
        throw RenderError(RenderErrorCode::unsupported_effect,"Levels Input White must exceed Input Black");
    if(package_passes(int(spec.id))==2)
        set_gaussian_weights(k,int(k.values[0]),double(k.values[1]));
    if(k.values.size()>INT32_MAX) throw RenderError(RenderErrorCode::unsupported_effect,"Effect payload exceeds address space");
    k.parameter_span[1]=int(k.values.size());
    if(neutral) k.operation=0;
    return k;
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
        plan.values.push_back(amount);
        plan.parameter_span[1]=int(plan.values.size());
        ++slots;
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
        } else if(const auto* spec=point_effect(fx.service)) {
            if(temporal_effect(spec->id)) { flush(); external(fx); continue; }
            if(auto next=standalone_point(fx,*spec); next.operation) {
                flush();
                const int count=blur_pass_count(spec->id);
                for(int i=0;i<count;++i){
                    const auto axis=blur_pass_axis(spec->id,i);
                    if(!blur_pass_needed(axis,int(next.scalar(0)))) continue;
                    next.bounds[2]=int(axis);
                    emit(next);
                }
            }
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
