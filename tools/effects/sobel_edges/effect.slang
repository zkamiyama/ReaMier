// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_sobel_edges(int2 xy,float4 center) {
    float4 a=control4(0);
    {
        float value = clamp(spatialSobel(xy,a.z==0.f)*a.x,0.f,1.f);
        return blend(center,float4(float3(value*center.a),center.a),a.y);
    }
}
