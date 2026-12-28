// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_color_dip(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float t=a.x,soft=a.y;
    float4 dst=a.z>0.f?mapFX(xy,true):float4(0.f);
    if(t<=0.f) return src;
    if(t>=1.f) return dst;
    {
        float4 color=float4(a.w,b.xy,1.f);
        float u=1.f-abs(2.f*t-1.f);
        float eased=lerp(u,smoothstep(0.f,1.f,u),soft);
        return blend(t<.5f?src:dst,color,eased);
    }
}
