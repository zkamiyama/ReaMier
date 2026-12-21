// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_cross_blur(int2 xy,float4 center) {
    float4 a=control4(0);
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    {
        int r = int(a.x);
        float4 sum = center;
        for (int i=1;i<=r;++i) {
            float4 h = spatialLoad(xy+int2(i,0),true)+spatialLoad(xy-int2(i,0),true);
            float4 v = spatialLoad(xy+int2(0,i),true)+spatialLoad(xy-int2(0,i),true);
            sum += blend(h,v,a.y);
        }
        return blend(center,sum/float(2*r+1),a.z);
    }
    return center;
}
