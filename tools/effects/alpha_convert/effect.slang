// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_alpha_convert(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    if(src.a<=0.f) return src;
    return float4(a.x>0.f ? src.rgb*src.a : src.rgb/src.a,src.a);
}
