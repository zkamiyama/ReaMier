// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_ellipse(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float2 radii=a.zw*size;
        float sd=(length(d/radii)-1.f)*min(radii.x,radii.y);
        float alpha=b.y==0.f ? glowLine(abs(sd),b.x*.5f) : 1.f-smoothstep(-.5f,.5f,sd);
        return over(patternFX(float3(b.zw,c.x),alpha),src);
    }
}
