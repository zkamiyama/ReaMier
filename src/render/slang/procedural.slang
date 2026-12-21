// SPDX-License-Identifier: GPL-3.0-or-later
// Coordinates are global pixel centres or normalized to the complete frame.
// All randomness is a pure function of the requested time, position and seed.
static const float tauFX=6.28318530718f;
float secondsFX() { return float(p.source_size.x)*.001f; }
float2 dimensions() { return float2(p.canvas.x,p.bounds.y); }
float2 turn(float2 v,float angle) {
    float c=cos(angle),s=sin(angle);
    return float2(c*v.x-s*v.y,s*v.x+c*v.y);
}
float2 dirFX(float deg) { return turn(float2(1,0),deg*tauFX/360.f); }
float signedFloor(float x) { return x<0.f ? min(x,-.000001f) : max(x,.000001f); }
float phaseFX(float2 q) { return dot(q,q)<1e-12f ? 0.f : atan2(q.y,q.x); }
float hashFX(int2 q,uint seed) {
    return .5f+.5f*grain(uint(q.x)*1597334677u ^ uint(q.y)*3812015801u ^ seed*2798796415u);
}
float2 randomFX(int2 q,uint seed) { return float2(hashFX(q,seed),hashFX(q,seed+37u)); }
float noiseFX(float2 q,uint seed) {
    int2 i=int2(floor(q));
    float2 f=frac(q);
    f=f*f*(3.f-2.f*f);
    return lerp(lerp(hashFX(i,seed),hashFX(i+int2(1,0),seed),f.x),
                lerp(hashFX(i+int2(0,1),seed),hashFX(i+1,seed),f.x),f.y);
}
float fractalFX(float2 q,int octaves,float evolution,uint seed,int mode,float persistence) {
    float sum=0.f,total=0.f,weight=1.f;
    for(int i=0;i<octaves;++i) {
        float t=noiseFX(q+float2(.43f,.71f)*evolution,seed+uint(i));
        if(mode>0) t=abs(2.f*t-1.f);
        if(mode==2) t=1.f-t;
        sum+=weight*t; total+=weight; weight*=persistence;
        q=float2(q.x*1.6f-q.y*1.2f,q.x*1.2f+q.y*1.6f);
        evolution*=1.3f;
    }
    return sum/max(total,.00001f);
}
float2 cellsFX(float2 pos,uint seed,float time) {
    float best=10.f,next=10.f;
    int2 cell=int2(floor(pos));
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x) {
        int2 n=cell+int2(x,y);
        float2 point=float2(n)+.5f+.45f*sin(randomFX(n,seed)*tauFX+time);
        float d=length(pos-point);
        next=min(next,max(d,best)); best=min(best,d);
    }
    return float2(best,next-best);
}
float4 edgeFX(int2 q,int mode) {
    int2 size=int2(dimensions());
    if(mode>=2) {
        int2 period=mode==2 ? size : 2*size;
        q=(q%period+period)%period;
        if(mode==3) q=min(q,period-1-q);
    }
    return spatialLoad(q,mode==0);
}
float4 sampleFX(float2 uv,int mode) {
    float2 q=clamp(uv,-1000.f,1000.f)*dimensions()-.5f;
    int2 i=int2(floor(q)); float2 t=frac(q);
    return blend(blend(edgeFX(i,mode),edgeFX(i+int2(1,0),mode),t.x),
                 blend(edgeFX(i+int2(0,1),mode),edgeFX(i+1,mode),t.x),t.y);
}
float4 mapFX(int2 xy,bool externalMap) {
    if(!externalMap) return spatialLoad(xy,true);
    xy=clamp(xy,int2(0),int2(dimensions())-1);
    int row=xy.y-p.bounds.x;
    if(row<0 || row>=int(p.canvas.y)) return 0.f;
    return readB(row*int(p.canvas.x)+xy.x);
}
float grayFX(float4 c) { return dot(c.rgb,lumaWeights(p.in_space)); }
float2 slopeFX(int2 xy,int r,bool ext) {
    int2 d=int2(r,0);
    return float2(grayFX(mapFX(xy+d,ext))-grayFX(mapFX(xy-d,ext)),
                  grayFX(mapFX(xy+d.yx,ext))-grayFX(mapFX(xy-d.yx,ext)));
}
float segmentFX(float2 pos,float2 a,float2 b) {
    float2 v=b-a;
    return length(pos-a-v*saturate(dot(pos-a,v)/max(dot(v,v),.00001f)));
}
float4 patternFX(float3 color,float alpha) { return float4(color*alpha,alpha); }
