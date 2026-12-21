// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_bevel(int2 xy,float4 src) {
    float4 a=control4(0);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    {
        float2 d=dirFX(a.y)*a.x;
        float n=spatialBilinear(float2(xy)+d,false).a-spatialBilinear(float2(xy)-d,false).a;
        if(a.w>0.f) n=float(all(pos+d>=0.f)&&all(pos+d<size))-float(all(pos-d>=0.f)&&all(pos-d<size));
        src.rgb+=a.z*src.a*n;
        return src;
    }
}
