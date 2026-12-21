// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_sharpen(int2 xy,float4 center) {
    float4 a=control4(0);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        int2 h = int2(int(a.x),0);
        float4 low = .25f*(spatialLoad(xy+h,true)+spatialLoad(xy-h,true)
                         + spatialLoad(xy+h.yx,true)+spatialLoad(xy-h.yx,true));
        if (low.a>0.f && center.a>0.f)
            center.rgb += a.y*a.z*(center.rgb-low.rgb*(center.a/low.a));
    }
    return center;
}
