// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_venetian_blinds(int2 xy,float4 center) {
    float4 a=control4(0);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        float angle = tau*a.z/360.f;
        float t = dot(pos,float2(cos(angle),sin(angle)))/a.x+a.w/360.f;
        if (frac(t)<a.y) return 0.f;
    }
    return center;
}
