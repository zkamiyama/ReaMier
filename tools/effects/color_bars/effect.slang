// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_color_bars(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        int mask=7-int(uv.x*8.f);
        return blend(src,float4(float(mask&1),float((mask>>1)&1),float((mask>>2)&1),1.f),a.x);
    }
}
