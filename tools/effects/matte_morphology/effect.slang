// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_matte_morphology(int2 xy,float4 center) {
    float4 a=control4(0);
    {
        int radius = int(a.x);
        float4 selected = center;
        float low = center.a;
        for (int y=-radius;y<=radius;++y) {
            for (int x=-radius;x<=radius;++x) {
                float4 tap = spatialLoad(xy+int2(x,y),a.z==0.f);
                low = min(low,tap.a);
                if (tap.a>selected.a) selected=tap;
            }
        }
        if (a.y==0.f) return selected;
        return center.a>0.f ? center*(low/center.a) : center;
    }
}
