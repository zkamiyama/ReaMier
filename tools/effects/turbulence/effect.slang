// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_turbulence(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    float2 q=pos/a.x;
    float v=0.f,amount=a.z;
    {
        v=fractalFX(q,int(a.z),secondsFX()*a.w,uint(a.y),1,.5f); amount=b.x;
    }
    return blend(src,float4(v,v,v,1.f),amount);
}
