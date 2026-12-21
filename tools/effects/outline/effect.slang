// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_outline(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    int r=int(a.x);
    float lo=1e30f,hi=-1e30f;
    for(int j=-r;j<=r;j++) for(int i=-r;i<=r;i++) {
        int2 q=xy+int2(i,j);
        float4 tap=spatialLoad(q,true);
        float g=tap.a;
        lo=min(lo,g); hi=max(hi,g);
    }
    return over(patternFX(a.yzw,(hi-lo)*b.x),src);
}
