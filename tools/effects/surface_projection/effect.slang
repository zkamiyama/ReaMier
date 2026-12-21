// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_surface_projection(int2 xy,float4 src) {
    float4 a=control4(0);
    float4 b=control4(4);
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 q=uv, d=(uv-a.xy)*size/size.y;
    float r=length(d),time=secondsFX(),mix=1.f,light=1.f;
    int edge=0;
    {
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
