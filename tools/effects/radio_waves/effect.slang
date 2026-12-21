// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_radio_waves(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float t=frac((r/a.z)*a.w-time*b.y-b.z);
        float alpha=glowLine(abs(t-.5f)*size.y*a.z/a.w,b.x*.5f)*saturate(1.f-r/a.z);
        return over(patternFX(float3(b.w,c.xy),alpha),src);
    }
}
