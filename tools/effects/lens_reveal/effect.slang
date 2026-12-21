// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_lens_reveal(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float t=a.x,soft=a.y;
    float4 dst=a.z>0.f?mapFX(xy,true):float4(0.f);
    if(t<=0.f) return src;
    if(t>=1.f) return dst;
    float u=0.f;
    {
        float2 pivot=float2(a.w,b.x);
        u=length((uv-pivot)*size)/length(max(pivot,1.f-pivot)*size);
        src=sampleFX(uv+(uv-pivot)*.3f*exp(-40.f*abs(u-t)),0);
    }
    float k=soft>0.f?smoothstep(u-soft,u+soft,t*(1.f+2.f*soft)-soft):step(u,t);
    return blend(src,dst,k);
}
