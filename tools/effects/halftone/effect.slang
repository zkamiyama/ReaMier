// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_halftone(int2 xy,float4 src) {
    float4 a=control4(0);
    int r=int(a.x);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        float d=length(frac(turn(pos,a.y*tauFX/360.f)/a.x)-.5f);
        float y=dot(straightFX(src),lumaWeights(p.in_space));
        return patternFX(float3(step(d,.56f*sqrt(saturate(y)))),src.a);
    }
}
