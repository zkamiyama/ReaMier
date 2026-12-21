// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_bilateral_blur(int2 xy,float4 src) {
    float4 a=control4(0);
    int r=int(a.x);
    float4 sum=0.f;
    float total=0.f;
    for(int j=-r;j<=r;j++) for(int i=-r;i<=r;i++) {
        int2 q=xy+int2(i,j);
        float4 tap=spatialLoad(q,true);
        float d=float(i*i+j*j),w=1.f;
        {
            float3 diff=straightFX(tap)-straightFX(src);
            w=exp(-.5f*(d/(a.z*a.z)+dot(diff,diff)/(a.y*a.y)));
        }
        sum+=tap*w; total+=w;
    }
    if(total<=0.f) return src;
    sum/=total;
    float3 v=straightFX(src),m=straightFX(sum);
    return sum;
}
