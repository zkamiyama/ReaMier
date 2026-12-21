// SPDX-License-Identifier: GPL-3.0-or-later
float3 straightFX(float4 s) { return s.a>0.f ? s.rgb/s.a : float3(0.f); }
float rangeFX(float x,float lo,float hi) {
    return lo==hi ? step(lo,x) : saturate((x-lo)/(hi-lo));
}
float3 gridColor(int i) { return control4(3*i).xyz; }
float4 gradeFX(float4 src,int id,float4 a,float4 b,float4 c) {
    if(src.a<=0.f) return src;
    if(id==RM_POINT_ALPHA_CONVERT)
        return float4(a.x>0.f ? src.rgb*src.a : src.rgb/src.a,src.a);
    int space=p.in_space;
    float3 v=straightFX(src);
    float3 x=float3(decodeChannel(v.r,space),decodeChannel(v.g,space),decodeChannel(v.b,space));
    float3 w=lumaWeights(space);
    float y=dot(w,x);
    if(id==RM_POINT_CURVES) {
        float m=min(a.y,a.z), l=min(a.x,m);
        float3 t=4.f*saturate(x);
        float3 q=l*saturate(t)+(m-l)*saturate(t-1.f)+(a.z-m)*saturate(t-2.f)+(1.f-a.z)*saturate(t-3.f);
        if(p.parameter_span.y>4)
            q=float3(stopRGB(4,x.r).r,stopRGB(4,x.g).g,stopRGB(4,x.b).b);
        x=lerp(x,q+x-saturate(x),a.w);
    } else if(id==RM_POINT_GRADIENT_MAP) {
        float3 mid=gridColor(1);
        float3 q=y<c.y ? lerp(a.xyz,mid,saturate(y/c.y)) : lerp(mid,gridColor(2),saturate((y-c.y)/(1.f-c.y)));
        if(p.parameter_span.y>11) q=stopRGB(11,y);
        x=lerp(x,q,c.z);
    } else if(id==RM_POINT_LIFT_GAMMA_GAIN || id==RM_POINT_CDL) {
        bool cdl=id==RM_POINT_CDL;
        float3 u=gridColor(1),v2=gridColor(2);
        float3 q=cdl ? x*a.xyz+u : x*v2+a.xyz*(1.f-x);
        x=sign(q)*pow(abs(q),cdl?v2:1.f/u);
        if(cdl) x=lerp(float3(dot(x,w)),x,c.y);
    } else if(id==RM_POINT_WHITE_BALANCE) {
        x*=exp2(float3(a.x-.5f*a.y,a.y,-a.x-.5f*a.y));
    } else if(id==RM_POINT_CHANNEL_MIXER) {
        x=float3(dot(x,a.xyz),dot(x,gridColor(1)),dot(x,gridColor(2)));
    } else if(id==RM_POINT_FALSE_COLOR) {
        float t=saturate((y-a.x)/a.y)*4.f;
        x=lerp(x,p.parameter_span.y>3 ? stopRGB(3,t*.25f) : saturate(1.5f-abs(t-float3(3,2,1))),a.z);
    } else if(id==RM_POINT_LUMA_ROLL_OFF && y>a.x) {
        x*=(a.x+a.y*(1.f-exp(-(y-a.x)/a.y)))/y;
    } else if(id==RM_POINT_GAMUT_COMPRESSION) {
        float3 d=x-y;
        float r=length(d);
        if(r>a.x) x=y+d*((a.x+a.y*(r-a.x)/(a.y+r-a.x))/r);
    } else if(id==RM_POINT_SELECTIVE_COLOR) {
        x+=b.xyz*(1.f-smoothstep(0.f,a.w,length(x-a.xyz)));
    } else if(id==RM_POINT_COLOR_ADAPTATION) {
        // Bradford adaptation in XYZ, using the current RGB primaries.
        float3x3 toXYZ=float3x3(.4124564f,.3575761f,.1804375f,.2126729f,.7151522f,.072175f,.0193339f,.119192f,.9503041f);
        float3x3 fromXYZ=float3x3(3.2404542f,-1.5371385f,-.4985314f,-.969266f,1.8760108f,.041556f,.0556434f,-.2040259f,1.0572252f);
        if(space==4) {
            toXYZ=float3x3(.662454f,.134004f,.156188f,.272229f,.674082f,.05369f,-.005575f,.004061f,1.010339f);
            fromXYZ=float3x3(1.641023f,-.324803f,-.236425f,-.663663f,1.615332f,.016756f,.011722f,-.008284f,.988395f);
        }
        float3x3 cone=float3x3(.8951f,.2664f,-.1614f,-.7502f,1.7135f,.0367f,.0389f,-.0685f,1.0296f);
        float3x3 invCone=float3x3(.986993f,-.147054f,.159963f,.432305f,.51836f,.049291f,-.008529f,.040043f,.968487f);
        float3 origin=mul(cone,a.xyz);
        if(all(origin>1e-5f)) x=mul(fromXYZ,mul(invCone,mul(cone,mul(toXYZ,x))*mul(cone,gridColor(1))/origin));
    } else if(id==RM_POINT_SPLIT_TONING) {
        x+=lerp(a.xyz,gridColor(1),smoothstep(b.z-.5f,b.z+.5f,y));
    } else if(id==RM_POINT_LUMA_TO_ALPHA) {
        float t=rangeFX(y,a.x,a.y);
        return src*(a.z>0.f?1.f-t:t);
    }
    return patternFX(float3(encodeChannel(x.r,space),encodeChannel(x.g,space),encodeChannel(x.b,space)),src.a);
}

float4 extremeFX(int2 xy,int r,bool high) {
    float4 best=spatialLoad(xy,true);
    for(int j=-r;j<=r;++j) for(int i=-r;i<=r;++i) {
        float4 tap=spatialLoad(xy+int2(i,j),true);
        if(high ? tap.a>best.a : tap.a<best.a) best=tap;
    }
    return best;
}
float4 filterFX(int2 xy,float4 src,int id,float4 a,float4 b) {
    int r=int(a.x);
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    if(id==RM_POINT_RADIAL_BLUR || id==RM_POINT_ZOOM_BLUR) {
        float4 sum=0.f;
        float2 d=(uv-a.xy)*dimensions();
        for(int i=0;i<int(a.w);++i) {
            float t=float(i)/(a.w-1.f);
            float2 v=id==RM_POINT_RADIAL_BLUR ? turn(d,(t-.5f)*a.z*tauFX/360.f) : d*(1.f-t*a.z);
            sum+=sampleFX(a.xy+v/dimensions(),int(b.x));
        }
        return sum/a.w;
    }
    if(id==RM_POINT_LAPLACIAN) {
        int2 d=int2(1,0);
        float4 q=4.f*src-spatialLoad(xy+d,true)-spatialLoad(xy-d,true)-spatialLoad(xy+d.yx,true)-spatialLoad(xy-d.yx,true);
        return float4(abs(q.rgb)*a.x,src.a);
    }
    if(id==RM_POINT_PIXEL_SORT) {
        int start=xy.x/r*r,n=min(r,int(p.canvas.x)-start);
        float4 items[32];
        for(int k=0;k<32;++k) items[k]=0.f;
        for(int i=0;i<n;++i) {
            float4 v=spatialLoad(int2(start+i,xy.y),true);
            int j=i;
            while(j>0) {
                float4 prior=items[j-1];
                if(a.y>0.f ? grayFX(prior)>=grayFX(v) : grayFX(prior)<=grayFX(v)) break;
                items[j]=prior; j--;
            }
            items[j]=v;
        }
        return items[xy.x-start];
    }
    if(id==RM_POINT_HALFTONE) {
        float d=length(frac(turn(pos,a.y*tauFX/360.f)/a.x)-.5f);
        float y=dot(straightFX(src),lumaWeights(p.in_space));
        return patternFX(float3(step(d,.56f*sqrt(saturate(y)))),src.a);
    }
    if(id==RM_POINT_DITHER) {
        float3 v=floor(straightFX(src)*(a.x-1.f)+hashFX(xy,uint(a.y)))/(a.x-1.f);
        return patternFX(v,src.a);
    }
    if(id==RM_POINT_KUWAHARA) {
        float4 best=src;
        float low=1e30f;
        for(int k=0;k<4;k++) {
            float4 sum=0.f; float sq=0.f;
            int2 dir=int2(k%2==0?1:-1,k<2?1:-1);
            for(int j=0;j<=r;j++) for(int i=0;i<=r;i++) {
                float4 tap=spatialLoad(xy+dir*int2(i,j),true);
                sum+=tap; sq+=dot(tap.rgb,tap.rgb);
            }
            float n=float((r+1)*(r+1));
            sum/=n;
            float variance=sq/n-dot(sum.rgb,sum.rgb);
            if(variance<low-1e-6f) { best=sum; low=variance; }
        }
        return blend(src,best,a.y);
    }
    float4 sum=0.f,chosen=src;
    float total=0.f,lo=1e30f,hi=-1e30f;
    float4 bins[12]; int counts[12];
    for(int k=0;k<12;k++){ bins[k]=0.f; counts[k]=0; }
    for(int j=-r;j<=r;j++) for(int i=-r;i<=r;i++) {
        int2 q=xy+int2(i,j);
        float4 tap=spatialLoad(q,true);
        float d=float(i*i+j*j),w=1.f;
        if(id==RM_POINT_MATTE_OPEN_CLOSE) {
            tap=extremeFX(q,r,a.y>0.f);
            if(a.y>0.f ? tap.a<chosen.a : tap.a>chosen.a) chosen=tap;
            if(i==-r && j==-r) chosen=tap;
        } else if(id==RM_POINT_OIL_PAINT) {
            int k=min(int(a.y)-1,int(saturate(grayFX(tap))*a.y));
            bins[k]+=tap; counts[k]++;
        } else if(id==RM_POINT_BILATERAL_BLUR) {
            float3 diff=straightFX(tap)-straightFX(src);
            w=exp(-.5f*(d/(a.z*a.z)+dot(diff,diff)/(a.y*a.y)));
        } else if(id==RM_POINT_BOKEH_BLUR) {
            w=d<=float(r*r)?1.f+a.y*max(0.f,grayFX(tap)):0.f;
        } else if(id==RM_POINT_EDGE_COLOR_EXTEND) {
            w=tap.a>=a.y ? 1.f/(1.f+d) : 0.f;
        }
        float g=id==RM_POINT_OUTLINE?tap.a:grayFX(tap);
        lo=min(lo,g); hi=max(hi,g);
        sum+=tap*w; total+=w;
    }
    if(id==RM_POINT_MATTE_OPEN_CLOSE) return chosen;
    if(id==RM_POINT_OIL_PAINT) {
        int best=0;
        for(int k=1;k<int(a.y);k++) if(counts[k]>counts[best]) best=k;
        return bins[best]/float(max(1,counts[best]));
    }
    if(id==RM_POINT_OUTLINE) return over(patternFX(a.yzw,(hi-lo)*b.x),src);
    if(id==RM_POINT_GRADIENT_EDGE) return blend(src,patternFX(float3(hi-lo),src.a),a.y);
    if(total<=0.f) return src;
    sum/=total;
    if(id==RM_POINT_FEATHER_MATTE) return blend(src,patternFX(straightFX(src.a>0.f?src:sum),sum.a),a.y);
    if(id==RM_POINT_EDGE_COLOR_EXTEND) return src.a<a.y && sum.a>0.f ? patternFX(straightFX(sum),src.a):src;
    float3 v=straightFX(src),m=straightFX(sum);
    if(id==RM_POINT_CHROMA_SMOOTHING)
        return patternFX(lerp(v,m+dot(v-m,lumaWeights(p.in_space)),a.y),src.a);
    if(id==RM_POINT_HIGH_PASS || id==RM_POINT_LOCAL_CONTRAST)
        return patternFX((id==RM_POINT_HIGH_PASS ? float3(.5f):v)+(v-m)*a.y,src.a);
    return sum;
}

float3 meshValue(float2 uv,int fixedCount,int components) {
    bool custom=p.parameter_span.y>fixedCount;
    int2 dims=custom ? int2(control4(fixedCount).xy) : int2(3,3);
    float2 pos=saturate(uv)*float2(dims-1);
    int2 cell=min(int2(pos),dims-2);
    float2 t=pos-float2(cell);
    int base=(custom ? fixedCount+2 : 0)+(cell.y*dims.x+cell.x)*components;
    int below=base+dims.x*components;
    float3 top=lerp(control4(base).xyz,control4(base+components).xyz,t.x);
    float3 bottom=lerp(control4(below).xyz,control4(below+components).xyz,t.x);
    return lerp(top,bottom,t.y);
}
float4 geometryFX(int2 xy,float4 src,int id,float4 a,float4 b) {
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float2 d=uv-a.xy;
    float r=length(d*size)/size.y;
    if(id==RM_POINT_CROP) return all(uv>=a.xy)&&all(uv<=1.f-a.zw)?src:float4(0.f);
    if(id==RM_POINT_PINCH) return sampleFX(uv+d*a.w*(1.f-smoothstep(0.f,a.z,r)),int(b.x));
    if(id==RM_POINT_MESH_WARP) {
        // Inverse displacement grid: no root finding or forward splat holes.
        float2 q=meshValue(uv,19,2).xy;
        return sampleFX(uv+q,int(control(18)));
    }
    if(id==RM_POINT_VECTOR_WARP) {
        float4 map=mapFX(xy,a.x>0.f);
        return sampleFX(uv+straightFX(map).xy*a.y/size,int(a.z));
    }
    if(id==RM_POINT_CHROMATIC_ABERRATION) {
        float red=straightFX(sampleFX(uv+d*a.z,int(a.w))).r;
        float blue=straightFX(sampleFX(uv-d*a.z,int(a.w))).b;
        return float4(red*src.a,src.g,blue*src.a,src.a);
    }
    if(id==RM_POINT_FISHEYE) {
        float k=r>0.f?atan(r*a.z)/(r*a.z):1.f;
        return sampleFX(a.xy+d*k,int(a.w));
    }
    int frame=int(floor(secondsFX()*a.z));
    return sampleFX(uv+(randomFX(int2(frame,0),uint(a.x))*2.f-1.f)*a.y/size,int(a.w));
}
float4 textureFX(int2 xy,float4 src,int id,float4 a,float4 b,float4 c) {
    float2 pos=float2(xy)+.5f,uv=pos/dimensions();
    if(id==RM_POINT_COLOR_BARS) {
        int mask=7-int(uv.x*8.f);
        return blend(src,float4(float(mask&1),float((mask>>1)&1),float((mask>>2)&1),1.f),a.x);
    }
    if(id==RM_POINT_BLUE_NOISE) {
        // Suppress low frequencies by subtracting a local low-pass field.
        float mean=0.f;
        for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++) mean+=hashFX(xy+int2(i,j),uint(a.x));
        float v=saturate(.5f+hashFX(xy,uint(a.x))-mean/9.f);
        return blend(src,float4(v,v,v,1.f),a.y);
    }
    if(id==RM_POINT_GRADIENT_MESH) {
        float3 v=meshValue(uv,28,3);
        return blend(src,float4(v,1.f),control(27));
    }
    if(id==RM_POINT_SHAPE_FILL || id==RM_POINT_SHAPE_STROKE) {
        float2 q=2.f*(uv-a.xy)/a.zw;
        float arc=tauFX/b.x;
        float angle=phaseFX(q);
        float dist=length(q)*cos(angle-arc*floor(.5f+angle/arc))-cos(.5f*arc);
        float px=min(a.z*dimensions().x,a.w*dimensions().y)*.5f;
        int firstWord=id==RM_POINT_SHAPE_FILL?8:9;
        if(p.parameter_span.y>firstWord) {
            float2 scale=.5f*a.zw*dimensions();
            float2 prev=(control4(p.parameter_span.y-2).xy-q)*scale;
            float nearest=1e30f;
            bool filled=false;
            [loop] for(int n=firstWord;n<p.parameter_span.y;n+=2) {
                float2 nextPoint=(control4(n).xy-q)*scale;
                float2 edge=nextPoint-prev;
                float2 delta=prev+edge*saturate(-dot(prev,edge)/max(dot(edge,edge),1e-12f));
                nearest=min(nearest,dot(delta,delta));
                if((prev.y>0.f)!=(nextPoint.y>0.f)) {
                    if(prev.x-edge.x*prev.y/edge.y>0.f) filled=!filled;
                }
                prev=nextPoint;
            }
            px=1.f;
            dist=(filled?-1.f:1.f)*sqrt(nearest);
        }
        float coverage=id==RM_POINT_SHAPE_FILL ? saturate(.5f-dist*px) : saturate(.5f+c.x*.5f-abs(dist)*px);
        return over(patternFX(b.yzw,coverage),src);
    }
    if(id==RM_POINT_RADIAL_RAYS) {
        float v=.5f+.5f*cos(phaseFX((uv-a.xy)*dimensions())*a.z+a.w*tauFX/360.f);
        return blend(src,float4(v,v,v,1.f),b.x);
    }
    float2 q=pos/a.x;
    if(id==RM_POINT_STARFIELD) {
        q.y-=secondsFX()*a.w*dimensions().y/a.x;
        int2 cell=int2(floor(q));
        float dist=length(frac(q)-randomFX(cell,uint(a.y)));
        float v=hashFX(cell,uint(a.y)+91u)<a.z ? exp(-dist*dist*32.f):0.f;
        return over(float4(v),src);
    }
    float v=0.f,amount=a.z;
    if(id==RM_POINT_VORONOI) v=cellsFX(q,uint(a.y),0.f).x;
    if(id==RM_POINT_TURBULENCE) {
        v=fractalFX(q,int(a.z),secondsFX()*a.w,uint(a.y),1,.5f); amount=b.x;
    }
    if(id==RM_POINT_STRIPES) { v=frac(dot(q,dirFX(a.y)))<a.z?1.f:0.f; amount=a.w; }
    if(id==RM_POINT_DOT_MATRIX) v=step(length(frac(q)-.5f),a.y);
    return blend(src,float4(v,v,v,1.f),amount);
}
float4 matteFX(int2 xy,float4 src,int id,float4 a,float4 b) {
    float3 x=straightFX(src),w=lumaWeights(p.in_space);
    if(id==RM_POINT_CHROMA_KEY) return src*smoothstep(a.w,a.w+b.x,length(x-a.xyz));
    if(id==RM_POINT_LUMA_KEY) {
        float key=smoothstep(a.x,a.x+a.y,dot(x,w));
        return src*(a.z>0.f?1.f-key:key);
    }
    if(id==RM_POINT_DESPILL) {
        float3 axis=a.xyz-dot(a.xyz,w);
        float k=max(0.f,dot(x-dot(x,w),axis))/max(dot(axis,axis),1e-6f);
        return patternFX(x-a.w*axis*k,src.a);
    }
    if(id==RM_POINT_MATTE_CLEANUP) return patternFX(x,rangeFX(src.a,a.x,a.y));
    if(id==RM_POINT_DIFFERENCE_MATTE) {
        float4 ref=mapFX(xy,a.x>0.f);
        return src*smoothstep(a.y,a.y+a.z,length(x-straightFX(ref)));
    }
    float4 bg=mapFX(xy,a.x>0.f);
    float3 y=straightFX(bg),v=x*y;
    if(a.y==1.f) v=x+y-x*y;
    if(a.y==2.f) v=select(y<.5f,2.f*x*y,1.f-2.f*(1.f-x)*(1.f-y));
    if(a.y==3.f) v=x+y;
    if(a.y==4.f) v=abs(x-y);
    if(a.y==5.f) v=min(x,y);
    return blend(src,over(patternFX(lerp(x,v,bg.a),src.a),bg),a.z);
}
float4 revealFX(int2 xy,float4 src,int id,float4 a,float4 b) {
    float2 size=dimensions(),uv=(float2(xy)+.5f)/size;
    float t=a.x,soft=a.y;
    float4 dst=a.z>0.f?mapFX(xy,true):float4(0.f);
    if(t<=0.f) return src;
    if(t>=1.f) return dst;
    float u=0.f;
    if(id==RM_POINT_COLOR_DIP) {
        float4 color=float4(a.w,b.xy,1.f);
        return t<.5f?blend(src,color,t*2.f):blend(color,dst,2.f*t-1.f);
    }
    if(id==RM_POINT_GRADIENT_WIPE) {
        u=rangeFX(grayFX(a.z>0.f?dst:src),a.w,b.x);
        if(b.y>0.f) u=1.f-u;
    } else if(id==RM_POINT_LINEAR_WIPE) {
        float2 dir=dirFX(a.w);
        u=.5f+dot(uv-.5f,dir)/(abs(dir.x)+abs(dir.y));
    } else if(id==RM_POINT_RADIAL_WIPE) {
        u=frac(phaseFX((uv-float2(a.w,b.x))*size)/tauFX-b.y/360.f+.5f);
    } else if(id==RM_POINT_IRIS || id==RM_POINT_LENS_REVEAL) {
        float2 pivot=float2(a.w,b.x);
        u=length((uv-pivot)*size)/length(max(pivot,1.f-pivot)*size);
        if(id==RM_POINT_LENS_REVEAL) src=sampleFX(uv+(uv-pivot)*.3f*exp(-40.f*abs(u-t)),0);
    } else if(id==RM_POINT_BLOCK_DISSOLVE) {
        u=hashFX(xy/int(a.w),uint(b.x));
    } else if(id==RM_POINT_PUSH || id==RM_POINT_DIRECTIONAL_SLIDE) {
        float2 dir=id==RM_POINT_PUSH ? (a.w>0.f?float2(0,1):float2(1,0)):dirFX(a.w);
        dir/=max(abs(dir.x),abs(dir.y));
        float2 q=uv-dir*t;
        if(all(q>=0.f)&&all(q<1.f)) return sampleFX(q,1);
        if(id==RM_POINT_PUSH && a.z>0.f) return mapFX(int2((q+dir)*size),true);
        return dst;
    } else u=saturate(grayFX(src));
    float k=soft>0.f?smoothstep(u-soft,u+soft,t*(1.f+2.f*soft)-soft):step(u,t);
    return blend(src,dst,k);
}
float4 extendedFX(int2 xy,float4 src,int id,float4 a,float4 b,float4 c) {
    if(id<=RM_POINT_ALPHA_CONVERT) return gradeFX(src,id,a,b,c);
    if(id<=RM_POINT_KUWAHARA || id==RM_POINT_EDGE_COLOR_EXTEND || id==RM_POINT_FEATHER_MATTE)
        return filterFX(xy,src,id,a,b);
    if(id<=RM_POINT_FILM_GATE_WEAVE) return geometryFX(xy,src,id,a,b);
    if(id<=RM_POINT_RADIAL_RAYS) return textureFX(xy,src,id,a,b,c);
    if(id<=RM_POINT_BLEND_MODES) return matteFX(xy,src,id,a,b);
    return revealFX(xy,src,id,a,b);
}
