// SPDX-License-Identifier: GPL-3.0-or-later
float gradientRampEdge(float u,int edges) {
    if(edges==1) return u-floor(u); // Integers start the next tile, even below zero.
    if(edges==2) {
        float halfU=.5f*u;
        float x=halfU-floor(halfU);
        return 2.f*min(x,1.f-x); // Even integer -> 0, odd integer -> 1.
    }
    return saturate(u);
}

float4 effect_gradient_ramp(int2 xy,float4 center) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float tau = 6.28318530718f;
    {
        float angle = tau*a.x/360.f;
        float2 axis = float2(cos(angle),sin(angle));
        float t = dot(pos-.5f*size,axis)/dot(size,abs(axis));
        // Process-local option word v1; the following stop payload is unchanged.
        int options=int(c.z);
        if((options&1)!=0) center.a=1.f;
        float u=gradientRampEdge(.5f+(t-a.y)/a.z,options>>1);
        float3 ramp=p.parameter_span.y>11 ? (control(11)<0.f ? rampV2(u,p.in_space,false) : stopRGB(11,u)) : lerp(b.xyz,float3(b.w,c.xy),u);
        center.rgb=lerp(center.rgb,center.a*ramp,a.w);
    }
    return center;
}
