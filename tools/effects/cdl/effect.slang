// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_cdl(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 c=control4(8);
    if(src.a<=0.f) return src;
    int space=p.in_space;
    float3 v=straightFX(src);
    float3 x=float3(decodeChannel(v.r,space),decodeChannel(v.g,space),decodeChannel(v.b,space));
    float3 w=lumaWeights(space);
    {
        float3 u=gridColor(1),v2=gridColor(2);
        float3 q=x*a.xyz+u;
        x=sign(q)*pow(abs(q),v2);
        x=lerp(float3(dot(x,w)),x,c.y);
    }
    return patternFX(float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space)),src.a);
}
