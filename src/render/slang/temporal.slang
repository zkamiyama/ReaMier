// SPDX-License-Identifier: GPL-3.0-or-later
float timeY(float4 v){return dot(v.rgb,float3(.2126f,.7152f,.0722f));}
int timeIndex(int2 q) {
    int2 size=int2(p.canvas);
    q=clamp(q,int2(0),size-1);
    return q.y*size.x+q.x;
}
float4 timeTap(int2 q,bool otherFrame){
    int i=timeIndex(q);
    return otherFrame?readB(i):readA(i);
}
float4 timeSample(float2 q,bool otherFrame){
    int2 u=int2(floor(q));
    float2 f=frac(q);
    return lerp(lerp(timeTap(u,otherFrame),timeTap(u+int2(1,0),otherFrame),f.x),
                lerp(timeTap(u+int2(0,1),otherFrame),timeTap(u+1,otherFrame),f.x),f.y);
}
float2 timeVector(int2 xy) {
    return readMask((xy.y/8)*((int(p.canvas.x)+7)/8)+xy.x/8).xy;
}
float4 timeBlur(int2 xy,float4 x,float amount,bool forwardOnly) {
    float2 d=timeVector(xy);
    int taps=int(ceil(amount*length(d)));
    float4 result=x;
    for(int k=1;k<=taps;k++) {
        float t=float(k)/float(taps);
        float shift=amount*(forwardOnly?t:t-.5f);
        result=lerp(result,timeSample(float2(xy)+d*shift,false),1.f/float(k+1));
    }
    return result;
}
#include "time_packages.slang"
float4 timePass(int2 xy,int i) {
    int id=p.bounds.w;
    float4 a=p.color;
    int2 blocks=(int2(p.canvas)+7)/8;
    int n=blocks.x*blocks.y;
    if(p.bounds.z==1) {
        if(i>=n) return 0.f;
        int2 origin=8*int2(i%blocks.x,i/blocks.x);
        int r=int(a.z);
        int2 best=int2(0);
        float low=1e35f;
        for(int y=-r;y<=r;y++) for(int x=-r;x<=r;x++) {
            float cost=0.f;
            for(int v=0;v<8;v+=2) for(int u=0;u<8;u+=2) {
                int2 q=origin+int2(u,v);
                if(all(q<int2(p.canvas)))
                    cost+=abs(timeY(readA(timeIndex(q)))-timeY(readB(timeIndex(q+int2(x,y)))));
            }
            if(cost<low || (cost==low && x*x+y*y<best.x*best.x+best.y*best.y)){
                best=int2(x,y); low=cost;
            }
        }
        return float4(float2(best),low,1.f);
    }
    if(p.bounds.z==3) {
        if(i!=0) return 0.f;
        // Centered block coordinates make translation orthogonal to scale and rotation.
        float2 shift=0.f,coeff=0.f;
        float moment=0.f;
        for(int j=0;j<n;j++) {
            float2 r=8.f*float2(j%blocks.x,j/blocks.x)-4.f*float2(blocks-1);
            float2 d=readMask(j).xy;
            shift+=d;
            moment+=dot(r,r);
            coeff+=float2(dot(r,d),r.x*d.y-r.y*d.x);
        }
        return float4(shift/float(n),coeff/max(moment,1.f));
    }
    if(p.bounds.z==2) {
        if(i!=0) return 0.f;
        int hx[17],hy[17];
        for(int k=0;k<17;k++){hx[k]=0;hy[k]=0;}
        for(int j=0;j<n;j++){
            int2 d=int2(readMask(j).xy)+8;
            hx[d.x]++;hy[d.y]++;
        }
        int2 m=int2(-8),sum=int2(0);
        for(int k=0;k<17;k++){
            sum+=int2(hx[k],hy[k]);
            if(sum.x<=n/2)m.x++;
            if(sum.y<=n/2)m.y++;
        }
        return float4(float2(m),0.f,0.f);
    }
    float4 x=readA(i),y=readB(i),z=readMask(i),outv=z;
    int j=p.bounds.x,count=p.bounds.y;
    outv=packageTime(id,xy,x,y,z,a);
    return j==count?lerp(x,outv,a.y):outv;
}
