// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_chroma_key(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float3 x=straightFX(src),w=lumaWeights(p.in_space);
    return src*smoothstep(a.w,a.w+b.x,length(x-a.xyz));
}
