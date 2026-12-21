// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_false_color(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    if(src.a<=0.f) return src;
    int space=p.in_space;
    float3 v=straightFX(src);
    float3 x=float3(decodeChannel(v.r,space),decodeChannel(v.g,space),decodeChannel(v.b,space));
    float3 w=lumaWeights(space);
    float y=dot(w,x);
    {
        float t=saturate((y-a.x)/a.y)*4.f;
        x=lerp(x,p.parameter_span.y>3 ? stopRGB(3,t*.25f) : saturate(1.5f-abs(t-float3(3,2,1))),a.z);
    }
    return patternFX(float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space)),src.a);
}
