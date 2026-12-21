// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_hair(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float angle=a.w+sin(time*b.x+noiseFX(pos*a.x/size.y,uint(a.y))*6.f)*40.f;
        float2 delta=dirFX(angle)*a.z;
        float n=hashFX(int2(floor(pos/float2(2,4))),uint(a.y));
        return spatialBilinear(float2(xy)+delta*n,true);
    }
}
