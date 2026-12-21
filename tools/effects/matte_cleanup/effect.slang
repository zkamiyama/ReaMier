// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_matte_cleanup(int2 xy,float4 src) {
    float4 a=control4(0);
    float3 x=straightFX(src),w=lumaWeights(p.in_space);
    return patternFX(x,rangeFX(src.a,a.x,a.y));
}
