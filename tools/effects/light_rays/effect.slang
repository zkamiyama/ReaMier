// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_light_rays(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 e=float2(control(12),control(13));
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    {
        float3 sum=0.f;
        for(int j=1;j<=int(b.x);++j) {
            float4 tap=spatialBilinear(float2(xy)-d*(float(j)*a.w/b.x),true);
            sum+=b.y==0.f ? float3(grayFX(tap)) : tap.rgb;
        }
        src.rgb+=sum*a.z/b.x;
        return src;
    }
}
