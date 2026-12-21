// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_rough_edges(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        float2 q=pos*a.y/size.y+(a.z+a.w*time);
        float2 offset=float2(noiseFX(q,uint(b.x)),noiseFX(q,uint(b.x)+1u))*2.f-1.f;
        return blend(src,spatialBilinear(float2(xy)+a.x*offset,false),b.y);
    }
}
