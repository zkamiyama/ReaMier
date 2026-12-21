// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_gradient_wipe(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float t=a.x,soft=a.y;
    float4 dst=a.z>0.f?mapFX(xy,true):float4(0.f);
    if(t<=0.f) return src;
    if(t>=1.f) return dst;
    float u=0.f;
    {
        u=rangeFX(grayFX(a.z>0.f?dst:src),a.w,b.x);
        if(b.y>0.f) u=1.f-u;
    }
    float k=soft>0.f?smoothstep(u-soft,u+soft,t*(1.f+2.f*soft)-soft):step(u,t);
    return blend(src,dst,k);
}

float4 gradient_gradient_wipe(float4 src,float4 other,float4 maskValue,float4 a,float2 extra) {
    float4 dst=extra.y>0.f ? other : float4(0.f);
    float u=rangeFX(grayFX(maskValue),a.z,a.w);
    if(extra.x>0.f) u=1.f-u;
    float t=a.x,soft=a.y;
    float k=t<=0.f ? 0.f : t>=1.f ? 1.f :
        soft>0.f ? smoothstep(u-soft,u+soft,t*(1.f+2.f*soft)-soft) : step(u,t);
    return blend(src,dst,k);
}
