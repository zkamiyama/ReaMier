// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_pixel_sort(int2 xy,float4 src) {
    float4 a=control4(0);
    int r=int(a.x);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        int start=xy.x/r*r,n=min(r,int(p.canvas.x)-start);
        float4 items[32];
        for(int k=0;k<32;++k) items[k]=0.f;
        for(int i=0;i<n;++i) {
            float4 v=spatialLoad(int2(start+i,xy.y),true);
            int j=i;
            while(j>0) {
                float4 prior=items[j-1];
                if(a.y>0.f ? grayFX(prior)>=grayFX(v) : grayFX(prior)<=grayFX(v)) break;
                items[j]=prior; j--;
            }
            items[j]=v;
        }
        return items[xy.x-start];
    }
}
