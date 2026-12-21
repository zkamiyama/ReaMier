// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_dither(int2 xy,float4 src) {
    float4 a=control4(0);
    int r=int(a.x);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        float3 v=floor(straightFX(src)*(a.x-1.f)+hashFX(xy,uint(a.y)))/(a.x-1.f);
        return patternFX(v,src.a);
    }
}
