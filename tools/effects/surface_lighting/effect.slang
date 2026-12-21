// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_surface_lighting(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        bool surface=true;
        float2 grad=slopeFX(xy,int(a.x),(surface?b.z:b.x)>0.f);
        float n=dot(grad,dirFX(a.z));
        if(!surface) return float4(src.rgb*(1.f+n*a.y*a.w),src.a);
        float4 lit=spatialBilinear(float2(xy)+grad*b.x*(a.w==2.f?2.f:1.f),true);
        float spec=pow(saturate(.5f+.5f*n),a.w==1.f?4.f:12.f);
        lit.rgb+=lit.a*a.y*(spec+n*.3f);
        return blend(src,lit,b.y);
    }
}
