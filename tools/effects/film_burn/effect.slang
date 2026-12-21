// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_film_burn(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        float d=fractalFX(uv*a.y,4,0.f,uint(a.z),0,.5f)-lerp(-a.w,1.f+a.w,a.x);
        src.rgb+=src.a*float3(2.f,.45f,.05f)*(1.f-smoothstep(0.f,a.w,abs(d)));
        return src*smoothstep(-a.w,0.f,d);
    }
}
