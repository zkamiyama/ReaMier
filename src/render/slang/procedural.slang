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
float4 shadeFX(int2 xy,float4 src,int id,float4 a,float4 b,float4 c) {
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float time=secondsFX();
    if(id==RM_POINT_FRACTAL_NOISE) {
        float n=fractalFX(pos*a.x/size.y,int(a.y),a.z+time*a.w,uint(b.x),int(b.y),b.z);
        return blend(src,float4(n,n,n,1.f),b.w);
    }
    if(id==RM_POINT_DUST_REMOVAL) {
        int2 d=int2(int(a.x),0);
        float4 avg=.25f*(spatialLoad(xy+d,true)+spatialLoad(xy-d,true)+
                          spatialLoad(xy+d.yx,true)+spatialLoad(xy-d.yx,true));
        return abs(grayFX(avg)-grayFX(src))>a.y ? blend(src,avg,a.z) : src;
    }
    if(id==RM_POINT_ROUGH_EDGES) {
        float2 q=pos*a.y/size.y+(a.z+a.w*time);
        float2 offset=float2(noiseFX(q,uint(b.x)),noiseFX(q,uint(b.x)+1u))*2.f-1.f;
        return blend(src,spatialBilinear(float2(xy)+a.x*offset,false),b.y);
    }
    if(id==RM_POINT_SCATTER) {
        uint seed=uint(a.y)+uint(int(floor(time*a.z*24.f)));
        return blend(src,sampleFX(uv+a.x*(randomFX(xy,seed)*2.f-1.f)/size,int(b.x)),a.w);
    }
    if(id==RM_POINT_SURFACE_LIGHTING || id==RM_POINT_TEXTURIZE) {
        bool surface=id==RM_POINT_SURFACE_LIGHTING;
        float2 grad=slopeFX(xy,int(a.x),(surface?b.z:b.x)>0.f);
        float n=dot(grad,dirFX(a.z));
        if(!surface) return float4(src.rgb*(1.f+n*a.y*a.w),src.a);
        float4 lit=spatialBilinear(float2(xy)+grad*b.x*(a.w==2.f?2.f:1.f),true);
        float spec=pow(saturate(.5f+.5f*n),a.w==1.f?4.f:12.f);
        lit.rgb+=lit.a*a.y*(spec+n*.3f);
        return blend(src,lit,b.y);
    }
    if(id==RM_POINT_COLOR_SMOOTH || id==RM_POINT_CARTOON) {
        float4 avg=spatialAverage(xy,int(a.x),int(a.x),true,0.f);
        if(avg.a>0.f) avg.rgb=floor(avg.rgb/avg.a*(a.y-1.f)+.500001f)*avg.a/(a.y-1.f);
        if(id==RM_POINT_CARTOON) avg.rgb*=1.f-saturate(spatialSobel(xy,true)*a.z);
        return blend(src,avg,id==RM_POINT_CARTOON?a.w:a.z);
    }
    if(id==RM_POINT_FILM_BURN) {
        float d=fractalFX(uv*a.y,4,0.f,uint(a.z),0,.5f)-lerp(-a.w,1.f+a.w,a.x);
        src.rgb+=src.a*float3(2.f,.45f,.05f)*(1.f-smoothstep(0.f,a.w,abs(d)));
        return src*smoothstep(-a.w,0.f,d);
    }
    if(id==RM_POINT_BLOCK_REVEAL)
        return hashFX(int2(floor(uv*a.x)),uint(a.z))<a.y ? src : float4(0.f);
    if(id==RM_POINT_RGB_THRESHOLD) {
        src.rgb=lerp(src.rgb,step(a.xyz*src.a,src.rgb)*src.a,a.w);
        return src;
    }
    if(id==RM_POINT_BRUSH_STROKES) {
        float2 dir=dirFX(a.y+35.f*grain(uint(xy.x/5+xy.y/5*7919)+uint(a.z)));
        float4 sum=0.f;
        for(int j=-int(a.x);j<=int(a.x);++j) sum+=spatialBilinear(float2(xy)+dir*float(j),true);
        return blend(src,sum/(2.f*a.x+1.f),a.w);
    }
    if(id==RM_POINT_BEVEL) {
        float2 d=dirFX(a.y)*a.x;
        float n=spatialBilinear(float2(xy)+d,false).a-spatialBilinear(float2(xy)-d,false).a;
        if(a.w>0.f) n=float(all(pos+d>=0.f)&&all(pos+d<size))-float(all(pos-d>=0.f)&&all(pos-d<size));
        src.rgb+=a.z*src.a*n;
        return src;
    }
    if(id==RM_POINT_SHADOW) {
        float2 delta=b.w>0.f ? (uv-c.xy)*a.x : dirFX(a.y)*a.x;
        float alpha=spatialAverage(xy-int2(floor(delta+.5f)),int(a.z),int(a.z),false,0.f).a;
        return over(src,patternFX(b.xyz,alpha*a.w));
    }
    if(id==RM_POINT_STROBE && frac(time*a.x+a.z)<a.y)
        return blend(src,float4(a.w,b.xy,1.f),b.z);
    return src;
}
