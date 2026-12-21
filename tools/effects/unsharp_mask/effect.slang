// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_unsharp_mask(int2 xy,float4 center) {
    float4 a=control4(0);
    {
        if (center.a<=0.f) return center;
        float4 low = spatialAverage(xy,int(a.x),int(a.x),a.w==0.f,0.f);
        if (low.a<=0.f) return center;
        float3 residual = center.rgb-low.rgb*(center.a/low.a);
        residual = select(abs(residual)>=a.z*center.a,residual,float3(0.f));
        return float4(center.rgb+residual*a.y,center.a);
    }
}
