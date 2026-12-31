// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef RM_MERGE_SLANG
#pragma once
#include <array>
#include <cmath>
#include <optional>
#include <string_view>

namespace reamier {
enum class Merge : unsigned {
    over,under,plus,minus,from,multiply,screen,difference,min,max,
    in,out,atop,xor_,mask,stencil,copy,average,divide,exclusion,
    geometric,hard_light,overlay,soft_light,conjoint_over,disjoint_over,matte,
    color_burn,color_dodge,hypot
};
inline constexpr std::array<const char*,30> merge_names{{
    "over","under","plus","minus","from","multiply","screen","difference","min","max",
    "in","out","atop","xor","mask","stencil","copy","average","divide","exclusion",
    "geometric","hard-light","overlay","soft-light","conjoint-over","disjoint-over","matte",
    "color-burn","color-dodge","hypot"
}};
static_assert(unsigned(Merge::hypot)+1==merge_names.size());
constexpr const char* merge_name(Merge m) noexcept {
    return unsigned(m)<merge_names.size()?merge_names[unsigned(m)]:"over";
}
constexpr std::optional<Merge> parse_merge(std::string_view name) noexcept {
    for(unsigned i=0;i<merge_names.size();++i)if(name==merge_names[i])return Merge(i);
    return std::nullopt;
}
// The source, fused point stages and terminal flag occupy bits 0..20.
constexpr int merge_dispatch(int op,Merge m) noexcept {
    return op | (int(m)<<21);
}
#define RM_MERGE_FN inline
#define RM_MERGE_SQRT std::sqrt
#else
#define RM_MERGE_FN
#define RM_MERGE_SQRT sqrt
#endif

// Shared by Slang CPU, Vulkan and the C++ differential oracle. A is the
// foreground and B the backdrop. Preserve signed, scene-linear channels
// until the chosen storage format or the display conversion rounds them.
// https://learn.foundry.com/nuke/content/comp_environment/merging/merge_operations.html
RM_MERGE_FN float merge_color(int mode,float x,float y) {
    switch(mode) {
        case 2: return x+y;
        case 3: return x-y;
        case 4: return y-x;
        case 5: return x<0.f && y<0.f ? x : x*y;
        case 6: return x>1.f && y>1.f ? (x>y?x:y) : x+y-x*y;
        case 7: return x>y ? x-y : y-x;
        case 8: return x<y ? x : y;
        case 9: return x>y ? x : y;
        case 17: return (x+y)*.5f;
        case 18: return y==0.f || (x<0.f && y<0.f) ? 0.f : x/y;
        case 19: return x+y-2.f*x*y;
        case 20: return x>0.f && y>0.f ? 2.f*x*y/(x+y) : 0.f;
        case 21: return x<.5f ? 2.f*x*y : 1.f-2.f*(1.f-x)*(1.f-y);
        case 22: return y<.5f ? 2.f*x*y : 1.f-2.f*(1.f-x)*(1.f-y);
        case 23: return x*y<1.f ? y*(2.f*x+y*(1.f-x*y)) : 2.f*x*y;
        case 27: return y>=1.f ? 1.f : (x<=0.f || x+y<=1.f ? 0.f : 1.f-(1.f-y)/x);
        case 28: return y<=0.f ? 0.f : (x>=1.f || x+y>=1.f ? 1.f : y/(1.f-x));
        case 29: return RM_MERGE_SQRT(x*x+y*y);
        default: return x;
    }
}
RM_MERGE_FN float merge_channel(int mode,float x,float a,float y,float b,bool alpha) {
    switch(mode) {
        case 0: return x+y*(1.f-a);
        case 1: return x*(1.f-b)+y;
        case 10: return x*b;
        case 11: return x*(1.f-b);
        case 12: return x*b+y*(1.f-a);
        case 13: return x*(1.f-b)+y*(1.f-a);
        case 14: return y*a;
        case 15: return y*(1.f-a);
        case 16: return x;
        case 24: return a>=b || b<=0.f ? x : x+y*(1.f-a/b);
        case 25: return a+b<=1.f ? x+y : (b>0.f ? x+y*(1.f-a)/b : x);
        case 26: return alpha ? a+b*(1.f-a) : x*a+y*(1.f-a);
        default: break;
    }
    // Alpha masking for color operations. Evaluate only the overlap in
    // straight color and retain the unoccluded parts in premultiplied form.
    if(alpha)return a+b-a*b;
    if(a<=0.f)return y;
    if(b<=0.f)return x;
    return x*(1.f-b)+y*(1.f-a)+(a*b)*merge_color(mode,x/a,y/b);
}
#undef RM_MERGE_FN
#undef RM_MERGE_SQRT
#ifndef RM_MERGE_SLANG
}
#endif
