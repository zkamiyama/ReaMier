// SPDX-License-Identifier: GPL-3.0-or-later

// Slope shared by adjacent Auto segments. Bound each tangent to 1.5 times
// the smaller secant so each segment has ordered Bézier control values.
float toneTangent(float a,float b) {
    if(a*b<=0.f) return 0.f;
    float h=min(abs(a),abs(b)), k=max(abs(a),abs(b));
    return sign(a)*min(2.f*h/(1.f+h/k),1.5f*h);
}
float toneCubic(float a,float b,float left,float right,float t) {
    float f=1.f-t;
    return a+(b-a)*(t*t*(3.f-2.f*t))+t*f*(f*left-t*right);
}
float toneKnot(float4 values,int i) {
    return i==4 ? 1.f : values[clamp(i,0,3)];
}
float toneFixed(float4 values,float inputValue) {
    float x=4.f*saturate(inputValue);
    int i=min(int(x),3);
    float a=toneKnot(values,i), b=toneKnot(values,i+1), d=b-a;
    float left=i>0 ? toneTangent(a-toneKnot(values,i-1),d) : d;
    float right=i<3 ? toneTangent(d,toneKnot(values,i+2)-b) : d;
    return toneCubic(a,b,left,right,x-float(i));
}

float toneStopChannel(float inputValue,int channel) {
    const int baseIndex=4, stride=6;
    int lo=0, hi=(p.parameter_span.y-baseIndex)/stride-1;
    int last=hi;
    float x=saturate(inputValue);
    while(hi-lo>1) {
        int mid=lo+(hi-lo)/2;
        if(control(baseIndex+mid*stride)<=x) lo=mid;
        else hi=mid;
    }
    int i=baseIndex+lo*stride, j=i+stride;
    int color=1+channel;
    float x0=control(i), x1=control(j), dx=x1-x0, t=(x-x0)/dx;
    float a=control(i+color), b=control(j+color);
    float u=control(i+4), v=control(i+5);
    if(u<0.f) {
        float d=(b-a)/dx;
        float left=lo>0 ? toneTangent((a-control(i-stride+color))/(x0-control(i-stride)),d) : d;
        float right=hi<last ? toneTangent(d,(control(j+stride+color)-b)/(control(j+stride)-x1)) : d;
        return toneCubic(a,b,left*dx,right*dx,t);
    }
    // Explicit Linear and the existing Smooth/Bezier stop modes keep their old meaning.
    if(u!=1.f/3.f || v!=2.f/3.f) {
        float f=1.f-t;
        t=t*(3.f*f*(f*u+t*v)+t*t);
    }
    return lerp(a,b,t);
}

float toneChannel(float inputValue,int channel) {
    int start=int(control(5+channel));
    int lo=0, hi=int(control(start))-1;
    int last=hi;
    float t=saturate(inputValue);
    while(hi-lo>1) {
        int mid=lo+(hi-lo)/2;
        if(control(start+1+2*mid)<=t) lo=mid;
        else hi=mid;
    }
    int i=start+1+2*lo, j=i+2;
    float x0=control(i), x1=control(j), dx=x1-x0;
    float y0=control(i+1), y1=control(j+1), d=(y1-y0)/dx;
    float l=lo>0 ? toneTangent((y0-control(i-1))/(x0-control(i-2)),d) : d;
    float r=hi<last ? toneTangent(d,(control(j+3)-y1)/(control(j+2)-x1)) : d;
    return toneCubic(y0,y1,l*dx,r*dx,(t-x0)/dx);
}

float4 effect_curves(int2 xy,float4 src) {
    float4 a=control4(0);
    float mode=p.parameter_span.y>4 ? control(4) : 0.f;
    bool alphaCurve=mode<=-2.f;
    if(alphaCurve && (a.w==0.f || mode==-3.f)) return src;
    if(src.a<=0.f) {
        if(!alphaCurve) return src;
        // Premultiplied zero-alpha has no recoverable color. Raised alpha reveals black.
        return float4(0.f,0.f,0.f,a.w*toneChannel(0.f,4));
    }
    int space=p.in_space;
    float3 v=straightFX(src);
    float3 x=float3(decodeChannel(v.r,space),decodeChannel(v.g,space),decodeChannel(v.b,space));
    float3 q;
    if(mode<0.f) {
        float3 master=float3(toneChannel(x.r,0),toneChannel(x.g,0),toneChannel(x.b,0));
        q=float3(toneChannel(master.r,1),toneChannel(master.g,2),toneChannel(master.b,3));
        float3 target=q+(x-saturate(x));
        if(alphaCurve) {
            // Mix the two associated RGBA results in scene-linear space, not straight RGB.
            float adjusted=toneChannel(src.a,4);
            float alpha=lerp(src.a,adjusted,a.w);
            if(alpha<=0.f) return float4(0.f);
            float3 premul=lerp(x*src.a,target*adjusted,a.w);
            float3 straight=premul/alpha;
            return patternFX(float3(encodeChannel(straight.r,space),encodeChannel(straight.g,space),
                                    encodeChannel(straight.b,space)),alpha);
        }
        x=lerp(x,target,a.w);
        return patternFX(float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space)),src.a);
    } else if(p.parameter_span.y>4) {
        q=float3(toneStopChannel(x.r,0),toneStopChannel(x.g,1),toneStopChannel(x.b,2));
    } else {
        float m=min(a.y,a.z);
        float4 values=float4(0.f,min(a.x,m),m,a.z);
        q=float3(toneFixed(values,x.r),toneFixed(values,x.g),toneFixed(values,x.b));
    }
    x=lerp(x,q+x-saturate(x),a.w);
    return patternFX(float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space)),src.a);
}
