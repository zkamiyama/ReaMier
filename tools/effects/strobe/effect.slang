// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_strobe(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    if(frac(time*a.x+a.z)<a.y)
        return blend(src,float4(a.w,b.xy,1.f),b.z);
    return src;
}
