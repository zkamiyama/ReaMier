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

// The strip and docked panels use exactly the same five native roles.
// Keep missing samples distinct from black until resolving the fallback.
struct DockerColors {
    int background=-1,selected=-1,face=-1,selected_text=-1,text=-1;
    template<class Read> static DockerColors sample(Read read) {
        return {read("docker_bg"),read("docker_selface"),read("docker_unselface"),
                read("docker_text_sel"),read("docker_text")};
    }
    std::array<int,5> values() const {return {background,selected,face,selected_text,text};}
};

struct ThemeCache {
    Palette colors=dark;
    template<class Read> bool update(Theme mode,Read read) {
        const auto next=mode==Theme::follow ? DockerColors::sample(read) : DockerColors{};
        if(valid && previous==mode && samples.values()==next.values())return false;
        previous=mode;
        samples=next;
        colors=mode==Theme::follow ? resolve() : palette(mode);
        valid=true;
        return true;
    }
private:
    DockerColors samples;
    Theme previous=fallback;
    bool valid=false;

    static double luminance(unsigned rgb) {
        const auto linear=[](unsigned byte) {
            const auto x=(byte&255)/255.;
            return x<=.04045 ? x/12.92 : std::pow((x+.055)/1.055,2.4);
        };
        return .2126*linear(rgb>>16)+.7152*linear(rgb>>8)+.0722*linear(rgb);
    }

    // Preserve native faces, even where a dark docker uses a pale selected
    // tab. Only the ink of the particular face may need a contrast repair.
    struct Face {
        double lum;
        unsigned ink;
        explicit Face(unsigned rgb) : lum(luminance(rgb)),ink(lum>.18 ? 0 : 0xffffff) {}
        double contrast(unsigned rgb) const {
            const auto a=luminance(rgb)+.05,b=lum+.05;
            return a>b?a/b:b/a;
        }
        unsigned readable(unsigned rgb,double minimum=4.5) const {
            if(contrast(rgb)>=minimum)return rgb;
            for(unsigned n=5;n<100;n+=5) {
                const auto candidate=mix(rgb,ink,n);
                if(contrast(candidate)>=minimum)return candidate;
            }
            return ink;
        }
    };
    // Label metadata must not force an entire panel to change color. Limit
    // the overlay instead, checking the extreme label nearest to the ink.
    static unsigned safe_tint(unsigned surface,unsigned ink,unsigned amount) {
        const auto extreme=luminance(surface)>luminance(ink) ? 0u : 0xffffffu;
        while(amount && Face(mix(surface,extreme,amount)).contrast(ink)<4.5)--amount;
        return amount;
    }
    Palette resolve() const {
        const auto raw=samples.values();
        if(std::all_of(raw.begin(),raw.end(),[](int v){return v<0 || v>0xffffff;}))return dark;
        const auto bg=theme_rgb(samples.background,dark.surface_panel);
        const Face body(bg);
        const auto& base=body.ink ? dark : light;
        Palette p=base;
        p.surface_app=p.surface_panel=bg;
        p.surface_raised=theme_rgb(samples.face,dark.surface_raised);
        p.state_selected=theme_rgb(samples.selected,dark.state_selected);
        // A distinct highlight is still needed on flat themes. Borrow only
        // the docker's own hue; do not introduce the preset blue selection.
        if(p.state_selected==bg || p.state_selected==p.surface_raised) {
            p.state_selected=mix(bg,body.ink,36);
            if(p.state_selected==p.surface_raised)p.state_selected=mix(bg,body.ink,50);
        }
        p.state_hover=mix(bg,body.ink,16);
        if(p.state_hover==p.state_selected || p.state_hover==p.surface_raised)
            p.state_hover=mix(bg,body.ink,24);
        p.surface_input=mix(bg,0xffffff^body.ink,14);
        p.line_divider=mix(bg,body.ink,18);

        const auto normal=theme_rgb(samples.text,base.text_primary);
        const auto selected=theme_rgb(samples.selected_text,normal);
        p.text_primary=p.text_secondary=body.readable(normal);
        p.accent_action=body.readable(selected);
        p.line_control=p.state_focus=p.text_primary;
        p.text_disabled=body.readable(mix(bg,p.text_primary,65),3);
        p.status_warning=body.readable(base.status_warning);
        p.status_error=body.readable(base.status_error);
        p.status_success=body.readable(base.status_success);
        // On a middle-gray canvas both black and white can pass. Keep
        // the native background if shading a field would break a pairing.
        const Face field(p.surface_input);
        for(auto rgb:{p.text_primary,p.accent_action,p.status_error,p.status_warning,p.status_success})
            if(field.contrast(rgb)<4.5)p.surface_input=bg;
        if(field.contrast(p.text_disabled)<3)p.surface_input=bg;
        const auto pair=[&](unsigned surface,unsigned text,unsigned& out,unsigned& error,unsigned& warning) {
            const Face face(surface);
            const auto& preset=face.ink ? dark : light;
            out=face.readable(text);
            error=face.readable(preset.status_error);
            warning=face.readable(preset.status_warning);
        };
        pair(p.surface_raised,normal,p.text_raised,p.error_raised,p.warning_raised);
        pair(p.state_selected,selected,p.text_selected,p.error_selected,p.warning_selected);
        pair(p.state_hover,normal,p.text_hover,p.error_hover,p.warning_hover);
        p.tint_header=safe_tint(p.surface_raised,p.text_raised,inspector_header_tint);
        p.tint_body=(std::min)(safe_tint(bg,p.text_primary,inspector_body_tint),
                               safe_tint(bg,p.accent_action,inspector_body_tint));
        return p;
    }
};

// Stable six-digit fields, in the generator's order. No native endian or
// padding assumptions cross the C++/Lua boundary.
inline std::string snapshot(const Palette& p) {
    std::string result="2:";
    const auto values=p.rgb();
    result.reserve(2+6*values.size());
    for(auto rgb:values)
        for(int shift=20;shift>=0;shift-=4)result.push_back("0123456789abcdef"[(rgb>>shift)&15]);
    return result;
}
}
