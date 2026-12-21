// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_starfield(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    float2 q=pos/a.x;
    {
        q.y-=secondsFX()*a.w*dimensions().y/a.x;
        int2 cell=int2(floor(q));
        float dist=length(frac(q)-randomFX(cell,uint(a.y)));
        float v=hashFX(cell,uint(a.y)+91u)<a.z ? exp(-dist*dist*32.f):0.f;
        return over(float4(v),src);
    }
    float v=0.f,amount=a.z;
    return blend(src,float4(v,v,v,1.f),amount);
}
