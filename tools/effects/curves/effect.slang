// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_curves(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    if(src.a<=0.f) return src;
    int space=p.in_space;
    float3 v=straightFX(src);
    float3 x=float3(decodeChannel(v.r,space),decodeChannel(v.g,space),decodeChannel(v.b,space));
    float3 w=lumaWeights(space);
    float y=dot(w,x);
    {
        float m=min(a.y,a.z), l=min(a.x,m);
        float3 t=4.f*saturate(x);
        float3 q=l*saturate(t)+(m-l)*saturate(t-1.f)+(a.z-m)*saturate(t-2.f)+(1.f-a.z)*saturate(t-3.f);
        if(p.parameter_span.y>4)
            q=float3(stopRGB(4,x.r).r,stopRGB(4,x.g).g,stopRGB(4,x.b).b);
        x=lerp(x,q+x-saturate(x),a.w);
    }
    return patternFX(float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space)),src.a);
}
