// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_threads(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float2 q=turn(pos/size.y,b.x*tauFX/360.f)*a.x;
        float phase=q.y+noiseFX(float2(q.x,time*a.z),uint(a.y))*2.f;
        float dist=abs(frac(phase)-.5f)*size.y/a.x;
        return over(patternFX(b.yzw,glowLine(dist,a.w*.5f)),src);
    }
}
