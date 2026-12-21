// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_emboss(int2 xy,float4 center) {
    float4 a=control4(0);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        int2 delta = int2(int(a.x));
        float3 diff = spatialLoad(xy+delta,true).rgb-spatialLoad(xy-delta,true).rgb;
        center.rgb = a.z*center.a+a.y*lerp(float3(dot(diff,lumaWeights(p.in_space))),diff,a.w);
    }
    return center;
}
