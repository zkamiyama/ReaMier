// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_slant(int2 xy,float4 center) {
    float4 a=control4(0);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        float dx = a.x*(pos.y-size.y*a.y);
        return blend(center,spatialBilinear(float2(xy)-float2(dx,0.f),a.z!=0.f),a.w);
    }
    return center;
}
