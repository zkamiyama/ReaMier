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
    if(id==RM_POINT_ECHO || id==RM_POINT_ACCUMULATION) outv=lerp(z,y,p.amount);
    else if(id==RM_POINT_MOTION_TRAIL) outv=z+y*(1.f-z.a)*p.amount;
    else if(id==RM_POINT_FRAME_HOLD) outv=y;
    else if(id==RM_POINT_TEMPORAL_MEDIAN) outv=clamp(z,min(x,y),max(x,y));
    else if(id==RM_POINT_TEMPORAL_DENOISE) {
        float2 d=(float2(timeY(y),timeY(z))-timeY(x))/a.z;
        float2 w=exp(-.5f*d*d);
        outv=(x+y*w.x+z*w.y)/(1.f+w.x+w.y);
    } else if(id==RM_POINT_TIME_DISPLACEMENT || id==RM_POINT_ROLLING_SHUTTER) {
        float t=id==RM_POINT_ROLLING_SHUTTER?float(xy.y)/max(1.f,p.canvas.y-1.f):saturate(timeY(x));
        if(int(floor(t*a.z+.5f))==j) outv=y;
    } else if(id==RM_POINT_FRAME_DIFFERENCE) outv=float4(abs(x.rgb-y.rgb),max(x.a,y.a));
    else if(id==RM_POINT_TEMPORAL_LUMA_KEY) outv=abs(timeY(x)-timeY(y))<=a.z?float4(0.f):x;
    else {
        float2 d=readMask(id==RM_POINT_STABILIZATION?0:(xy.y/8)*blocks.x+xy.x/8).xy;
        float2 q=float2(xy);
        if(id==RM_POINT_FLOW_INTERPOLATION)
            outv=lerp(timeSample(q-a.w*d,false),timeSample(q+(1.f-a.w)*d,true),a.w);
        else if(id==RM_POINT_STABILIZATION) {
            float2 c=readMask(0).zw;
            float2 r=q-(4.f*float2(blocks)-.5f);
            d+=c.x*r+c.y*float2(-r.y,r.x);
            outv=timeSample(q-a.w*d,false);
        }
        else if(id==RM_POINT_OPTICAL_DISTORTION) outv=timeSample(q+a.w*d,false);
        else {
            int taps=int(ceil(a.w*length(d)));
            outv=x;
            for(int k=1;k<=taps;k++) {
                float t=float(k)/float(taps);
                float shift=a.w*(id==RM_POINT_MOTION_SMEAR?t:t-.5f);
                outv=lerp(outv,timeSample(q+d*shift,false),1.f/float(k+1));
            }
        }
    }
    return j==count?lerp(x,outv,a.y):outv;
}
