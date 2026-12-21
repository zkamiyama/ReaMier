// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_laplacian(int2 xy,float4 src) {
    float4 a=control4(0);
    int r=int(a.x);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        int2 d=int2(1,0);
        float4 q=4.f*src-spatialLoad(xy+d,true)-spatialLoad(xy-d,true)-spatialLoad(xy+d.yx,true)-spatialLoad(xy-d.yx,true);
        return float4(abs(q.rgb)*a.x,src.a);
    }
}
