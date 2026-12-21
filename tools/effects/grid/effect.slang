// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_grid(int2 xy,float4 center) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        float2 spacing=float2(a.x,b.x);
        float2 line=frac((pos-b.yz*size)/spacing)*spacing;
        if(c.z>0.f) center.a=1.f;
        if (min(line.x,line.y)<a.y)
            center.rgb = lerp(center.rgb,float3(b.w,c.xy)*a.z*center.a,a.w);
    }
    return center;
}
