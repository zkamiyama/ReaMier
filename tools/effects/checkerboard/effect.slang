// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_checkerboard(int2 xy,float4 center) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        float2 cell = floor((pos-a.yz)/float2(a.x,b.x));
        float value = 2.f*frac((cell.x+cell.y)*.5f);
        if(c.w>0.f) center.a=1.f;
        center.rgb=lerp(center.rgb,lerp(b.yzw,c.xyz,value)*center.a,a.w);
    }
    return center;
}
