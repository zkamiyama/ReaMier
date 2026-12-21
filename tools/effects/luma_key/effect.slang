// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_luma_key(int2 xy,float4 src) {
    float4 a=control4(0);
    float3 x=straightFX(src),w=lumaWeights(p.in_space);
    {
        float key=smoothstep(a.x,a.x+a.y,dot(x,w));
        return src*(a.z>0.f?1.f-key:key);
    }
}
