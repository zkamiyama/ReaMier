// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_vignette(int2 xy,float4 center) {
    float4 a=control4(0);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        float d = length((uv-a.xy)*size)/min(size.x,size.y);
        center.rgb *= 1.f-a.w*smoothstep(0.f,a.z,d);
    }
    return center;
}
