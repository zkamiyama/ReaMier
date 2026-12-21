// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_texturize(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    {
        float2 grad=slopeFX(xy,int(a.x),b.x>0.f);
        float n=dot(grad,dirFX(a.z));
        return float4(src.rgb*(1.f+n*a.y*a.w),src.a);
    }
}
