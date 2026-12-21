// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_weather(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float2 q=turn((pos-.5f*size)/size.y,b.x*tauFX/360.f)*a.x;
        if(b.y==2.f) q*=exp(-frac(time*a.y)*2.f);
        else q.y-=time*a.y;
        int2 cell=int2(floor(q));
        float2 delta=(frac(q)-.2f-.6f*randomFX(cell,uint(a.z)))*size.y/a.x;
        if(b.y==0.f) delta.y*=.13f;
        float f=glowLine(length(delta),a.w*.5f);
        if(b.y==2.f) f=exp(-length(delta)/a.w);
        return over(patternFX(float3(b.zw,c.x),f),src);
    }
}
