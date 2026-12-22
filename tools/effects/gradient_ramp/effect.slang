// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_gradient_ramp(int2 xy,float4 center) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        float angle = tau*a.x/360.f;
        float2 axis = float2(cos(angle),sin(angle));
        float t = dot(pos-.5f*size,axis)/dot(size,abs(axis));
        if(c.z>0.f) center.a=1.f;
        float u=saturate(.5f+(t-a.y)/a.z);
        float3 ramp=p.parameter_span.y>11 ? (control(11)<0.f ? rampV2(u,p.in_space,false) : stopRGB(11,u)) : lerp(b.xyz,float3(b.w,c.xy),u);
        center.rgb=lerp(center.rgb,center.a*ramp,a.w);
    }
    return center;
}
