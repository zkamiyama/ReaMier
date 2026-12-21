// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_oil_paint(int2 xy,float4 src) {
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
            int k=min(int(a.y)-1,int(saturate(grayFX(tap))*a.y));
            bins[k]+=tap; counts[k]++;
        }
        float g=grayFX(tap);
        lo=min(lo,g); hi=max(hi,g);
        sum+=tap*w; total+=w;
    }
    {
        int best=0;
        for(int k=1;k<int(a.y);k++) if(counts[k]>counts[best]) best=k;
        return bins[best]/float(max(1,counts[best]));
    }
}
