// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_despill(int2 xy,float4 src) {
    float4 a=control4(0);
    float3 x=straightFX(src),w=lumaWeights(p.in_space);
    {
        float3 axis=a.xyz-dot(a.xyz,w);
        float k=max(0.f,dot(x-dot(x,w),axis))/max(dot(axis,axis),1e-6f);
        return patternFX(x-a.w*axis*k,src.a);
    }
}
