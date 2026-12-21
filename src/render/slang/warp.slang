// SPDX-License-Identifier: GPL-3.0-or-later
float detFX(float2 a,float2 b) { return a.x*b.y-a.y*b.x; }
// Map the unit square to a quadrilateral, or solve its inverse at the output pixel.
float2 pinFX(float2 uv,float4 a,float4 b,bool forward) {
    float2 dx=a.zw-b.xy,dy=b.zw-b.xy,diff=a.xy-a.zw+b.xy-b.zw;
    float det=signedFloor(detFX(dx,dy));
    float2 g=float2(detFX(diff,dy),detFX(dx,diff))/det;
    float2 u=a.zw*(1.f+g.x)-a.xy,v=b.zw*(1.f+g.y)-a.xy;
    if(!forward) return (a.xy+u*uv.x+v*uv.y)/signedFloor(1.f+dot(g,uv));
    u-=uv*g.x; v-=uv*g.y;
    return float2(detFX(uv-a.xy,v),detFX(u,uv-a.xy))/signedFloor(detFX(u,v));
}
float cubicFX(float t,float a,float b) { return 3.f*t*(1.f-t)*lerp(a,b,t); }
float4 warpFX(int2 xy,float4 src,int id,float4 a,float4 b,float4 c) {
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    if(id==RM_POINT_CORNER_PIN) {
        q=pinFX(uv,a,b,c.x==0.f); edge=int(c.y);
    } else if(id==RM_POINT_POLAR_COORDINATES) {
        float phase=a.w/360.f;
        if(b.x==0.f) q=float2(frac(phaseFX(d)/tauFX+.5f-phase),r/a.z);
        else q=a.xy+dirFX((uv.x+phase-.5f)*360.f)*uv.y*a.z*size.y/size;
        mix=b.y; edge=int(b.z);
    } else if(id==RM_POINT_OFFSET) {
        q-=a.xy; edge=2;
    } else if(id==RM_POINT_LENS) {
        float t=saturate(r/a.z);
        float f=(1.f-t)*(1.f-t);
        if(b.x==1.f) f=sqrt(max(0.f,1.f-t*t));
        if(b.x==2.f) f=1.f-smoothstep(.95f,1.f,t);
        if(b.x==3.f) f=-min(16.f,r*r/(a.z*a.z));
        q-=(uv-a.xy)*a.w*f;
        edge=int(b.y);
    } else if(id==RM_POINT_TWIRL) {
        q=a.xy+turn(d,-a.w*tauFX/360.f*saturate(1.f-r/a.z))*size.y/size;
        edge=int(b.x);
    } else if(id==RM_POINT_WARP) {
        float t=uv.x*2.f-1.f;
        float f=a.y==1.f ? sin(t*tauFX+a.z*tauFX) : (1.f-t*t);
        q.y+=a.x*.4f*f*(a.y==2.f ? (uv.y-.5f)*2.f : 1.f);
        edge=int(a.w);
    } else if(id==RM_POINT_BEND) {
        float2 axis=(a.zw-a.xy)*size,rel=pos-a.xy*size;
        float t=saturate(dot(rel,axis)/max(dot(axis,axis),.001f));
        q=a.xy+turn(rel,-b.x*t*t*tauFX/360.f)/size; edge=int(b.y);
    } else if(id==RM_POINT_SPLIT) {
        float2 axis=dirFX(a.z);
        float side=dot(d*size.y,axis);
        if(abs(side)<b.x*.5f) return 0.f;
        q-=axis*sign(side)*(a.w+b.x*.5f)/size; edge=int(b.y);
    } else if(id==RM_POINT_RIPPLE) {
        float t=r/a.z;
        float wave=sin((t*b.z-b.x*time+b.y)*tauFX)*exp(-t*b.w*5.f);
        q+=d/max(r,.00001f)*wave*a.w/size;
        edge=int(c.x);
    } else if(id==RM_POINT_TURBULENT_DISPLACE) {
        float2 z=pos*a.x/size.y;
        float2 n=float2(fractalFX(z,int(a.y),a.z+time*a.w,uint(b.x),0,.5f),
                        fractalFX(z,int(a.y),a.z+time*a.w,uint(b.x)+1u,0,.5f));
        q+=(n*2.f-1.f)*b.y/size; edge=int(b.z);
    } else if(id==RM_POINT_DISPLACEMENT_MAP) {
        float4 map=mapFX(xy,a.z>0.f);
        if(map.a>0.f) {
            float3 rgb=map.rgb/map.a;
            float y=dot(rgb,lumaWeights(p.in_space));
            float2 channels=float2(swizzleChannel(rgb,map.a,y,int(b.x)),swizzleChannel(rgb,map.a,y,int(b.y)));
            q+=(channels*2.f-1.f)*a.xy/size;
        }
        edge=int(a.w);
    } else if(id==RM_POINT_FLOW) {
        float2 rel=uv-a.zw;
        q+=b.y*((uv-a.xy)*exp(-r*r/(b.x*b.x))-rel*exp(-dot(rel,rel)/(b.x*b.x)));
        edge=int(b.z);
    } else if(id==RM_POINT_SMEAR) {
        float dist=segmentFX(pos,a.xy*size,a.zw*size);
        q-=(a.zw-a.xy)*(1.f-smoothstep(0.f,b.x*size.y,dist));
        edge=int(b.y);
    } else if(id==RM_POINT_TILE) {
        q=turn((uv-.5f)*size,b.y*tauFX/360.f)/size*a.xy+.5f+a.zw;
        edge=b.x==1.f ? 3 : 2;
        if(b.x==2.f) {
            float2 spacing=float2(1.f,1.73205081f);
            float2 u=(frac(q/spacing+.5f)-.5f)*spacing,v=(frac(q/spacing)-.5f)*spacing;
            q=.5f+.85f*(dot(u,u)<dot(v,v)?u:v);
        }
    } else if(id==RM_POINT_KALEIDOSCOPE) {
        float wedge=tauFX/a.z;
        float phi=abs(frac((phaseFX(d)+a.w*tauFX/360.f)/wedge+.5f)-.5f)*wedge;
        q=.5f+turn(float2(r*b.x/6.f,0),phi)*size.y/size; edge=3;
    } else if(id==RM_POINT_GRID_DISPLACE) {
        q+=sin(floor(uv.yx*a.x)+tauFX*(a.z+time*a.w))*a.y/size; edge=int(b.x);
    } else if(id==RM_POINT_BEZIER_WARP) {
        q.x-=lerp(cubicFX(uv.y,b.x,b.y),cubicFX(uv.y,b.z,b.w),uv.x);
        q.y-=lerp(cubicFX(uv.x,a.x,a.y),cubicFX(uv.x,a.z,a.w),uv.y);
        edge=int(c.x);
    } else if(id==RM_POINT_PAGE_CURL) {
        float2 axis=dirFX(a.z);
        float span=dot(abs(axis),size);
        float t=dot(pos-.5f*size,axis)/span+a.x-.5f;
        if(a.x>=1.f || t>a.y) return 0.f;
        if(t>0.f) {
            float u=saturate(t/a.y);
            float arc=atan2(u,sqrt(max(0.f,1.f-u*u)));
            q+=axis*(arc*a.y-t)*span/size;
            light=.4f+.6f*cos(arc);
        }
        edge=1;
    } else if(id==RM_POINT_SURFACE_PROJECTION) {
        float2 z=d/a.z;
        float3 n=float3(z,sqrt(max(0.f,1.f-dot(z,z))));
        if(a.w==0.f && length(z)>1.f) return 0.f;
        if(a.w==1.f) {
            if(any(abs(z)>1.f)) return 0.f;
            n.z=sqrt(max(0.f,1.f-z.x*z.x));
        }
        float yaw=b.x*tauFX/360.f,pitch=b.y*tauFX/360.f;
        if(a.w==2.f || a.w==3.f) {
            // Orthographic ray against the rotated box or a perspective plane.
            float3 ro=float3(z,3.f),rd=float3(z*b.z*.2f,-1.f);
            ro.xy-=3.f*rd.xy;
            ro.xz=turn(ro.xz,yaw); ro.yz=turn(ro.yz,pitch);
            rd.xz=turn(rd.xz,yaw); rd.yz=turn(rd.yz,pitch);
            float3 inv=1.f/float3(signedFloor(rd.x),signedFloor(rd.y),signedFloor(rd.z));
            float3 lo=(-1.f-ro)*inv,hi=(1.f-ro)*inv;
            float3 nearT=min(lo,hi),farT=max(lo,hi);
            float t=max(nearT.x,max(nearT.y,nearT.z));
            if(a.w==3.f) t=-ro.z*inv.z;
            else if(t>min(farT.x,min(farT.y,farT.z))) return 0.f;
            float3 hit=ro+t*rd;
            q=hit.xy;
            if(a.w==2.f && t==nearT.x) { q=hit.zy; light=1.f-b.w*.5f; }
            if(a.w==2.f && t==nearT.y) { q=hit.xz; light=1.f-b.w*.75f; }
            q=.5f+.5f*q; edge=1;
        } else {
            light=1.f-b.w*(1.f-n.z);
            n.xz=turn(n.xz,yaw); n.yz=turn(n.yz,pitch);
            q=float2(frac(.5f+phaseFX(n.zx)/tauFX),.5f+(a.w==0.f?asin(clamp(n.y,-1.f,1.f))*2.f/tauFX:n.y*.5f));
        }
    }
    float4 outColor=sampleFX(q,edge);
    outColor.rgb*=light;
    return blend(src,outColor,mix);
}
