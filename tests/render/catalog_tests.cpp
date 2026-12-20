// SPDX-License-Identifier: GPL-3.0-or-later
#include "kernel_plan.hpp"
#include "slang_cpu.hpp"
#include <iostream>
#include <stdexcept>

using namespace reamier;
using namespace reamier::detail;
constexpr int width=47, height=35;

static bool same(Pixel a,Pixel b) {
    return std::abs(a.x-b.x)<1e-5f && std::abs(a.y-b.y)<1e-5f &&
           std::abs(a.z-b.z)<1e-5f && std::abs(a.w-b.w)<1e-5f;
}

static Pixels draw(Constants k,const Pixels& image,int rows) {
    Pixels output;
    const int halo=spatial_halo(PointId(k.depth_code),int(k.color[0]),int(k.color[1]));
    for(int y=0;y<height;y+=rows) {
        const int first=std::max(0,y-halo), end=std::min(height,y+rows);
        const int last=std::min(height,end+halo);
        Pixels strip(image.begin()+first*width,image.begin()+last*width);
        Pixels result(strip.size());
        k.canvas[0]=width; k.canvas[1]=last-first;
        k.bounds[0]=first; k.bounds[1]=height;
        k.source_size[0]=375; k.source_size[1]=25000; k.formats[3]=4; k.in_space=2;
        cpu_dispatch(k,result,strip,&strip);
        output.insert(output.end(),result.begin()+(y-first)*width,result.begin()+(end-first)*width);
    }
    return output;
}

int main() {
    Pixels image;
    for(int i=0;i<width*height;++i) {
        float a=i%9==0 ? 0.f : .5f;
        image.push_back({a*(i%17)/13.f,a*(i%11)/10.f,a*(i%7)/8.f,a});
    }
    int count=0;
    for(const auto& spec:point_effects) {
        if(int(spec.id)<20 || int(spec.id)>102) continue;
        ++count;
        for(int mode=0;mode<3;++mode) {
            Effect fx{spec.service,spec.service,true,{},{}};
            if(mode) for(int j=0;j<spec.count;++j) {
                const auto& p=spec.parameters[j];
                fx.parameters[p.key]=mode==1 ? p.low : p.high;
            }
            auto k=standalone_point(fx,spec);
            auto full=draw(k,image,height), strips=draw(k,image,4);
            bool changed=false;
            for(std::size_t i=0;i<image.size();++i) {
                if(!same(full[i],strips[i]) || (!spec.spatial && full[i].w!=image[i].w))
                    throw std::runtime_error(fx.service+" strip, finite or alpha mismatch");
                changed |= !same(full[i],image[i]);
            }
            if(!mode && !changed) throw std::runtime_error(fx.service+" inactive");
            if(!mode && spec.id==PointId::fill && !same(full[1],Pixel{.5f,0,0,.5f}))
                throw std::runtime_error("fill premultiplication");
            if(!mode && spec.id==PointId::mirror && !same(full[width-1],image[0]))
                throw std::runtime_error("mirror reflection");
        }
    }
    std::cout<<count<<" effects tested at defaults and both limits\n";
    return count!=83;
}
