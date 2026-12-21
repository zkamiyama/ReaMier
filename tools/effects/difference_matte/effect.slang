// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_difference_matte(int2 xy,float4 src) {
    float4 a=control4(0);
    float3 x=straightFX(src),w=lumaWeights(p.in_space);
    {
        float4 ref=mapFX(xy,a.x>0.f);
        return src*smoothstep(a.y,a.y+a.z,length(x-straightFX(ref)));
    }
}
