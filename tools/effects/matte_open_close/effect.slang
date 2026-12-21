// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_matte_open_close(int2 xy,float4 src) {
    float4 a=control4(0);
    int r=int(a.x);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    float4 sum=0.f,chosen=src;
    float total=0.f,lo=1e30f,hi=-1e30f;
    float4 bins[12]; int counts[12];
    for(int k=0;k<12;k++){ bins[k]=0.f; counts[k]=0; }
    for(int j=-r;j<=r;j++) for(int i=-r;i<=r;i++) {
        int2 q=xy+int2(i,j);
        float4 tap=spatialLoad(q,true);
        float d=float(i*i+j*j),w=1.f;
        {
            tap=extremeFX(q,r,a.y>0.f);
            if(a.y>0.f ? tap.a<chosen.a : tap.a>chosen.a) chosen=tap;
            if(i==-r && j==-r) chosen=tap;
        }
        float g=grayFX(tap);
        lo=min(lo,g); hi=max(hi,g);
        sum+=tap*w; total+=w;
    }
    return chosen;
}
