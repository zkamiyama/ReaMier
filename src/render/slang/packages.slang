// Generated from tools/effects by generate_point_effects.py
#include "../../../tools/effects/black_and_white/effect.slang"
#include "../../../tools/effects/channel_gamma/effect.slang"
#include "../../../tools/effects/channel_swizzle/effect.slang"
#include "../../../tools/effects/color_balance/effect.slang"
#include "../../../tools/effects/color_offset/effect.slang"
#include "../../../tools/effects/color_replace/effect.slang"
#include "../../../tools/effects/contrast/effect.slang"
#include "../../../tools/effects/exposure/effect.slang"
#include "../../../tools/effects/fill/effect.slang"
#include "../../../tools/effects/hue_rotate/effect.slang"
#include "../../../tools/effects/invert/effect.slang"
// SPDX-License-Identifier: GPL-3.0-or-later
float4 overlay_invert(float4 displayPixel,float4 stage,int2 xy) {
    if(stage.a<=0.f) return displayPixel;
    float3 v=stage.rgb/stage.a;
    return float4(abs(2.f*v-1.f),1.f);
}
#include "../../../tools/effects/leave_color/effect.slang"
#include "../../../tools/effects/levels/effect.slang"
#include "../../../tools/effects/monochrome/effect.slang"
#include "../../../tools/effects/photo_filter/effect.slang"
#include "../../../tools/effects/posterize/effect.slang"
#include "../../../tools/effects/rgb_gain/effect.slang"
#include "../../../tools/effects/saturation/effect.slang"
#include "../../../tools/effects/solarize/effect.slang"
#include "../../../tools/effects/three_tone/effect.slang"
#include "../../../tools/effects/threshold/effect.slang"
#include "../../../tools/effects/tint/effect.slang"
#include "../../../tools/effects/vibrance/effect.slang"
float3 packagePoint(int id,float3 x,float4 a,float4 b,float alpha,float3 w) {
    if(id==31) return effect_black_and_white(x,a,b,alpha,w);
    if(id==30) return effect_channel_gamma(x,a,b,alpha,w);
    if(id==9) return effect_channel_swizzle(x,a,b,alpha,w);
    if(id==27) return effect_color_balance(x,a,b,alpha,w);
    if(id==24) return effect_color_offset(x,a,b,alpha,w);
    if(id==22) return effect_color_replace(x,a,b,alpha,w);
    if(id==2) return effect_contrast(x,a,b,alpha,w);
    if(id==1) return effect_exposure(x,a,b,alpha,w);
    if(id==20) return effect_fill(x,a,b,alpha,w);
    if(id==5) return effect_hue_rotate(x,a,b,alpha,w);
    if(id==8) return effect_invert(x,a,b,alpha,w);
    if(id==23) return effect_leave_color(x,a,b,alpha,w);
    if(id==3) return effect_levels(x,a,b,alpha,w);
    if(id==21) return effect_monochrome(x,a,b,alpha,w);
    if(id==26) return effect_photo_filter(x,a,b,alpha,w);
    if(id==11) return effect_posterize(x,a,b,alpha,w);
    if(id==6) return effect_rgb_gain(x,a,b,alpha,w);
    if(id==4) return effect_saturation(x,a,b,alpha,w);
    if(id==29) return effect_solarize(x,a,b,alpha,w);
    if(id==28) return effect_three_tone(x,a,b,alpha,w);
    if(id==10) return effect_threshold(x,a,b,alpha,w);
    if(id==7) return effect_tint(x,a,b,alpha,w);
    if(id==25) return effect_vibrance(x,a,b,alpha,w);
    return x;
}
float4 packageOverlay(int id,float4 shown,float4 stage,int2 xy) {
    if(id==8) return overlay_invert(shown,stage,xy);
    return shown;
}
