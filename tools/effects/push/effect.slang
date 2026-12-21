// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_push(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float t=a.x,soft=a.y;
    float4 dst=a.z>0.f?mapFX(xy,true):float4(0.f);
    if(t<=0.f) return src;
    if(t>=1.f) return dst;
    float u=0.f;
    {
        float2 dir=(a.w>0.f?float2(0,1):float2(1,0));
        dir/=max(abs(dir.x),abs(dir.y));
        float2 q=uv-dir*t;
        if(all(q>=0.f)&&all(q<1.f)) return sampleFX(q,1);
        if(a.z>0.f) return mapFX(int2((q+dir)*size),true);
        return dst;
    }
    float k=soft>0.f?smoothstep(u-soft,u+soft,t*(1.f+2.f*soft)-soft):step(u,t);
    return blend(src,dst,k);
}
