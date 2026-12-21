// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_radial_rays(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        float v=.5f+.5f*cos(phaseFX((uv-a.xy)*dimensions())*a.z+a.w*tauFX/360.f);
        return blend(src,float4(v,v,v,1.f),b.x);
    }
}
