// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_radial_wipe(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float t=a.x,soft=a.y;
    float4 dst=a.z>0.f?mapFX(xy,true):float4(0.f);
    if(t<=0.f) return src;
    if(t>=1.f) return dst;
    float u=0.f;
    {
        u=frac(phaseFX((uv-float2(a.w,b.x))*size)/tauFX-b.y/360.f+.5f);
    }
    float k=soft>0.f?smoothstep(u-soft,u+soft,t*(1.f+2.f*soft)-soft):step(u,t);
    return blend(src,dst,k);
}
