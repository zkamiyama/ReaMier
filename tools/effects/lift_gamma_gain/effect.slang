// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_lift_gamma_gain(int2 xy,float4 src) {
    float4 a=control4(0);
    if(src.a<=0.f) return src;
    int space=p.in_space;
    float3 v=straightFX(src);
    float3 x=float3(decodeChannel(v.r,space),decodeChannel(v.g,space),decodeChannel(v.b,space));
    {
        float3 u=gridColor(1),v2=gridColor(2);
        float3 q=x*v2+a.xyz*(1.f-x);
        x=sign(q)*pow(abs(q),1.f/u);
    }
    return patternFX(float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space)),src.a);
}
