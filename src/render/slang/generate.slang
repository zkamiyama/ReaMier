// SPDX-License-Identifier: GPL-3.0-or-later
float glowLine(float d,float width) {
    return 1.f-smoothstep(max(0.f,width-.5f),width+.5f,d);
}
float boltFX(float2 pos,float2 start,float2 end,float width,uint seed,float time,float amount) {
    float2 axis=end-start;
    float len=max(length(axis),.01f);
    float2 v=(pos-start)/len;
    float t=dot(v,axis)/len;
    float offset=fractalFX(float2(t*9.f,0.f),5,time,seed,0,.52f)-.5f;
    float d=abs(detFX(v,axis)-offset*len*amount*(1.f-abs(2.f*t-1.f)));
    return t<0.f || t>1.f ? 0.f : glowLine(d,width*.5f)+.4f*exp(-d/width);
}
float digitFX(float2 q,int digit) {
    const int masks[11]={63,6,91,79,102,109,125,7,127,111,64};
    int bits=masks[clamp(digit,0,10)];
    float2 d=abs(q-.5f);
    int line=q.y<.25f ? 1 : q.y>.75f ? 8 : 64;
    int side=q.x<.5f ? (q.y<.5f?32:16) : (q.y<.5f?2:4);
    bool h=d.x<.36f && (bits&line)!=0 && min(d.y,abs(d.y-.42f))<.041f;
    bool v=d.y<.42f && (bits&side)!=0 && abs(d.x-.36f)<.065f;
    return h || v ? 1.f : 0.f;
}
float captionTap(int2 xy,int2 size) {
    if(any(xy<0) || any(xy>=size)) return 0.f;
    int i=xy.y*size.x+xy.x;
    uint word=uint(control(10+i/3));
    return float((word>>(8*(i%3)))&255u)/255.f;
}
float readoutFX(float2 pos,float4 a,float h) {
    if(p.parameter_span.y>10) {
        int2 size=int2(control(8),control(9));
        float2 uv=(pos-a.zw*dimensions())*(float(size.y)/h)-.5f;
        int2 base=int2(floor(uv));
        float2 f=frac(uv);
        return lerp(lerp(captionTap(base,size),captionTap(base+int2(1,0),size),f.x),
                    lerp(captionTap(base+int2(0,1),size),captionTap(base+1,size),f.x),f.y);
    }
    float2 q=(pos-a.zw*dimensions())/float2(.62f*h,h);
    int col=int(floor(q.x));
    if(q.y<0.f || q.y>=1.f || col<0 || col>10) return 0.f;
    q.x=frac(q.x);
    if(a.x>0.f) {
        if(col==0) return a.y<0.f ? digitFX(q,10) : 0.f;
        if(col>6) return 0.f;
        int value=abs(int(a.y));
        for(int i=col;i<6;++i) value/=10;
        return digitFX(q,value%10);
    }
    if(col%3==2) return abs(q.x-.5f)<.08f && abs(abs(q.y-.5f)-.2f)<.05f ? 1.f : 0.f;
    int fps=max(1,int(round(float(p.source_size.y)*.001f)));
    int frames=int(round(abs(secondsFX())*float(p.source_size.y)*.001f));
    int sec=frames/fps;
    int n=col<2 ? sec/3600 : col<5 ? (sec/60)%60 : col<8 ? sec%60 : frames%fps;
    return digitFX(q,(col%3==0 ? n/10 : n)%10);
}
float4 generateFX(int2 xy,float4 src,int id,float4 a,float4 b,float4 c,float2 e) {
    float2 size=dimensions(),pos=float2(xy)+.5f,uv=pos/size;
    float2 d=pos-size*a.xy;
    float time=secondsFX(),r=length(d)/size.y;
    if(id==RM_POINT_FOUR_COLOR_GRADIENT) {
        uv=pow(uv,float2(control(13),control(14)));
        float3 top=lerp(a.xyz,float3(a.w,b.xy),uv.x);
        float3 bottom=lerp(float3(b.zw,c.x),c.yzw,uv.x);
        return blend(src,float4(lerp(top,bottom,uv.y),1.f),e.x);
    }
    if(id==RM_POINT_CELL_PATTERN) {
        float2 cell=cellsFX(pos*a.x/size.y,uint(a.y),time*a.z+a.w);
        float value=b.x==1.f ? exp(-cell.y*24.f) : b.x==2.f ? cell.x : 1.f-saturate(cell.x);
        return float4(value,value,value,1.f);
    }
    if(id==RM_POINT_FRACTAL) {
        float2 z=d*3.f/(size.y*a.z);
        float2 constant=b.xy;
        if(a.w==0.f) { constant=z-float2(.5f,0.f); z=0.f; }
        int j=0;
        for(;j<int(b.z) && dot(z,z)<4.f;++j) z=float2(z.x*z.x-z.y*z.y,2.f*z.x*z.y)+constant;
        float t=float(j)/b.z;
        return float4(j==int(b.z)?float3(0.f):.5f+.5f*cos(float3(0,2,4)+t*20.f),1.f);
    }
    if(id==RM_POINT_ELLIPSE) {
        float2 radii=a.zw*size;
        float sd=(length(d/radii)-1.f)*min(radii.x,radii.y);
        float alpha=b.y==0.f ? glowLine(abs(sd),b.x*.5f) : 1.f-smoothstep(-.5f,.5f,sd);
        return over(patternFX(float3(b.zw,c.x),alpha),src);
    }
    if(id==RM_POINT_BEAM) {
        float dist=segmentFX(pos,a.xy*size,a.zw*size);
        float2 axis=(a.zw-a.xy)*size;
        float2 profile=float2(1.f);
        float3 tint=b.yzw;
        if(p.parameter_span.y>9)
            tint=stopSample(9,8,dot(pos-a.xy*size,axis)/max(dot(axis,axis),1e-12f),profile);
        float width=b.x*profile.x;
        if(width<=0.f) return src;
        float alpha=glowLine(dist,width*.5f);
        return over(float4(tint*(alpha+c.x*exp(-dist/width)),alpha)*profile.y,src);
    }
    if(id==RM_POINT_RADIO_WAVES) {
        float t=frac((r/a.z)*a.w-time*b.y-b.z);
        float alpha=glowLine(abs(t-.5f)*size.y*a.z/a.w,b.x*.5f)*saturate(1.f-r/a.z);
        return over(patternFX(float3(b.w,c.xy),alpha),src);
    }
    if(id==RM_POINT_THREADS) {
        float2 q=turn(pos/size.y,b.x*tauFX/360.f)*a.x;
        float phase=q.y+noiseFX(float2(q.x,time*a.z),uint(a.y))*2.f;
        float dist=abs(frac(phase)-.5f)*size.y/a.x;
        return over(patternFX(b.yzw,glowLine(dist,a.w*.5f)),src);
    }
    if(id==RM_POINT_EDGE_LIGHT) {
        float2 grad=slopeFX(xy,int(a.x),false);
        float phase=phaseFX(uv-.5f)+tauFX*(b.y+time*b.z);
        src.rgb+=a.yzw*length(grad)*b.x*(.6f+.4f*cos(phase));
        return src;
    }
    if(id==RM_POINT_LENS_FLARE) {
        float f=exp(-r*12.f/a.w)+exp(-abs(d.y)*.8f-r*3.f);
        float2 axis=(a.xy-.5f)*size;
        if(p.parameter_span.y>7) {
            float3 light=float3(f);
            for(int i=7;i<p.parameter_span.y;i+=6) {
                float3 ghost=control4(i).xyz;
                float g=length(d+axis*ghost.x)/size.y;
                light+=control4(i+3).xyz*ghost.z*exp(-abs(g-ghost.y*a.w)*180.f);
            }
            src.rgb+=b.xyz*a.z*light;
            return src;
        }
        for(int j=1;j<=5;++j) {
            float g=length(d+axis*(.4f*float(j)))/size.y;
            f+=.18f*exp(-abs(g-.06f*a.w*float(j))*180.f);
        }
        src.rgb+=b.xyz*a.z*f;
        return src;
    }
    if(id==RM_POINT_LIGHT_SWEEP) {
        float t=abs(dot(d,dirFX(a.z)))/a.w;
        src.rgb+=b.yzw*b.x*exp(-t*t);
        return src;
    }
    if(id==RM_POINT_LIGHT_RAYS) {
        float3 sum=0.f;
        for(int j=1;j<=int(b.x);++j) {
            float4 tap=spatialBilinear(float2(xy)-d*(float(j)*a.w/b.x),true);
            sum+=b.y==0.f ? float3(grayFX(tap)) : tap.rgb;
        }
        src.rgb+=sum*a.z/b.x;
        return src;
    }
    if(id==RM_POINT_SPOTLIGHT) {
        float mask=1.f-smoothstep(1.f-a.w,1.f,r/a.z);
        src.rgb*=.2f+mask*b.x*b.yzw*2.f;
        return src;
    }
    if(id==RM_POINT_LIGHTNING) {
        float2 start=a.xy*size,end=a.zw*size;
        float t=time*b.z;
        float value=boltFX(pos,start,end,b.x,uint(b.y),t,b.w);
        for(int i=1;i<=int(c.x);++i) {
            float2 h=randomFX(int2(i,1),uint(b.y));
            float s=h.x;
            float2 axis=end-start;
            float f=fractalFX(float2(s*9.f,0.f),5,t,uint(b.y),0,.52f)-.5f;
            float2 root=lerp(start,end,s)+float2(-axis.y,axis.x)*f*b.w*(1.f-abs(2.f*s-1.f));
            value+=.6f*boltFX(pos,root,root+turn(axis,(h.y-.5f)*3.f)*.27f,b.x*.4f,uint(b.y)+uint(i),t,b.w);
        }
        src.rgb+=c.yzw*value;
        return src;
    }
    if(id==RM_POINT_CAUSTICS) {
        float2 cell=cellsFX(pos*a.x/size.y,uint(a.w),time*a.y+a.z);
        src.rgb+=b.yzw*b.x*exp(-cell.y*14.f);
        return src;
    }
    if(id==RM_POINT_RAINDROPS) {
        float2 q=pos*a.x/size.y;
        int2 cell=int2(floor(q));
        float2 delta=frac(q)-.5f;
        float age=frac(time*a.y+hashFX(cell,uint(a.z)));
        float t=length(delta);
        float amp=sin((t-age*.5f)*42.f)*saturate(1.f-t*2.f)*(1.f-age);
        return spatialBilinear(float2(xy)+delta*amp*a.w*4.f,true);
    }
    if(id==RM_POINT_PARTICLES) {
        float value=0.f;
        float3 tintSum=float3(0.f);
        for(int i=0;i<int(a.z);++i) {
            float2 h=randomFX(int2(i,0),uint(a.w));
            float age=frac(time*b.x/c.w+h.x);
            float2 delta=turn(float2(0.f,-1.f),h.y*tauFX)*b.z*age*c.w;
            delta.y+=b.y*age*age*c.w*c.w*.5f;
            float2 diff=d-delta*size.y;
            float2 profile=float2(1.f,1.f-age);
            float3 tint=c.xyz;
            if(p.parameter_span.y>13) tint=stopSample(13,8,age,profile);
            float width=b.w*profile.x;
            if(width<=0.f) continue;
            float t=length(diff)/width;
            float f=glowLine(length(diff),width);
            if(e.x==1.f) f=1.f/(1.f+t*t);
            if(e.x==2.f) f=glowLine(abs(t-1.f)*width,1.f);
            if(e.x==3.f) f=exp(-min(abs(diff.x),abs(diff.y))-.25f*t);
            value+=f*profile.y;
            tintSum+=tint*(f*profile.y);
        }
        float3 color=value>0.f && p.parameter_span.y>13 ? tintSum/max(value,1e-20f) : c.xyz;
        if(e.x==1.f) value=smoothstep(.36f,.6f,value);
        return over(patternFX(color,saturate(value)),src);
    }
    if(id==RM_POINT_WEATHER) {
        float2 q=turn((pos-.5f*size)/size.y,b.x*tauFX/360.f)*a.x;
        if(b.y==2.f) q*=exp(-frac(time*a.y)*2.f);
        else q.y-=time*a.y;
        int2 cell=int2(floor(q));
        float2 delta=(frac(q)-.2f-.6f*randomFX(cell,uint(a.z)))*size.y/a.x;
        if(b.y==0.f) delta.y*=.13f;
        float f=glowLine(length(delta),a.w*.5f);
        if(b.y==2.f) f=exp(-length(delta)/a.w);
        return over(patternFX(float3(b.zw,c.x),f),src);
    }
    if(id==RM_POINT_IMAGE_TILES) {
        float2 q=uv*a.x;
        int2 cell=int2(floor(q));
        float2 rel=frac(q)-.5f;
        float2 h=randomFX(cell,uint(a.z));
        if(a.w==0.f) {
            float rad=length(rel)*2.f;
            if(rad>1.f) return 0.f;
            float4 ball=sampleFX((float2(cell)+.5f)/a.x,0);
            ball.rgb*=sqrt(max(0.f,1.f-rad*rad));
            return ball;
        }
        if(a.w==1.f) {
            float4 piece=0.f;
            for(int j=-1;j<=1;++j) for(int i=-1;i<=1;++i) {
                int2 n=cell+int2(i,j);
                float2 shift=(randomFX(n,uint(a.z))-.5f)*a.y*1.8f;
                float2 local=turn(q-float2(n)-.5f-shift,b.x*a.y*tauFX/360.f);
                if(all(abs(local)<.5f)) piece=sampleFX((float2(n)+.5f+local)/a.x,1);
            }
            return piece;
        }
        rel.x/=signedFloor(cos(a.y*tauFX*(h.x+.5f)));
        if(abs(rel.x)>.5f) return 0.f;
        return sampleFX((float2(cell)+.5f+rel)/a.x,0);
    }
    if(id==RM_POINT_HAIR) {
        float angle=a.w+sin(time*b.x+noiseFX(pos*a.x/size.y,uint(a.y))*6.f)*40.f;
        float2 delta=dirFX(angle)*a.z;
        float n=hashFX(int2(floor(pos/float2(2,4))),uint(a.y));
        return spatialBilinear(float2(xy)+delta*n,true);
    }
    if(id==RM_POINT_AUDIO_DISPLAY) {
        int bands=p.parameter_span.y-6;
        float index=uv.x*float(bands-1);
        int i=min(bands-2,int(index));
        float val=lerp(control(6+i),control(7+i),frac(index));
        int column=min(bands-1,int(uv.x*float(bands)));
        float f=a.x==0.f ? glowLine(abs(uv.y-.5f+val*a.y)*size.y,a.z*.5f)
                          : float(1.f-uv.y<=abs(control(6+column))*a.y);
        return over(patternFX(float3(a.w,b.xy),f),src);
    }
    if(id==RM_POINT_READOUT) return over(patternFX(b.yzw,readoutFX(pos,a,b.x)),src);
    return src;
}
