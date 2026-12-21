// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_color_shift(int2 xy,float4 center) {
    float4 a=control4(0);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        float3 rgb;
        for (int i=0;i<3;++i) {
            float4 tap = spatialBilinear(float2(xy)+float2(a[i],0.f),true);
            rgb[i] = tap.a>0.f ? tap[i]*center.a/tap.a : 0.f;
        }
        if (center.a>0.f) center.rgb = lerp(center.rgb,rgb,a.w);
    }
    return center;
}
