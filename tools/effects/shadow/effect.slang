// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_shadow(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float4 c=control4(8);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        float2 delta=b.w>0.f ? (uv-c.xy)*a.x : dirFX(a.y)*a.x;
        float alpha=spatialAverage(xy-int2(floor(delta+.5f)),int(a.z),int(a.z),false,0.f).a;
        return over(src,patternFX(b.xyz,alpha*a.w));
    }
}
