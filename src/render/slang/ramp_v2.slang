// SPDX-License-Identifier: GPL-3.0-or-later
// Tagged Color Ramp records are used only by the three audited effects.
// Sampling and color interpolation are shared by the renderer and CPU swatch.
float3 rampLinear709(float3 rgb,int space,bool sceneLinear) {
    if(!sceneLinear) rgb=float3(decodeChannel(rgb.r,space),decodeChannel(rgb.g,space),decodeChannel(rgb.b,space));
    if(space==4) rgb=mul(float3x3(1.70505154f,-.62179068f,-.08325840f,
       -.13025714f,1.14080269f,-.01054853f,-.02400328f,-.12896898f,1.15297175f),rgb);
    return rgb;
}
float3 rampWorking(float3 rgb,int space,bool sceneLinear) {
    if(space==4) rgb=mul(float3x3(.61309740f,.33952315f,.04737945f,
       .07019372f,.91635388f,.01345240f,.02061559f,.10956977f,.86981463f),rgb);
    if(!sceneLinear) rgb=float3(encodeChannel(rgb.r,space),encodeChannel(rgb.g,space),encodeChannel(rgb.b,space));
    return rgb;
}
float3 rampLab(float3 rgb) {
    float3 lms=mul(float3x3(.4122214708f,.5363325363f,.0514459929f,
        .2119034982f,.6806995451f,.1073969566f,.0883024619f,.2817188376f,.6299787005f),rgb);
    lms=sign(lms)*pow(abs(lms),float3(1.f/3.f));
    return mul(float3x3(.2104542553f,.7936177850f,-.0040720468f,
        1.9779984951f,-2.4285922050f,.4505937099f,.0259040371f,.7827717662f,-.8086757660f),lms);
}
float3 rampRGB(float3 lab) {
    float3 lms=mul(float3x3(1.f,.3963377774f,.2158037573f,1.f,-.1055613458f,-.0638541728f,
                               1.f,-.0894841775f,-1.2914855480f),lab);
    return mul(float3x3(4.0767416621f,-3.3077115913f,.2309699292f,
        -1.2684380046f,2.6097574011f,-.3413193965f,-.0041960863f,-.7034186147f,1.7076147010f),lms*lms*lms);
}
float3 rampOKLCH(float3 a,float3 b,float t,int space,bool sceneLinear) {
    a=rampLab(rampLinear709(a,space,sceneLinear));
    b=rampLab(rampLinear709(b,space,sceneLinear));
    float c0=length(a.yz), c1=length(b.yz);
    float h0=c0>1e-6f ? atan2(a.z,a.y) : 0.f;
    float h1=c1>1e-6f ? atan2(b.z,b.y) : h0;
    if(c0<=1e-6f) h0=h1;
    float tau=6.28318530718f;
    float h=h0+t*(h1-h0-tau*floor((h1-h0+.5f*tau)/tau));
    float c=lerp(c0,c1,t);
    return rampWorking(rampRGB(float3(lerp(a.x,b.x,t),c*cos(h),c*sin(h))),space,sceneLinear);
}
float3 rampV2(float inputValue,int space,bool sceneLinear) {
    const int base=13, stride=7; // 11 public controls + negative tag and packed stop count
    int lo=0,hi=int(control(12))-1;
    float x=saturate(inputValue);
    while(hi-lo>1) {
        int m=lo+(hi-lo)/2;
        if(control(base+m*stride)<=x) lo=m; else hi=m;
    }
    int i=base+lo*stride,j=base+hi*stride;
    float4 a=control4(i), b=control4(j);
    float t=(x-a.x)/(b.x-a.x);
    if(t<=0.f) return a.yzw;
    if(t>=1.f) return b.yzw;
    int basis=int(control(i+4));
    if(basis==1) return a.yzw;
    if(basis==2) {
        float u=control(i+5), v=control(i+6);
        if(u!=1.f/3.f || v!=2.f/3.f) {
            float r=1.f-t;
            t=t*(3.f*r*(r*u+t*v)+t*t);
        }
    }
    return control(11)==-2.f ? rampOKLCH(a.yzw,b.yzw,t,space,sceneLinear) : lerp(a.yzw,b.yzw,t);
}

