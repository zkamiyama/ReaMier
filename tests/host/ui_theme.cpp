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
bool readable(const Palette& p){
    for(unsigned bg:{p.surface_app,p.surface_panel,p.surface_raised,p.surface_input,p.state_selected,p.state_hover,
            mix(p.surface_app,0,10),mix(p.surface_app,0xffffff,10),
            mix(p.surface_panel,0,5),mix(p.surface_panel,0xffffff,5)}) {
        const auto contrast=[bg](unsigned ink){
            const auto a=luminance(bg)+.05,b=luminance(ink)+.05;
            return a>b?a/b:b/a;
        };
        for(unsigned ink:{p.text_primary,p.text_secondary,p.accent_action,p.status_error,p.status_warning,p.status_success})
            if(contrast(ink)<4.5)return false;
        for(unsigned ink:{p.line_control,p.state_focus})
            if(contrast(ink)<3.)return false;
    }
    return true;
}
bool check_follow(){
    unsigned calls=0;
    int background=0x253641;
    auto read=[&](std::string_view key){
        ++calls;
        if(key=="col_main_bg")return background;
        if(key=="genlist_bg")return 0x112233;
        if(key=="genlist_fg")return 0x112233; // deliberately unreadable
        return -1;
    };
    ThemeCache cache;
    if(!cache.update(Theme::dark,read) || calls || cache.colors!=dark)return false;
    if(!cache.update(Theme::follow,read) || !calls || cache.colors.surface_app!=0x253641 ||
       cache.colors.surface_panel!=0x112233 || !readable(cache.colors))return false;
    if(snapshot(cache.colors).substr(0,14)!="1:253641112233" || snapshot(cache.colors).size()!=98)return false;
    if(cache.update(Theme::follow,read))return false;
    // The stock host combines a pale list with much darker inactive tabs.
    // A raised color is used for alternating Project rows as well as buttons.
    cache.update(Theme::follow,[](std::string_view k) {
        if(k=="col_main_bg")return 0xabb1b1;
        if(k=="genlist_bg")return 0xdcdede;
        if(k=="docker_unselface")return 0x757575;
        return -1;
    });
    const auto& native=cache.colors;
    if(native.surface_app!=0xabb1b1 || native.surface_panel!=0xdcdede ||
        native.surface_raised==native.surface_panel || !readable(native) ||
        (luminance(native.surface_panel)+.05)/(luminance(native.surface_raised)+.05)>1.6)return false;
    for(int i=0;i<256;++i){
        background=i*0x010101;
        cache.update(Theme::follow,read);
        if(!readable(cache.colors))return false;
    }
    if(cache.colors.surface_app!=0xffffff)return false;
    for(int same:{0,0x383838,0xeeeeee,0xffffff}){
        cache.update(Theme::follow,[same](const char*){return same;});
        if(cache.colors.surface_panel!=unsigned(same) || !readable(cache.colors) ||
           cache.colors.state_selected==cache.colors.surface_panel ||
           cache.colors.state_selected==cache.colors.state_hover)return false;
    }
    calls=0;
    if(!cache.update(Theme::light,read) || calls || cache.colors!=light)return false;
    if(!cache.update(Theme::follow,[](const char*){return -1;}) || cache.colors!=dark)return false;
    return true;
}
}
int main() {
    using namespace reamier::appearance;
    if (std::string_view(section) != "ReaMier.Appearance" || std::string_view(key) != "theme") return 1;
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
