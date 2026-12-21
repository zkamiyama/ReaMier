// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_fractal_noise(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        float n=fractalFX(pos*a.x/size.y,int(a.y),a.z+time*a.w,uint(b.x),int(b.y),b.z);
        return blend(src,float4(n,n,n,1.f),b.w);
    }
}
