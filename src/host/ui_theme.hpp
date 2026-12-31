// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui_theme_tokens.hpp"
#include <algorithm>
#include <cmath>
#include <string>

namespace reamier::appearance {
constexpr unsigned theme_rgb(int rgb,unsigned fallbackColor) {
    return rgb>=0 && rgb<=0xffffff ? unsigned(rgb) : fallbackColor;
}
constexpr unsigned mix(unsigned base,unsigned color,unsigned percent) {
    auto channel=[=](unsigned shift) {
        const auto a=(base>>shift)&255, b=(color>>shift)&255;
        return (((100-percent)*a+percent*b+50)/100)<<shift;
    };
    return channel(16)|channel(8)|channel(0);
}

// Unmodified native RGB samples. Test for change before doing any contrast
// work or serializing the shared snapshot. A missing token is distinct from black.
struct ThemeCache {
    Palette colors=dark;
    template<class Read> bool update(Theme mode,Read read) {
        Samples next{};
        if(mode==Theme::follow)
            for(std::size_t i=0;i<next.size();++i)next[i]=read(keys[i]);
        if(valid && previous==mode && samples==next)return false;
        previous=mode;
        samples=next;
        colors=mode==Theme::follow ? resolve() : palette(mode);
        valid=true;
        return true;
    }
private:
    enum Role { app,panel,raised,input,primary,secondary,selected,accent,role_count };
    static constexpr const char* keys[role_count]={
        "col_main_bg","genlist_bg","docker_unselface","col_main_editbk",
        "genlist_fg","col_main_text","genlist_selbg","genlist_selfg"
    };
    using Samples=std::array<int,role_count>;
    Samples samples{};
    Theme previous=fallback;
    bool valid=false;

    static double luminance(unsigned rgb) {
        const auto linear=[](unsigned byte) {
            const auto x=(byte&255)/255.;
            return x<=.04045 ? x/12.92 : std::pow((x+.055)/1.055,2.4);
        };
        return .2126*linear(rgb>>16)+.7152*linear(rgb>>8)+.0722*linear(rgb);
    }
    Palette resolve() const {
        const auto value=[&](Role r,unsigned alternate){return theme_rgb(samples[r],alternate);};
        if(std::all_of(samples.begin(),samples.end(),[](int v){return v<0 || v>0xffffff;}))return dark;
        const bool bright=luminance(value(app,value(panel,dark.surface_app)))>.18;
        const auto& base=bright ? light : dark;
        const unsigned paper=bright ? 0xffffff : 0,ink=paper^0xffffff;
        // Shared semantic inks must remain readable over every panel surface.
        // Only pull a conflicting background towards the base if necessary,
        // accounting for the worst possible inspector label tint as well.
        double worst=bright ? 1. : 0.;
        auto surface=[&](unsigned rgb,unsigned tint=0) {
            for(unsigned n=0;n<=100;n+=5) {
                const unsigned candidate=mix(rgb,paper,n);
                const auto lum=luminance(mix(candidate,ink,tint));
                if(bright ? lum>=.175 : lum<=.183) {
                    worst=bright ? (std::min)(worst,lum) : (std::max)(worst,lum);
                    return candidate;
                }
            }
            return paper;
        };
        Palette p=base;
        p.surface_app=surface(value(app,base.surface_app),inspector_header_tint);
        p.surface_panel=surface(value(panel,p.surface_app),inspector_body_tint);
        // A theme may pair a light media list with very dark inactive docker
        // tabs (or the converse). Keep alternating rows and fields close to
        // their actual list background without losing the native tint.
        auto adjacent=[&](unsigned rgb) {
            const auto panelLum=luminance(p.surface_panel)+.05;
            for(unsigned n=0;n<100;n+=10) {
                const auto candidate=mix(rgb,p.surface_panel,n);
                const auto lum=luminance(candidate)+.05;
                if(lum<=1.5*panelLum && panelLum<=1.5*lum)return surface(candidate);
            }
            return p.surface_panel;
        };
        p.surface_raised=adjacent(value(raised,base.surface_raised));
        p.surface_input=adjacent(value(input,base.surface_input));
        p.state_hover=surface(mix(p.surface_raised,ink,8));
        p.state_selected=surface(value(selected,base.state_selected));
        // Flat or high-contrast themes sometimes reuse the same color for
        // highlighted and ordinary rows. Retain a visible selection there.
        if(p.state_selected==p.surface_panel || p.state_selected==p.surface_raised ||
           p.state_selected==p.state_hover)
            p.state_selected=surface(base.state_selected);
        p.line_divider=mix(p.surface_panel,ink,18);
        auto readable=[&](unsigned rgb,double minimum=4.5) {
            for(unsigned n=0;n<100;n+=5) {
                const auto candidate=mix(rgb,ink,n);
                const auto lum=luminance(candidate);
                if(bright ? (worst+.05)>=minimum*(lum+.05) : (lum+.05)>=minimum*(worst+.05))
                    return candidate;
            }
            return ink;
        };
        p.text_primary=readable(value(primary,value(secondary,base.text_primary)));
        p.text_secondary=readable(value(secondary,base.text_secondary));
        p.text_disabled=readable(base.text_disabled,3);
        p.line_control=readable(base.line_control,3);
        p.accent_action=readable(value(accent,base.accent_action));
        p.state_focus=readable(base.state_focus,3);
        p.status_warning=readable(base.status_warning);
        p.status_error=readable(base.status_error);
        p.status_success=readable(base.status_success);
        return p;
    }
};

// Stable six-digit RGB fields, in the generator's order. No native endian or
// padding assumptions cross the C++/Lua boundary.
inline std::string snapshot(const Palette& p) {
    std::string result="1:";
    const auto values=p.rgb();
    result.reserve(2+6*values.size());
    for(auto rgb:values)
        for(int shift=20;shift>=0;shift-=4)result.push_back("0123456789abcdef"[(rgb>>shift)&15]);
    return result;
}
}
