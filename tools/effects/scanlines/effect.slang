// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_scanlines(int2 xy,float4 center) {
    float4 a=control4(0);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        center.rgb *= 1.f-a.y*(.5f+.5f*cos(tau*(pos.y/a.x+a.z/360.f)));
    }
    return center;
}
