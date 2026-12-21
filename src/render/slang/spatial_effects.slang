// SPDX-License-Identifier: GPL-3.0-or-later
// Spatial kernels read one immutable premultiplied input and write a separate
// output. Sampling coordinates are global pixels, not offsets within a strip.
float4 spatialLoad(int2 xy, bool repeatEdge) {
    int2 full = int2(int(p.canvas.x),p.bounds.y);
    if (repeatEdge) xy = clamp(xy,int2(0),full-1);
    else if (any(xy<0) || any(xy>=full)) return 0.f;
    int localY = xy.y-p.bounds.x;
    // Exploratory strips can be too small. The compositor discards their
    // output and resubmits with the accumulated halo before publishing.
    if (localY<0 || localY>=int(p.canvas.y)) return 0.f;
    return readA(localY*full.x+xy.x);
}

float4 spatialBilinear(float2 xy,bool repeatEdge) {
    int2 q = int2(floor(xy));
    float2 t = xy-float2(q);
    return blend(blend(spatialLoad(q,repeatEdge),spatialLoad(q+int2(1,0),repeatEdge),t.x),
                 blend(spatialLoad(q+int2(0,1),repeatEdge),spatialLoad(q+int2(1,1),repeatEdge),t.x),t.y);
}

float4 spatialAverage(int2 xy,int rx,int ry,bool repeatEdge,float sigma) {
    // Support is bounded to eight integer pixels per axis. Gaussian weights
    // are symmetric and reused across taps; box uses unit weights.
    float weights[9];
    int radius = max(rx,ry);
    for (int i=0;i<=radius;++i) {
        weights[i] = sigma>0.f ? exp(-float(i*i)/(2.f*sigma*sigma)) : 1.f;
    }
    float4 sum = 0.f;
    float total = 0.f;
    for (int y=-ry;y<=ry;++y) {
        for (int x=-rx;x<=rx;++x) {
            float w = weights[abs(x)]*weights[abs(y)];
            sum += w*spatialLoad(xy+int2(x,y),repeatEdge);
            total += w;
        }
    }
    return sum/total;
}

float gaussianTap(int n) {
    return control(3+n);
}

float4 spatialBlurLine(int2 xy,float4 center,bool gaussian) {
    const bool vertical = p.bounds.z==2;
    const int2 axis = vertical ? int2(0,1) : int2(1,0);
    const int radius = (!vertical || gaussian) ? int(control(0)) : int(control(1));
    const bool repeatEdge = control(2)==0.f;
    if (radius==0) return center;

    // Gaussian weights are normalized once by the host under the same
    // finite parameter bounds as the radius. Neither edge mode discards
    // the out-of-canvas tap's weight.
    float4 sum = gaussian ? center*gaussianTap(0) : center;
    for (int i=1;i<=radius;++i) {
        const int2 step=axis*i;
        const float4 pair = spatialLoad(xy-step,repeatEdge)+spatialLoad(xy+step,repeatEdge);
        sum += gaussian ? pair*gaussianTap(i) : pair;
    }
    return gaussian ? sum : sum/float(2*radius+1);
}

float4 spatialMedian(int2 xy,bool repeatEdge) {
    float4 values[9];
    for (int i=0;i<9;++i)
        values[i] = spatialLoad(xy+int2(i%3-1,i/3-1),repeatEdge);
    // Component-wise median; compare/exchange has fixed work and is valid
    // for negative, HDR, and premultiplied channels.
    for (int i=1;i<9;++i) {
        for (int j=i;j>0;--j) {
            float4 a=values[j-1], b=values[j];
            values[j-1] = min(a,b);
            values[j] = max(a,b);
        }
    }
    return values[4];
}

float spatialSobel(int2 xy,bool repeatEdge) {
    float3 weights = lumaWeights(p.in_space);
    float dx=0.f,dy=0.f;
    for (int i=-1;i<=1;++i) {
        float v = i==0 ? 2.f : 1.f;
        dx += v*dot(spatialLoad(xy+int2(1,i),repeatEdge).rgb
                   -spatialLoad(xy+int2(-1,i),repeatEdge).rgb,weights);
        dy += v*dot(spatialLoad(xy+int2(i,1),repeatEdge).rgb
                   -spatialLoad(xy+int2(i,-1),repeatEdge).rgb,weights);
    }
    return length(float2(dx,dy))*.25f;
}

// Deterministic across strips and independent of render order.
float grain(uint n) {
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    n ^= n >> 16;
    return float(n & 0xffffffu)/8388608.f-1.f;
}

#include "procedural.slang"
#include "warp.slang"
#include "generate.slang"
#include "extended.slang"

float4 stylize(int2 xy,float4 center,int id,float4 a) {
    float2 size = float2(p.canvas.x,p.bounds.y);
    float2 pos = float2(xy)+.5f;
    float2 uv = pos/size;
    float tau = 6.28318530718f;
    float4 b=control4(4), c=control4(8);
    float2 e=float2(control(12),control(13));
    if(id>=RM_POINT_CURVES) return extendedFX(xy,center,id,a,b,c);
    if(id>=RM_POINT_FOUR_COLOR_GRADIENT) return generateFX(xy,center,id,a,b,c,e);
    if(id>=RM_POINT_CORNER_PIN) return warpFX(xy,center,id,a,b,c);
    if(id>=RM_POINT_FRACTAL_NOISE) return shadeFX(xy,center,id,a,b,c);
    if (id == RM_POINT_NOISE) {
        uint n = uint(xy.x)+uint(xy.y)*uint(size.x)+uint(a.y)*2654435761u+uint(int(floor(secondsFX()*a.w)))*2246822519u;
        float3 noise = float3(grain(n),grain(n^1234567u),grain(n^891011u));
        if(b.x==2.f) {
            float alpha=saturate(center.a+noise.x*a.x);
            if(center.a>0.f) center.rgb*=alpha/center.a;
            center.a=alpha;
        } else if(b.x==3.f && center.a>0.f) {
            float3 col=center.rgb/center.a;
            float light=.5f*(max(col.r,max(col.g,col.b))+min(col.r,min(col.g,col.b)));
            float3 axis=float3(.577350269f);
            float angle=noise.x*a.x*tauFX;
            float3 hue=col*cos(angle)+cross(axis,col)*sin(angle)+axis*dot(col,axis)*(1.f-cos(angle));
            center.rgb=(light+noise.y*a.x+(hue-light)*(1.f+noise.z*a.x))*center.a;
        } else {
            float scale=b.x==1.f ? sqrt(saturate(grayFX(center)/max(center.a,.00001f))) : 1.f;
            center.rgb+=lerp(noise.xxx,noise,a.z)*a.x*center.a*scale;
        }
    } else if (id == RM_POINT_SCANLINES) {
        center.rgb *= 1.f-a.y*(.5f+.5f*cos(tau*(pos.y/a.x+a.z/360.f)));
    } else if (id == RM_POINT_VIGNETTE) {
        float d = length((uv-a.xy)*size)/min(size.x,size.y);
        center.rgb *= 1.f-a.w*smoothstep(0.f,a.z,d);
    } else if (id == RM_POINT_CHECKERBOARD) {
        float2 cell = floor((pos-a.yz)/float2(a.x,b.x));
        float value = 2.f*frac((cell.x+cell.y)*.5f);
        if(c.w>0.f) center.a=1.f;
        center.rgb=lerp(center.rgb,lerp(b.yzw,c.xyz,value)*center.a,a.w);
    } else if (id == RM_POINT_GRID) {
        float2 spacing=float2(a.x,b.x);
        float2 line=frac((pos-b.yz*size)/spacing)*spacing;
        if(c.z>0.f) center.a=1.f;
        if (min(line.x,line.y)<a.y)
            center.rgb = lerp(center.rgb,float3(b.w,c.xy)*a.z*center.a,a.w);
    } else if (id == RM_POINT_GRADIENT_RAMP) {
        float angle = tau*a.x/360.f;
        float2 axis = float2(cos(angle),sin(angle));
        float t = dot(pos-.5f*size,axis)/dot(size,abs(axis));
        if(c.z>0.f) center.a=1.f;
        float u=saturate(.5f+(t-a.y)/a.z);
        float3 ramp=p.parameter_span.y>11 ? stopRGB(11,u) : lerp(b.xyz,float3(b.w,c.xy),u);
        center.rgb=lerp(center.rgb,center.a*ramp,a.w);
    } else if (id == RM_POINT_RADIAL_RAMP) {
        float t = length((uv-a.xy)*size)/min(size.x,size.y);
        if(c.z>0.f) center.a=1.f;
        float u=saturate(t/a.z);
        float3 ramp=p.parameter_span.y>11 ? stopRGB(11,u) : lerp(b.xyz,float3(b.w,c.xy),u);
        center.rgb=lerp(center.rgb,center.a*ramp,a.w);
    } else if (id == RM_POINT_VENETIAN_BLINDS) {
        float angle = tau*a.z/360.f;
        float t = dot(pos,float2(cos(angle),sin(angle)))/a.x+a.w/360.f;
        if (frac(t)<a.y) return 0.f;
    } else if (id == RM_POINT_RASTER_WAVE) {
        float2 dir=dirFX(b.y);
        float t=frac(dot(pos,float2(-dir.y,dir.x))/a.y+a.z/360.f+secondsFX()*b.x);
        float wave=b.z==0.f ? sin(tau*t) : b.z==1.f ? 1.f-4.f*abs(t-.5f) :
                   b.z==2.f ? (t<.5f?1.f:-1.f) : 2.f*t-1.f;
        return blend(center,sampleFX(uv+dir*a.x*wave/size,int(b.w)),a.w);
    } else if (id == RM_POINT_COLOR_SHIFT) {
        float3 rgb;
        for (int i=0;i<3;++i) {
            float4 tap = spatialBilinear(float2(xy)+float2(a[i],0.f),true);
            rgb[i] = tap.a>0.f ? tap[i]*center.a/tap.a : 0.f;
        }
        if (center.a>0.f) center.rgb = lerp(center.rgb,rgb,a.w);
    } else if (id == RM_POINT_MIRROR) {
        float2 normal=dirFX(b.y);
        float dx=dot(pos-size*float2(a.x,b.x),normal);
        float d = a.y==0.f ? dx : -dx;
        if (d>0.f) {
            float mix = a.z>0.f ? smoothstep(0.f,a.z,d) : 1.f;
            return blend(center,sampleFX(uv-2.f*dx*normal/size,int(b.z)),mix*a.w);
        }
    } else if (id == RM_POINT_SLANT) {
        float dx = a.x*(pos.y-size.y*a.y);
        return blend(center,spatialBilinear(float2(xy)-float2(dx,0.f),a.z!=0.f),a.w);
    } else if (id == RM_POINT_CROSS_BLUR) {
        int r = int(a.x);
        float4 sum = center;
        for (int i=1;i<=r;++i) {
            float4 h = spatialLoad(xy+int2(i,0),true)+spatialLoad(xy-int2(i,0),true);
            float4 v = spatialLoad(xy+int2(0,i),true)+spatialLoad(xy-int2(0,i),true);
            sum += blend(h,v,a.y);
        }
        return blend(center,sum/float(2*r+1),a.z);
    } else if (id == RM_POINT_EMBOSS) {
        int2 delta = int2(int(a.x));
        float3 diff = spatialLoad(xy+delta,true).rgb-spatialLoad(xy-delta,true).rgb;
        center.rgb = a.z*center.a+a.y*lerp(float3(dot(diff,lumaWeights(p.in_space))),diff,a.w);
    } else if (id == RM_POINT_SHARPEN) {
        int2 h = int2(int(a.x),0);
        float4 low = .25f*(spatialLoad(xy+h,true)+spatialLoad(xy-h,true)
                         + spatialLoad(xy+h.yx,true)+spatialLoad(xy-h.yx,true));
        if (low.a>0.f && center.a>0.f)
            center.rgb += a.y*a.z*(center.rgb-low.rgb*(center.a/low.a));
    } else if (id == RM_POINT_GLOW) {
        int r = int(a.x);
        float3 sum = 0.f;
        for (int j=-r;j<=r;++j)
            for (int i=-r;i<=r;++i) {
                float4 tap = spatialLoad(xy+int2(i,j),true);
                sum += max(tap.rgb-a.z*tap.a,0.f);
            }
        center.rgb += sum*(a.y/float((2*r+1)*(2*r+1)));
    }
    return center;
}

float4 spatialEffect(int2 xy,int id) {
    float4 a = control4(0);
    float4 center = spatialLoad(xy,true);
    if (id == RM_POINT_BOX_BLUR || id == RM_POINT_GAUSSIAN_BLUR)
        return spatialBlurLine(xy,center,id==RM_POINT_GAUSSIAN_BLUR);
    if (id == RM_POINT_DIRECTIONAL_BLUR) {
        int radius = int(a.x);
        if (radius==0) return center;
        float angle = a.y*.01745329251994329577f;
        float2 slope = float2(cos(angle),sin(angle));
        float4 sum = 0.f;
        for (int i=-radius;i<=radius;++i)
            sum += spatialBilinear(float2(xy)+slope*float(i),a.z==0.f);
        return sum/float(2*radius+1);
    }
    if (id == RM_POINT_MEDIAN_FILTER)
        return blend(center,spatialMedian(xy,a.y==0.f),a.x);
    if (id == RM_POINT_UNSHARP_MASK) {
        if (center.a<=0.f) return center;
        float4 low = spatialAverage(xy,int(a.x),int(a.x),a.w==0.f,0.f);
        if (low.a<=0.f) return center;
        float3 residual = center.rgb-low.rgb*(center.a/low.a);
        residual = select(abs(residual)>=a.z*center.a,residual,float3(0.f));
        return float4(center.rgb+residual*a.y,center.a);
    }
    if (id == RM_POINT_SOBEL_EDGES) {
        float value = clamp(spatialSobel(xy,a.z==0.f)*a.x,0.f,1.f);
        return blend(center,float4(float3(value*center.a),center.a),a.y);
    }
    if (id == RM_POINT_MATTE_MORPHOLOGY) {
        int radius = int(a.x);
        float4 selected = center;
        float low = center.a;
        for (int y=-radius;y<=radius;++y) {
            for (int x=-radius;x<=radius;++x) {
                float4 tap = spatialLoad(xy+int2(x,y),a.z==0.f);
                low = min(low,tap.a);
                if (tap.a>selected.a) selected=tap;
            }
        }
        if (a.y==0.f) return selected;
        return center.a>0.f ? center*(low/center.a) : center;
    }
    if (id == RM_POINT_MOSAIC) {
        int2 block = int2(a.xy);
        return spatialLoad((xy/block)*block+block/2,true);
    }
    return stylize(xy,center,id,a);
}
