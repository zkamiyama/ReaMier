// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <string_view>

namespace reamier::appearance {
inline constexpr char ui_scale_key[]="uiScale";
constexpr int ui_choice(int previous,int requested) {
    return requested>=75 && requested<=200 ? requested : previous;
}
constexpr int ui_percent(int device,int custom) {
    return std::clamp((std::clamp(device,0,400)*ui_choice(100,custom)+50)/100,75,400);
}
// Canonical integers only. Zero means invalid input, never a setting.
constexpr int parse_percent(std::string_view raw) {
    if(raw.size()<2 || raw.size()>3 || raw.front()=='0')return 0;
    int value=0;
    for(char digit:raw) {
        if(digit<'0' || digit>'9')return 0;
        value=value*10+digit-'0';
    }
    return ui_choice(0,value);
}
constexpr int read_percent(std::string_view raw) {
    return raw.substr(0,2)=="1:" ? ui_choice(100,parse_percent(raw.substr(2))) : 100;
}
}
