// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_glow(int2 xy,float4 center) {
    float4 a=control4(0);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        int r = int(a.x);
        float3 sum = 0.f;
        for (int j=-r;j<=r;++j)
            for (int i=-r;i<=r;++i) {
                float4 tap = spatialLoad(xy+int2(i,j),true);
                sum += max(tap.rgb-a.z*tap.a,0.f);
            }
        center.rgb += sum*(a.y/float((2*r+1)*(2*r+1)));
    }
    return center;
}
