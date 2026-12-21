// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_edge_color_extend(int2 xy,float4 src) {
    float4 a=control4(0);
    int r=int(a.x);
    float4 sum=0.f;
    float total=0.f;
    for(int j=-r;j<=r;j++) for(int i=-r;i<=r;i++) {
        int2 q=xy+int2(i,j);
        float4 tap=spatialLoad(q,true);
        float d=float(i*i+j*j),w=1.f;
        {
            w=tap.a>=a.y ? 1.f/(1.f+d) : 0.f;
        }
        sum+=tap*w; total+=w;
    }
    if(total<=0.f) return src;
    sum/=total;
    return src.a<a.y && sum.a>0.f ? patternFX(straightFX(sum),src.a):src;
}
