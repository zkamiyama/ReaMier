// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <limits>
#include <string_view>

namespace reamier::preview_sync {
inline constexpr int limit_ms=500;

// A bad draft preserves the current value. Loading a missing or invalid
// global preference uses the original zero-offset behaviour.
inline bool read_ms(std::string_view text,int& out) noexcept {
    constexpr std::string_view spaces=" \t\r\n\f\v";
    const auto first=text.find_first_not_of(spaces);
    if(first==text.npos)return false;
    text=text.substr(first,text.find_last_not_of(spaces)-first+1);
    const bool negative=text.front()=='-';
    if(negative || text.front()=='+')text.remove_prefix(1);
    if(text.empty())return false;
    int value=0;
    for(char c:text) {
        if(c<'0' || c>'9')return false;
        value=value*10+(c-'0');
        if(value>limit_ms)return false;
    }
    out=negative?-value:value;
    return true;
}
inline int parse_ms(std::string_view text) noexcept {
    int value=0;
    read_ms(text,value);
    return value;
}

// A positive real-time delay samples earlier content at the current rate.
// Only shift the preview timestamp. Never sleep or hold a previous frame.
inline double position(double t,int ms,bool playing,bool offline,double speed,
                       double left=0,double right=0) noexcept {
    if(!ms || !playing || offline || ms < -limit_ms || ms>limit_ms ||
       !(speed>0) || !std::isfinite(speed) || t<0 || !std::isfinite(t))return t;
    const double shifted=t-double(ms)*.001*speed;
    if(!std::isfinite(shifted))return t;
    if(!(left>=0 && left<=t && t<right && std::isfinite(right)))
        return shifted>0?shifted:0;
    // A whole number of loop lengths can round to just below the
    // exclusive end, especially for short, fractional-second loops.
    const double epsilon=8*std::numeric_limits<double>::epsilon()*(right>1?right:1);
    if(shifted>=left && shifted<right)
        return shifted>t && right-shifted<=epsilon ? left:shifted;
    const auto width=right-left;
    auto phase=std::fmod(shifted-left,width);
    if(!std::isfinite(phase))return t;
    if(phase<0)phase+=width;
    const double value=left+phase;
    return value>=right || right-value<=epsilon ? left:value;
}
} // namespace reamier::preview_sync
