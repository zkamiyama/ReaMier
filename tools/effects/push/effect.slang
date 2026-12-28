// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_push(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float t=a.x,soft=a.y;
    float4 dst=a.z>0.f?mapFX(xy,true):float4(0.f);
    if(t<=0.f) return src;
    if(t>=1.f) return dst;
    float2 dir=(a.w>0.f?float2(0,1):float2(1,0));
    dir/=max(abs(dir.x),abs(dir.y));
    float2 q=uv-dir*t;
    // Extend the incoming edge into the overlap instead of wrapping it.
    if(a.z>0.f) dst=mapFX(int2((q+dir)*size),true);
    if(soft<=0.f) return all(q>=0.f)&&all(q<1.f) ? sampleFX(q,1) : dst;
    // Only soften the moving boundary. Stationary frame edges stay opaque.
    float2 distance=lerp(1.f-q,q,step(float2(0.f),dir));
    float width=min(.5f*soft,min(t,1.f-t));
    float2 weight=smoothstep(float2(-width),float2(width),distance);
    if(abs(dir.x)<1e-6f) weight.x=1.f;
    if(abs(dir.y)<1e-6f) weight.y=1.f;
    return blend(dst,sampleFX(q,0),min(weight.x,weight.y));
}
