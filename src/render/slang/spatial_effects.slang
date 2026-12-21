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

#include "spatial_packages.slang"

float4 spatialEffect(int2 xy,int id) {
    return packageSpatial(id,xy,spatialLoad(xy,true));
}
