// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_kuwahara(int2 xy,float4 src) {
    float4 a=control4(0);
    int r=int(a.x);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    {
        float4 best=src;
        float low=1e30f;
        for(int k=0;k<4;k++) {
            float4 sum=0.f; float sq=0.f;
            int2 dir=int2(k%2==0?1:-1,k<2?1:-1);
            for(int j=0;j<=r;j++) for(int i=0;i<=r;i++) {
                float4 tap=spatialLoad(xy+dir*int2(i,j),true);
                sum+=tap; sq+=dot(tap.rgb,tap.rgb);
            }
            float n=float((r+1)*(r+1));
            sum/=n;
            float variance=sq/n-dot(sum.rgb,sum.rgb);
            if(variance<low-1e-6f) { best=sum; low=variance; }
        }
        return blend(src,best,a.y);
    }
}
