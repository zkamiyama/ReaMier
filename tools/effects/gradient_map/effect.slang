// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_gradient_map(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 c=control4(8);
    if(src.a<=0.f) return src;
    int space=p.in_space;
    float3 v=straightFX(src);
    float3 x=float3(decodeChannel(v.r,space),decodeChannel(v.g,space),decodeChannel(v.b,space));
    float3 w=lumaWeights(space);
    float y=dot(w,x);
    {
        float3 mid=gridColor(1);
        float3 q=y<c.y ? lerp(a.xyz,mid,saturate(y/c.y)) : lerp(mid,gridColor(2),saturate((y-c.y)/(1.f-c.y)));
        if(p.parameter_span.y>11) q=control(11)<0.f ? rampV2(y,space,true) : stopRGB(11,y);
        x=lerp(x,q,c.z);
    }
    return patternFX(float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space)),src.a);
}
