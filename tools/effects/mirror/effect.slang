// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_mirror(int2 xy,float4 center) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        float2 normal=dirFX(b.y);
        float dx=dot(pos-size*float2(a.x,b.x),normal);
        float d = a.y==0.f ? dx : -dx;
        if (d>0.f) {
            float mix = a.z>0.f ? smoothstep(0.f,a.z,d) : 1.f;
            return blend(center,sampleFX(uv-2.f*dx*normal/size,int(b.z)),mix*a.w);
        }
    }
    return center;
}
