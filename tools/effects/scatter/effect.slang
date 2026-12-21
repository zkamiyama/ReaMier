// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_scatter(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        uint seed=uint(a.y)+uint(int(floor(time*a.z*24.f)));
        return blend(src,sampleFX(uv+a.x*(randomFX(xy,seed)*2.f-1.f)/size,int(b.x)),a.w);
    }
}
