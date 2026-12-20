// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace point_fixture {
using namespace reamier;
using RGB = std::array<double,3>;

inline Effect effect(const char* service, std::map<std::string,double> parameters={}) {
    return Effect{service,service,true,std::move(parameters),{}};
}
inline Scene source(int space=2) {
    Scene scene;
    scene.width=19; scene.height=11; scene.frame_rate=25;
    scene.working[""]={4,space};
    Clip clip;
    clip.id="solid"; clip.take_id="take"; clip.participant_id="own";
    clip.kind=LayerKind::solid; clip.rgb=0x804020; clip.opacity=.5; clip.range={0,1};
    VideoTrack track;
    track.id="point fixture";
    track.clips.push_back(clip);
    scene.tracks.push_back(track);
    return scene;
}

inline std::vector<float> capture(Renderer& renderer,const Scene& scene) {
    auto s=scene;
    std::vector<float> result;
    s.capture=[&](std::vector<float> p){result=std::move(p);};
    const auto frame=renderer.render(s,0);
    if(!frame.rgba.empty() || frame.width!=s.width || frame.height!=s.height ||
       result.size()!=std::size_t(s.width*s.height*4)) throw std::runtime_error("point capture dimensions");
    return result;
}
inline double decode(int b) {
    const auto x=b/255.0;
    return x<=.04045 ? x/12.92 : std::pow((x+.055)/1.055,2.4);
}
inline double encode(double x) {
    return x<=.0031308 ? x*12.92 : 1.055*std::pow(x,1.0/2.4)-.055;
}
inline double luma(RGB x) { return x[0]*.2126 + x[1]*.7152 + x[2]*.0722; }
inline int check(Renderer& renderer,bool vulkan=false) {
    const auto base=source();
    const RGB x{decode(128),decode(64),decode(32)};
    const double y=luma(x);
    const double a=.5;
    int checks=0;
    auto verify=[&](const Scene& scene,RGB expected,const std::string& label,double tolerance=4e-6){
        const auto before=renderer.diagnostics().gpu_frames;
        const auto result=capture(renderer,scene);
        if(vulkan && renderer.diagnostics().gpu_frames!=before+1)
            throw std::runtime_error(label+": CPU fallback is not Vulkan validation");
        for(std::size_t i=0;i<result.size();++i) {
            double e = i%4==3 ? a : expected[i%4]*a;
            if(!std::isfinite(result[i]) || std::abs(result[i]-e)>tolerance)
                throw std::runtime_error(label+" pixel "+std::to_string(i/4)+
                    " channel "+std::to_string(i%4)+" expected "+std::to_string(e)+
                    " got "+std::to_string(result[i]));
            ++checks;
        }
    };
    struct Case { Effect fx; RGB expected; };
    const auto h=luma({x[2],x[0],x[1]});
    const auto tint=[&](int i){return x[i]*.75+(.1*(i+1)+.7*y)*.25;};
    const auto poster=[&](int i){return std::round(x[i]*3.0)/3.0;};
    const double t=std::clamp((y-.1)/.2+.5,0.,1.), k=t*t*(3.-2.*t);
    const Case variants[]{
        {effect("reamier.exposure",{{"ev",2},{"offset",-.1}}), {x[0]*4-.1,x[1]*4-.1,x[2]*4-.1}},
        {effect("reamier.contrast",{{"amount",2}}), {2*x[0]-.18,2*x[1]-.18,2*x[2]-.18}},
        {effect("reamier.levels",{{"input_black",.1},{"input_white",.3},{"output_black",-.2},{"output_white",2}}),
           {x[0]*11-1.3,x[1]*11-1.3,x[2]*11-1.3}},
        {effect("reamier.saturation",{{"amount",0}}), {y,y,y}},
        {effect("reamier.hue_rotate",{{"angle",120}}), {x[2]+y-h,x[0]+y-h,x[1]+y-h}},
        {effect("reamier.rgb_gain",{{"red",2},{"green",.5},{"blue",3}}), {x[0]*2,x[1]*.5,x[2]*3}},
        {effect("reamier.tint",{{"black_r",.1},{"black_g",.2},{"black_b",.3},
                              {"white_r",.8},{"white_g",.9},{"white_b",1},{"mix",.25}}), {tint(0),tint(1),tint(2)}},
        {effect("reamier.invert",{{"channel",1},{"mix",.5}}), {.5,x[1],x[2]}},
        {effect("reamier.channel_swizzle",{{"red_source",2},{"green_source",3},{"blue_source",6}}), {x[2],.5,1}},
        {effect("reamier.threshold",{{"level",.1},{"softness",.2}}), {k,k,k}},
        {effect("reamier.posterize",{{"levels",4.4}}), {poster(0),poster(1),poster(2)}}
    };
    for(const auto& [fx, expected] : variants) {
        auto s=base;
        s.tracks.front().effects={fx};
        verify(s,expected,fx.service);
    }
    {
        auto s=base;
        s.tracks.front().effects={effect("reamier.exposure",{{"offset",-.1},{"gamma",2}})};
        auto gamma=[&](int c){const auto u=x[c]-.1; return std::copysign(std::sqrt(std::abs(u)),u);};
        verify(s,{gamma(0),gamma(1),gamma(2)},"sign-preserving gamma");
        s.tracks.front().effects={effect("reamier.threshold",{{"level",.08}})};
        verify(s,{1,1,1},"hard threshold");
        s.working[""]={4,4};
        s.tracks.front().clips.front().rgb=0xff0000;
        s.tracks.front().effects={effect("reamier.saturation",{{"amount",0}})};
        // Linear sRGB red mapped into AP1, then projected onto AP1 Y.
        const double ap1=.61309740*.27222872+.07019372*.67408177+.02061559*.05368952;
        verify(s,{ap1,ap1,ap1},"ACEScg luminance");
    }
    // Native encoding and unmanaged legacy default both use sRGB at the
    // boundary; a color effect still sees linear light, not encoded bytes.
    for(bool managed:{false,true}) {
        auto s=source(1);
        if(!managed) s.working.clear();
        s.tracks.front().effects={effect("reamier.exposure",{{"ev",1}})};
        verify(s,{encode(2*x[0]),encode(2*x[1]),encode(2*x[2])},"scene-linear exposure, encoded boundary");
    }
    {
        auto s=base;
        s.tracks.front().effects={effect("reamier.exposure",{{"ev",1}}),effect("reamier.invert")};
        verify(s,{1-2*x[0],1-2*x[1],1-2*x[2]},"standalone chain order");
        std::reverse(s.tracks.front().effects.begin(),s.tracks.front().effects.end());
        verify(s,{2*(1-x[0]),2*(1-x[1]),2*(1-x[2])},"reverse standalone chain, HDR");
        s.tracks.front().effects.front().enabled=false;
        verify(s,{2*x[0],2*x[1],2*x[2]},"bypass standalone stage");
        s.tracks.front().effects={effect("reamier.opacity",{{"value",1}}),effect("reamier.exposure"),
                                   effect("reamier.brightness",{{"gain",1}})};
        verify(s,x,"identity between legacy fused stages");
    }
    {
        auto s=base;
        for(const auto& invalid : {
                effect("reamier.exposure",{{"gamma",0}}),
                effect("reamier.exposure",{{"ev",std::numeric_limits<double>::quiet_NaN()}}),
                effect("reamier.levels",{{"input_white",0}}),
                effect("reamier.threshold",{{"unknown",.1}}),
                effect("reamier.channel_swizzle",{{"red_source",7}})}) {
            s.tracks.front().effects={invalid};
            bool rejected=false;
            try { capture(renderer,s); }
            catch(const RenderError& e) {
                rejected=e.code()==RenderErrorCode::unsupported_effect ||
                         e.code()==RenderErrorCode::invalid_scene;
            }
            if(!rejected) throw std::runtime_error(invalid.service+": bad parameter was accepted");
            ++checks;
        }
    }
    return checks;
}
} // namespace point_fixture
