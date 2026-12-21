// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_directional_blur(int2 xy,float4 center) {
    float4 a=control4(0);
    {
        int radius = int(a.x);
        if (radius==0) return center;
        float angle = a.y*.01745329251994329577f;
        float2 slope = float2(cos(angle),sin(angle));
        float4 sum = 0.f;
        for (int i=-radius;i<=radius;++i)
            sum += spatialBilinear(float2(xy)+slope*float(i),a.z==0.f);
        return sum/float(2*radius+1);
    }
}
