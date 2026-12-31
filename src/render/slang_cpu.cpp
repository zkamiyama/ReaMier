// SPDX-License-Identifier: GPL-3.0-or-later
#include "cpu_rows.hpp"
#include "cloner.hpp"
#include <cstdint>
#include <cstring>
#include <stdexcept>
#define SLANG_PRELUDE_NAMESPACE rm_host
#include "host.cpp"
#define RM_CHECK_CPU_ABI
#include "slang_cpu.hpp"
#include "fusion.hpp"
#include "reamier/point_registry.hpp"
#include "spatial_footprint.hpp"
#include "kernel_plan.hpp"

namespace reamier::detail {
template<class T>
static StructuredBuffer<T> input(const std::vector<T>* values) {
    // Slang's generated read-only buffer ABI stores T* even for Load().
    return values ? StructuredBuffer<T>{const_cast<T*>(values->data()),values->size()}
                  : StructuredBuffer<T>{};
}

void cpu_dispatch(const Constants& k,Pixels& out,const Pixels& a,const Pixels* b,
                  const Pixels* mask,const std::vector<std::uint8_t>* src,
                  std::vector<std::uint8_t>* dst,const std::vector<float>* baked,
                  const std::vector<DirtyRows>* dirty,const Scene* scene) {
    const auto w=unsigned(k.canvas[0]),h=unsigned(k.canvas[1]);
    const auto n=std::size_t(w)*h, m=std::size_t(k.source_size[0])*k.source_size[1];
    const auto op=k.operation&15;
    const bool binary=op==4 || op==6 || op==7 || (k.operation&terminal_over);
    if(!n || ((op==5 || op==13) ? !dst || dst->size()!=4*n : out.size()!=n) ||
       (op==0 ? !src || !m || src->size()!=4*m :
        op==10 ? !m || (k.formats[0]==0 ? !baked || baked->size()!=4*m : a.size()!=m) :
        op!=9 && op!=14 && a.size()!=n) ||
       (binary && (!b || b->size()!=n)) || (op==7 && (!mask || mask->size()!=n)) ||
       ((op==3 || op==10 || k.operation==spatial_dispatch) && &a==&out) ||
       (k.operation==spatial_dispatch && !blur_valid_axis(PointId(k.depth_code),SpatialAxis(k.bounds[2]))))
        throw std::invalid_argument("Invalid Slang image extent or sampling alias");
    Constants_0 params{};
    if(uses_parameter_stream(k.operation) &&
       (k.parameter_span[0]!=0 || k.parameter_span[1]<=0 || std::size_t(k.parameter_span[1])!=k.values.size()))
        throw std::invalid_argument("Invalid CPU parameter span");
    if(k.operation==spatial_dispatch && k.depth_code==int(PointId::cloner) && !k.parameter_span[3]) {
        auto chunk=k;
        int supportX=0,supportY=0;
        if(k.scalar(0)!=1 && (k.scalar(1)>8 || k.scalar(11)>0) && k.scalar(9)!=0) {
            // A small vector motif on a transparent canvas should only
            // sample adjacent visible copies. Include both bilinear taps
            // and non-black RGB even for zero-alpha HDR pixels.
            for(unsigned y=0;y<h && (supportX<int(w)+1 || supportY<=k.bounds[1]);++y) {
                for(unsigned x=0;x<w;++x) {
                    const auto& v=a[y*w+x];
                    if(v.x==0 && v.y==0 && v.z==0 && v.w==0)continue;
                    supportX=std::max(supportX,std::abs(2*int(x)+1-int(w))+2);
                    supportY=std::max(supportY,std::abs(2*(int(y)+k.bounds[0])+1-k.bounds[1])+2);
                }
            }
            if(!supportX)chunk.values[9]=0;
        }
        clone_batches(chunk,k.bounds[1],[&](int remaining) {
            if(scene && scene->cancelled && scene->cancelled())
                throw RenderError(RenderErrorCode::cancelled,"Cloner request superseded");
            // Input A is immutable. B reads only this pixel from the previous
            // completed chunk, never another output row or neighboring pixel.
            chunk.formats[3]=remaining==1 ? k.formats[3] : 4;
            cpu_dispatch(chunk,out,a,chunk.parameter_span[2]?&out:nullptr,nullptr,
                         nullptr,nullptr,nullptr,dirty);
        },supportX,supportY);
        return;
    }
    std::memcpy(&params,static_cast<const PushConstants*>(&k),sizeof(params));
    GlobalParams_0 globals{&params,input(&a),input(b),input(mask),{out.data(),out.size()},
                            input(src),{dst?dst->data():nullptr,dst?dst->size():0},input(baked),input(&k.values)};
    // Retain absolute pixel coordinates and full-resolution sampler inputs.
    const auto dispatch=[&](unsigned first,unsigned after) {
        if(first>=after || after>h)throw std::invalid_argument("Invalid CPU row interval");
        parallel_rows(w,after-first,[&](unsigned begin,unsigned end) {
            ComputeVaryingInput groups{{0,first+begin,0},{1,first+end,1}};
            auto local=globals;
            reamierComposite(&groups,nullptr,&local);
        });
    };
    if(dirty) {
        for(const auto& range:*dirty)dispatch(range.begin,range.end);
    } else dispatch(0,h);
}
}

namespace reamier {
std::vector<std::array<float,3>> preview_color_ramp(const Effect& effect,int space,const std::vector<float>& positions,bool display) {
    const auto* spec=point_effect(effect.service);
    if(!spec || !effect.parameters.count("ramp_mode") || positions.empty() || positions.size()>512 || space<1 || space>4)
        throw std::invalid_argument("Invalid ramp preview");
    auto k=detail::standalone_point(effect,*spec);
    k.in_space=space; k.out_space=display ? 1 : 0;
    k.canvas[0]=float(positions.size()); k.canvas[1]=1.f;
    k.formats[3]=4;
    k.operation=(1<<29)|15;
    detail::Pixels in,out(positions.size());
    for(float p:positions) {
        if(!(p>=0 && p<=1)) throw std::invalid_argument("Invalid ramp sample position");
        in.push_back({p,0.f,0.f,1.f});
    }
    detail::cpu_dispatch(k,out,in);
    std::vector<std::array<float,3>> sampled;
    for(const auto& pixel:out) sampled.push_back({pixel.x,pixel.y,pixel.z});
    return sampled;
}
}
