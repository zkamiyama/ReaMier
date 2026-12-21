// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_matte_open_close(int2 xy,float4 src) {
    float4 a=control4(0);
    int r=int(a.x);
    float4 chosen=src;
    for(int j=-r;j<=r;j++) for(int i=-r;i<=r;i++) {
        int2 q=xy+int2(i,j);
        float4 tap=spatialLoad(q,true);
        {
            tap=extremeFX(q,r,a.y>0.f);
            if(a.y>0.f ? tap.a<chosen.a : tap.a>chosen.a) chosen=tap;
            if(i==-r && j==-r) chosen=tap;
        }
    }
    return chosen;
}
