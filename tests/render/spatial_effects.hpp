// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "point_effects.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace spatial_fixture {
using namespace reamier;
using Color=std::array<double,4>;
constexpr int width=19,height=11;
using Image=std::array<Color,width*height>;
using Kernel=std::function<Color(const Image&,int,int)>;

inline Image pattern() {
    Image im{};
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        const double a=double(2+(x+3*y)%7)/8.;
        im[y*width+x]={a*(double((11*x+7*y)%53)/32.-.25),
                       a*double((3*x+13*y)%31)/32.,
                       a*double((23*x+5*y)%19)/16.,a};
    }
    return im;
}

inline Scene source(const Image& im) {
    Scene s;
    s.width=width; s.height=height; s.frame_rate=25; s.working[""]={4,2};
    Clip c;
    c.id="c"; c.take_id="native take"; c.participant_id="participant";
    c.kind=LayerKind::composition; c.source_id="fixture";
    c.range={0,1}; c.composition_length=1;
    VideoTrack t;
    t.id="track"; t.clips.push_back(c);
    s.tracks.push_back(t);
    std::vector<float> floats;
    floats.reserve(im.size()*4);
    for(const auto& p:im) for(double value:p) floats.push_back(float(value));
    s.float_baked=[floats=std::move(floats)](const Clip&,Time,int& w,int& h){
        w=width; h=height; return floats;
    };
    return s;
}

inline Color sample(const Image& im,int x,int y,bool repeat) {
    if(!repeat && (x<0 || x>=width || y<0 || y>=height)) return {};
    return im[std::clamp(x,0,width-1)+std::clamp(y,0,height-1)*width];
}
inline Color mix(Color a,Color b,double amount) {
    for(int i=0;i<4;++i) a[i]=a[i]*(1.-amount)+b[i]*amount;
    return a;
}
inline double luminance(Color a) {
    return .2126*a[0]+.7152*a[1]+.0722*a[2];
}
inline Color convolution(const Image& im,int cx,int cy,int rx,int ry,bool repeat,double sigma=0.) {
    Color out{};
    double divisor=0.;
    for(int sy=cy-ry;sy<=cy+ry;++sy) {
        for(int sx=cx-rx;sx<=cx+rx;++sx) {
            const double d=std::hypot(sx-cx,sy-cy);
            const double weight=sigma ? std::exp(-.5*std::pow(d/sigma,2)) : 1.;
            const Color p=sample(im,sx,sy,repeat);
            for(int c=0;c<4;++c) out[c]+=p[c]*weight;
            divisor+=weight;
        }
    }
    for(double& component:out) component/=divisor;
    return out;
}
inline Image mapped(const Image& image,const Kernel& kernel) {
    Image result{};
    for(int y=0;y<height;++y) for(int x=0;x<width;++x) result[y*width+x]=kernel(image,x,y);
    return result;
}
inline Color invertLinear(const Image& im,int x,int y) {
    auto p=im[y*width+x];
    return {p[3]-p[0],p[3]-p[1],p[3]-p[2],p[3]};
}

inline int check(Renderer& renderer,bool vulkan=false,int tiles=0) {
    using point_fixture::effect;
    const auto image=pattern();
    const auto base=source(image);
    int checks=0;
    auto verify=[&](const Scene& scene,const Image& expected,const std::string& label,double tolerance=2e-5){
        const auto before=renderer.diagnostics().gpu_frames;
        const auto got=point_fixture::capture(renderer,scene);
        const auto info=renderer.diagnostics();
        if(vulkan && (info.gpu_frames!=before+1 || (tiles && info.gpu_tiles!=std::uint64_t(tiles))))
            throw std::runtime_error(label+": shader or requested strip path did not execute");
        for(std::size_t i=0;i<expected.size();++i) for(int c=0;c<4;++c) {
            const auto value=got[i*4+c];
            if(!std::isfinite(value) || std::abs(value-expected[i][c])>tolerance)
                throw std::runtime_error(label+" at ("+std::to_string(i%width)+","+
                    std::to_string(i/width)+") channel "+std::to_string(c)+" expected "+
                    std::to_string(expected[i][c])+" got "+std::to_string(value));
            ++checks;
        }
    };
    verify(base,image,"unfiltered asymmetric fixture");
    for(const int depth:{1,2}) {
        // Three input row sums of 1, 1, 3 code values. A full 3x3 average
        // rounds 5/9 to one; storing the horizontal average at this bit
        // depth instead rounds the rows to 0, 0, 1 and the final answer to 0.
        const double maxCode=depth==1 ? 255. : 65535.;
        Image witness{};
        for(auto& p:witness) p[3]=1.;
        witness[1*width+8][0]=1./maxCode;
        witness[2*width+8][0]=1./maxCode;
        witness[3*width+8][0]=3./maxCode;
        auto q=source(witness);
        q.working[""]={depth,2};
        q.tracks.front().effects={effect("reamier.box_blur",{{"radius_x",1},{"radius_y",1}})};
        auto expected=mapped(witness,[](const Image& im,int x,int y){return convolution(im,x,y,1,1,true);});
        for(auto& p:expected) for(double& channel:p) channel=std::round(channel*maxCode)/maxCode;
        if(expected[2*width+8][0]!=1./maxCode)
            throw std::runtime_error("rounding witness expected the nonzero code");
        verify(q,expected,depth==1?"one final 8-bit rounding":"one final 16-bit rounding",2e-7);
    }
    {
        auto s=base;
        s.tracks.front().effects={effect("reamier.box_blur",{{"radius_x",32},{"radius_y",3},{"edges",1}})};
        verify(s,mapped(image,[](const Image& im,int x,int y){return convolution(im,x,y,32,3,false);}),
               "wide asymmetric box against original direct convolution");
        s.tracks.front().effects={effect("reamier.gaussian_blur",{{"radius",19},{"sigma",9.3}})};
        verify(s,mapped(image,[](const Image& im,int x,int y){return convolution(im,x,y,19,19,true,9.3);}),
               "wide gaussian against original direct convolution");
    }
    const Kernel box=[](const Image& im,int x,int y){return convolution(im,x,y,1,2,true);};
    const Kernel gaussian=[](const Image& im,int x,int y){return convolution(im,x,y,2,2,false,1.35);};
    const Kernel mosaic=[](const Image& im,int x,int y){return sample(im,5*(x/5)+2,4*(y/4)+2,true);};
    const Kernel direction=[](const Image& im,int x,int y){
        constexpr double radians=33.*3.14159265358979323846/180.;
        Color total{};
        for(int t=-2;t<=2;++t) {
            const double gx=x+t*std::cos(radians), gy=y+t*std::sin(radians);
            const int ix=int(std::floor(gx)),iy=int(std::floor(gy));
            const auto pixel=mix(mix(sample(im,ix,iy,false),sample(im,ix,iy+1,false),gy-iy),
                                mix(sample(im,ix+1,iy,false),sample(im,ix+1,iy+1,false),gy-iy),gx-ix);
            for(int c=0;c<4;++c) total[c]+=pixel[c]/5.;
        }
        return total;
    };
    struct Case { Effect fx; Kernel reference; };
    const Case variants[]{
        {effect("reamier.box_blur",{{"radius_x",1},{"radius_y",2}}),box},
        {effect("reamier.box_blur",{{"radius_x",1},{"radius_y",2},{"edges",1}}),
         [](const Image& im,int x,int y){return convolution(im,x,y,1,2,false);}},
        {effect("reamier.gaussian_blur",{{"radius",2},{"sigma",1.35},{"edges",1}}),gaussian},
        {effect("reamier.directional_blur",{{"radius",2},{"angle",33},{"edges",1}}),direction},
        {effect("reamier.median_filter",{{"mix",.65},{"edges",1}}),
         [](const Image& im,int x,int y){
            Color median{};
            for(int c=0;c<4;++c) {
                double list[9];
                for(int i=0;i<9;++i) list[i]=sample(im,x+i%3-1,y+i/3-1,false)[c];
                std::nth_element(list,list+4,list+9);
                median[c]=list[4];
            }
            return mix(im[y*width+x],median,.65);
         }},
        {effect("reamier.unsharp_mask",{{"radius",2},{"amount",1.2},{"threshold",.03},{"edges",1}}),
         [](const Image& im,int x,int y){
            auto p=im[y*width+x];
            const auto mean=convolution(im,x,y,2,2,false);
            for(int c=0;c<3;++c) {
                const auto difference=p[c]/p[3]-mean[c]/mean[3];
                if(std::abs(difference)>=.03) p[c]+=1.2*p[3]*difference;
            }
            return p;
         }},
        {effect("reamier.sobel_edges",{{"strength",1.3},{"mix",.6},{"edges",1}}),
         [](const Image& im,int x,int y){
            const int gx[]{-1,0,1,-2,0,2,-1,0,1}, gy[]{-1,-2,-1,0,0,0,1,2,1};
            std::array<double,2> gradient{};
            for(int i=0;i<9;++i) {
                const auto yvalue=luminance(sample(im,x+i%3-1,y+i/3-1,false));
                gradient[0]+=gx[i]*yvalue;
                gradient[1]+=gy[i]*yvalue;
            }
            const auto original=im[y*width+x];
            const auto edge=std::min(1.,std::hypot(gradient[0],gradient[1])*1.3/4.)*original[3];
            return mix(original,{edge,edge,edge,original[3]},.6);
         }},
        {effect("reamier.matte_morphology",{{"radius",2}}),
         [](const Image& im,int x,int y){
            // The center wins an alpha tie. Otherwise the earliest maximum
            // in row-major order supplies both coverage and premultiplied RGB.
            std::array<Color,26> footprint{};
            footprint[0]=im[y*width+x];
            for(int i=0;i<25;++i) footprint[i+1]=sample(im,x+i%5-2,y+i/5-2,false);
            return *std::max_element(footprint.begin(),footprint.end(),[](auto a,auto b){return a[3]<b[3];});
         }},
        {effect("reamier.matte_morphology",{{"radius",2},{"mode",1}}),
         [](const Image& im,int x,int y){
            auto p=im[y*width+x];
            double a=p[3];
            for(int i=0;i<25;++i) a=std::min(a,sample(im,x+i%5-2,y+i/5-2,false)[3]);
            const double t=a/p[3];
            for(double& c:p) c*=t;
            return p;
         }},
        {effect("reamier.mosaic",{{"block_x",5},{"block_y",4}}),mosaic},
    };
    for(const auto& [fx,oracle]:variants) {
        auto s=base;
        s.tracks.front().effects={fx};
        verify(s,mapped(image,oracle),fx.service);
    }
    {
        auto s=base;
        s.tracks.front().effects={effect("reamier.mosaic",{{"block_x",8},{"block_y",5}})};
        const auto clamped=mapped(image,[](const Image& im,int x,int y){
            // Both right and bottom partial cells choose nominal centers
            // outside the canvas; clamp after choosing the global center.
            return sample(im,8*(x/8)+4,5*(y/5)+2,true);
        });
        verify(s,clamped,"mosaic partial-block edge clamp");
        s.tracks.front().effects={
            effect("reamier.box_blur",{{"radius_x",0},{"radius_y",0}}),
            effect("reamier.gaussian_blur",{{"radius",0}}),
            effect("reamier.directional_blur",{{"radius",0}}),
            effect("reamier.unsharp_mask",{{"radius",0}}),
            effect("reamier.matte_morphology",{{"radius",0}}),
            effect("reamier.mosaic",{{"block_x",1},{"block_y",1}})
        };
        verify(s,image,"zero-radius and unit block identities");
    }
    {
        auto s=base;
        auto blur=variants[0].fx, pixels=variants[9].fx, directional=variants[3].fx;
        // Vertical footprints compose across nonspatial stages, not via max.
        s.tracks.front().clips.front().effects={blur,pixels};
        s.tracks.front().effects={effect("reamier.invert"),directional};
        const auto expected=mapped(mapped(mapped(mapped(image,box),mosaic),invertLinear),direction);
        verify(s,expected,"composed footprint across clip, track and point stages");
        s.tracks.front().clips.front().effects.assign(1,variants[2].fx);
        s.tracks.front().effects={};
        verify(s,mapped(image,gaussian),"spatial take path");
    }
    {
        auto s=base;
        for(const auto& fx:{
                effect("reamier.gaussian_blur",{{"radius",257}}),
                effect("reamier.directional_blur",{{"edges",2}}),
                effect("reamier.mosaic",{{"block_x",0}}),
                effect("reamier.box_blur",{{"radius_y",-1}})}) {
            s.tracks.front().effects={fx};
            bool rejected=false;
            try { point_fixture::capture(renderer,s); }
            catch(const RenderError& e) { rejected=e.code()==RenderErrorCode::unsupported_effect; }
            if(!rejected) throw std::runtime_error(fx.service+": invalid footprint was accepted");
            ++checks;
        }
    }
    return checks;
}
} // namespace spatial_fixture
