// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui_theme.hpp"
#include <cmath>
#include <iostream>
#include <sstream>
#include <string>

namespace {
using namespace reamier::appearance;
double luminance(unsigned value){
    auto linear=[](unsigned byte){
        const double t=(byte&255)/255.;
        return t<=.04045?t/12.92:std::pow((t+.055)/1.055,2.4);
    };
    return .2126*linear(value>>16)+.7152*linear(value>>8)+.0722*linear(value);
}
double contrast(unsigned bg,unsigned ink){
    const auto a=luminance(bg)+.05,b=luminance(ink)+.05;
    return a>b?a/b:b/a;
}
bool readable(const Palette& p){
    // Check the actual foreground/background pairs. Selected Docker tabs
    // commonly have opposite polarity to the panel behind them.
    for(unsigned bg:{p.surface_app,p.surface_panel,p.surface_input}){
        for(unsigned ink:{p.text_primary,p.text_secondary,p.accent_action,p.status_error,p.status_warning,p.status_success})
            if(contrast(bg,ink)<4.5)return false;
        for(unsigned ink:{p.line_control,p.state_focus,p.text_disabled})
            if(contrast(bg,ink)<3.)return false;
    }
    for(unsigned ink:{p.text_raised,p.error_raised,p.warning_raised})
        if(contrast(p.surface_raised,ink)<4.5)return false;
    for(unsigned ink:{p.text_hover,p.error_hover,p.warning_hover})
        if(contrast(p.state_hover,ink)<4.5)return false;
    for(unsigned ink:{p.text_selected,p.error_selected,p.warning_selected})
        if(contrast(p.state_selected,ink)<4.5)return false;
    if(p.tint_header>inspector_header_tint || p.tint_body>inspector_body_tint)return false;
    for(unsigned tint:{0u,0xffffffu}){
        if(contrast(mix(p.surface_raised,tint,p.tint_header),p.text_raised)<4.5)return false;
        for(unsigned ink:{p.text_primary,p.text_secondary,p.accent_action})
            if(contrast(mix(p.surface_panel,tint,p.tint_body),ink)<4.5)return false;
    }
    return true;
}
bool docker_colors(){
    ThemeCache cache;
    int calls=0;
    auto host=[&](std::string_view key){
        ++calls;
        if(key=="docker_bg")return 0x3c3c3c;
        if(key=="docker_unselface")return 0x757575;
        if(key=="docker_selface")return 0xabb1b1;
        if(key=="docker_text")return 0xe8e8e8;
        if(key=="docker_text_sel")return 0;
        return 0xdcdede; // a contrasting native list must never leak into dockers
    };
    const auto& p=cache.colors;
    if(!cache.update(Theme::follow,host) || calls!=5 || p.surface_panel!=0x3c3c3c ||
        p.surface_app!=0x3c3c3c || p.surface_raised!=0x757575 || p.state_selected!=0xabb1b1 ||
        p.text_primary!=0xe8e8e8 || p.text_selected!=0 || !readable(p) || cache.update(Theme::follow,host))return false;
    if(snapshot(p).substr(0,14)!="2:3c3c3c3c3c3c" || snapshot(p).size()!=164)return false;
    // Check independent foreground repairs and a live text-only change.
    int nominal=0;
    auto opposite=[&](std::string_view k){
        if(k=="docker_bg")return 0xffffff;
        if(k=="docker_unselface")return 0;
        if(k=="docker_selface")return 0x112233;
        if(k=="docker_text_sel")return 0xcdefff;
        return nominal;
    };
    if(!cache.update(Theme::follow,opposite) || p.text_primary!=0 || p.text_selected!=0xcdefff ||
       p.surface_raised || p.text_raised==0 || !readable(p))return false;
    nominal=0x202122;
    if(!cache.update(Theme::follow,opposite) || p.text_primary!=0x202122 || !readable(p))return false;
    return true;
}
bool check_follow(){
    unsigned calls=0;
    ThemeCache cache;
    auto missing=[&](const char*){++calls;return -1;};
    if(!cache.update(Theme::dark,missing) || calls || cache.colors!=dark)return false;
    for(int i=0;i<256;++i){
        const int background=i*0x010101;
        // Both polarities are legitimate on middle gray. A darker input
        // must not turn a previously legible black label invisible.
        for(int ink:{0,0xffffff}){
            cache.update(Theme::follow,[&](std::string_view key){
                return key=="docker_bg" ? background : ink;
            });
            if(!readable(cache.colors))return false;
        }
        for(int face:{background,0xffffff-background,-1}){
            cache.update(Theme::follow,[&](std::string_view k){
                if(k=="docker_bg")return background;
                if(k=="docker_unselface")return face;
                if(k=="docker_selface")return 0xffffff-background;
                return background; // deliberately unreadable
            });
            const auto& p=cache.colors;
            if(!readable(p) || p.surface_panel!=unsigned(background) ||
               (face>=0 && p.surface_raised!=unsigned(face)))return false;
        }
    }
    for(int same:{0,0x383838,0xeeeeee,0xffffff}){
        cache.update(Theme::follow,[same](const char*){return same;});
        if(cache.colors.surface_panel!=unsigned(same) || !readable(cache.colors) ||
           cache.colors.state_selected==cache.colors.surface_panel ||
           cache.colors.state_selected==cache.colors.state_hover)return false;
    }
    calls=0;
    if(!cache.update(Theme::light,missing) || calls || cache.colors!=light)return false;
    if(!cache.update(Theme::follow,[](const char*){return -1;}) || cache.colors!=dark)return false;
    return true;
}
}
int main() {
    using namespace reamier::appearance;
    if (std::string_view(section) != "ReaMier.Appearance" || std::string_view(key) != "theme") return 1;
    if(!docker_colors())return 5;
    if(!check_follow())return 4;
    unsigned count = 0;
    for(std::string line;std::getline(std::cin,line);++count){
        std::istringstream fields(line);
        std::string raw,expected,desired,write;
        if(!std::getline(fields,raw,'\t') || !std::getline(fields,expected,'\t')
            || !std::getline(fields,desired,'\t') || !std::getline(fields,write)) return 1;
        if(wire(parse(raw)) != expected || should_write(raw,parse(desired)) != (write=="1")) return 2;
    }
    return count==36 ? 0 : 3;
}
