// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace reamier::host::inline_settings {
constexpr std::uint64_t next_token(std::uint64_t last) noexcept {
    return last==UINT64_MAX ? 0 : last+1;
}
constexpr bool can_apply(bool token,bool project,bool unchanged,bool valid,bool busy) {
    return token && project && unchanged && valid && !busy;
}

// A form is local to a single main-thread UI request. No project data is
// persisted in ExtState. Fixed rows avoid CSV parsing of paths and names.
using Values=std::vector<std::string>;
struct Field {
    std::string label,value,kind="text";
    Values args{};
};
using Fields=std::vector<Field>;
inline Field integer(std::string label,std::string value,int step,int low,int high) {
    return {std::move(label),std::move(value),"int",
        {std::to_string(step),std::to_string(low),std::to_string(high)}};
}
inline Field choice(std::string label,std::string value,Values names,bool literal=false) {
    return {std::move(label),std::move(value),literal?"choice":"index",std::move(names)};
}
inline bool single_line(std::string_view s) {
    return s.size()<4096 && s.find_first_of("\r\t\n")==s.npos && s.find('\0')==s.npos;
}
inline std::string describe(std::string title,const Fields& fields) {
    auto append=[&](char sep,const std::string& value){
        if(!single_line(value))throw std::runtime_error("Invalid or oversized setting");
        title+=sep;
        title+=value;
    };
    for(const auto& f:fields) {
        append('\n',f.label);append('\t',f.value);append('\t',f.kind);
        for(const auto& arg:f.args)append('\t',arg);
    }
    return title;
}
inline Values decode(std::string_view text,std::size_t expected) {
    Values result;
    while(result.size()<expected) {
        const auto pos=text.find('\n');
        auto field=text.substr(0,pos);
        if(!single_line(field))return {};
        result.emplace_back(field);
        if(pos==text.npos)return result.size()==expected?result:Values{};
        text.remove_prefix(pos+1);
    }
    return {};
}
inline double number(const std::string& text,double low,double high) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    double x;
    if(!(in>>x) || !in.eof() || !std::isfinite(x) || x<low || x>high)
        throw std::runtime_error("Enter a number in the indicated range");
    return x;
}

// The toolbar owns this gesture. A click opens an editable value. Once the
// threshold is crossed, pointer motion and release stay out of the canvas.
struct Adjustment {
    char key=0;
    int start=0;
    double dx=0;
    bool moved=false,finished=false,started=false;
    float original=0;
    void press(char field,int x){*this={field,x};}
    char move(int x,bool released,int dpi) {
        if(!key || finished)return 0;
        dx=(static_cast<double>(x)-start)*100/std::max(1,dpi);
        moved|=std::abs(dx)>=3;
        finished=released;
        if(!moved && released)return std::exchange(key,char{});
        return 0;
    }
    void cancel(){
        if(!started)*this={};
        else {dx=0;finished=true;}
    }
    bool update(float& exposure,float& gamma) {
        if(!key || !moved)return false;
        auto& current=key=='e'?exposure:gamma;
        if(!started){original=current;started=true;}
        const float next=key=='e'?std::clamp(float(original+dx*.05),-24.f,24.f)
                                 :std::clamp(float(original+dx*.01),.05f,10.f);
        if(finished)*this={};
        if(next==current)return false;
        current=next;
        return true;
    }
};
}
