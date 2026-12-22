// SPDX-License-Identifier: GPL-3.0-or-later
#include "pixel.slang"
#include "point_effects.slang"
struct Constants {
    float4 color; // solid color
    int4 parameter_span; // base, count (FP32 words), two reserved fields
    int4 bounds;
    float2 canvas;
    int2 source_size;
    float2 inverse_scale;
    float2 translation;
    float2 parent_offset;
    int operation;
    float amount;
    int in_space;
    int out_space;
    int depth_code;
    int managed;
    int4 formats;
};
[[vk::push_constant]] ConstantBuffer<Constants> p;
#include "storage.slang"
#ifdef RM_YUV_PREVIEW
#include "yuv420.slang"
#endif
#include "ramp_v2.slang"
#include "overlay.slang"
#include "spatial_effects.slang"
#include "temporal.slang"

float4 fetchPixel(int2 xy, int op) {
    if (op == 3) {
        if (any(xy < 0) || any(xy >= int2(p.canvas))) return 0.f;
        return readA(xy.y*int(p.canvas.x)+xy.x);
    }
    xy = clamp(xy, int2(0), p.source_size-1);
#ifdef RM_YUV_PREVIEW
    if(op==0) return yuv420Pixel(xy);
#endif
    float4 v = readSource(xy.y*p.source_size.x+xy.x,op);
    return op == 0 ? float4(v.rgb*v.a,v.a) : v;
}
float4 sampleImage(int2 xy, int op) {
    float2 uv;
    if (op == 3) {
        float2 center = float2(p.canvas.x,p.bounds.y)*.5f;
        xy.y += p.bounds.x;
        float4 linear=control4(0), offsets=control4(4);
        float2 delta = float2(xy)+.5f-center-offsets.xy;
        uv = float2(dot(linear.xy,delta),dot(linear.zw,delta))
             + offsets.zw + center - .5f;
        uv.y -= float(p.bounds.x);
        if (any(uv < -1.f) || any(uv > p.canvas)) return 0.f;
    } else {
        xy += int2(p.translation);
        if (any(xy < p.bounds.xy) || any(xy >= p.bounds.zw)) return 0.f;
        uv = (float2(xy)+.5f-p.parent_offset*.5f)*p.inverse_scale
           + float2(p.source_size)*.5f-.5f;
    }
    int2 base = int2(floor(uv));
    float2 f = uv-float2(base);
    return blend(blend(fetchPixel(base,op),fetchPixel(base+int2(1,0),op),f.x),
                 blend(fetchPixel(base+int2(0,1),op),fetchPixel(base+int2(1,1),op),f.x),f.y);
}
[ForceInline]
uint4 outputBytes(float4 v, int op) {
    if (op == 13) v = convertPixel(v,p.in_space,1,1);
    return rgba8(v);
}
float4 sourcePixel(int2 xy, int i, int op) {
    if (op == 9) return p.color;
    if (op == 0 || op == 10 || op == 3) return sampleImage(xy,op);
    float4 a;
    if (op == 14) a = p.color;
    else a = readA(i);
    if (op == 8 || op == 14) return convertPixel(a,p.in_space,p.out_space,p.depth_code);
    if (op == RM_POINT_DISPATCH) return standalonePoint(a,p.depth_code,p.in_space,control4(0),control4(4));
    if (op == 1 || op == 2) return pointEffect(op,a,p.amount,p.managed != 0);
    if (op == 4) return blend(a,readB(i),p.amount);
    if (op == 7) return blend(a,readB(i),p.amount*readMask(i).a);
    if (op == 6) return over(a,readB(i));
    if (op == 5 || op == 13) return previewOverlay(float4(outputBytes(a,op))/255.f,xy,i);
    return a;
}
#ifndef RM_CPU
[[vk::constant_id(0)]] const int specialized = 0;
#endif
[ForceInline]
float4 finishPixel(float4 v, int i, int code, int depth) {
    int op = code & 15;
    // Preserve the storage rounding of every removed image boundary.
    [unroll] for (int j=0; j<4; ++j) {
        int stage = (code >> (4*(j+1))) & 15;
        if (stage != 0) {
            if (j != 0 || op != 12) v = storePrecision(v,depth);
            v = pointEffect(stage,v,control((op==3?8:0)+j),p.managed != 0);
        }
    }
    if ((code & (1<<20)) != 0) v = over(storePrecision(v,depth),readB(i));
    return v;
}
void evaluatePixel(int2 xy, int i, int code) {
    if(code==7 && p.bounds.w<0) {
        writePixel(i,packageGradient(-p.bounds.w,readA(i),readB(i),readMask(i),p.color,p.inverse_scale.xy));
        return;
    }
    if(code==7 && p.bounds.w>=RM_POINT_ECHO) { writePixel(i,timePass(xy,i)); return; }
#ifdef RM_CPU
    if(code==((1<<29)|15)) { // Host-only one-row ramp preview, same packed data and sampler.
        bool sceneLinear=p.depth_code==RM_POINT_GRADIENT_MAP;
        float4 sample=float4(rampV2(readA(i).r,p.in_space,sceneLinear),1.f);
        if(p.out_space==1) sample=convertPixel(sample,sceneLinear && p.in_space!=4 ? 2 : p.in_space,1,4);
        writePixel(i,sample);
        return;
    }
    if (code == RM_SPATIAL_DISPATCH) {
        writePixel(i,spatialEffect(xy + int2(0,p.bounds.x),p.depth_code));
        return;
    }
#endif
    int op = code & 15;
    float4 v = finishPixel(sourcePixel(xy,i,op),i,code,p.formats.w);
    writePixel(i,v);
}

[shader("compute")]
#ifdef RM_CPU
// The CPU compiler can hoist the format and operation dispatch out of the
// inner loop. Each invocation owns a contiguous row, including the last pixel.
[numthreads(1,1,1)]
void reamierComposite(uint3 id : SV_DispatchThreadID) {
    int width = int(p.canvas.x);
    int y = int(id.y);
    int first = y * width;
    int end = first + width;
    int code = p.operation;
    if (code == 9 || code == 14) {
        float4 color = p.color;
        if (code == 14) color = convertPixel(color,p.in_space,p.out_space,p.depth_code);
        color = storePrecision(color,p.formats.w);
        for (int i=first; i<end; ++i) outputData[i] = color;
    } else if ((code & 15) == 12 && p.formats.w == 4) {
        // This layout requires neither resampling nor intermediate rounding.
        for (int i=first; i<end; ++i) outputData[i] = finishPixel(readA(i),i,code,4);
    } else if (code == 8) {
        for (int i=first; i<end; ++i)
            writePixel(i,convertPixel(readA(i),p.in_space,p.out_space,p.depth_code));
    } else if (code == 5 || code == 13) {
        for (int i=first; i<end; ++i) {
            uint4 bytes = outputBytes(readA(i),code);
            [unroll] for (int j=0;j<4;++j) resultBytes[4*i+j] = uint8_t(bytes[j]);
        }
    } else if (code == 6 && p.formats.w == 4) {
        for (int i=first; i<end; ++i) outputData[i] = over(readA(i),readB(i));
    } else {
        for (int x=0; x<width; ++x) evaluatePixel(int2(x,y),first+x,code);
    }
}
#else
[numthreads(8,8,1)]
void reamierComposite(uint3 id : SV_DispatchThreadID) {
    int2 xy = int2(id.xy);
    if (any(xy >= int2(p.canvas))) return;
    int i=xy.y*int(p.canvas.x)+xy.x;
    if (specialized >= (1<<22)) {
        int2 globalXY=xy+int2(0,p.bounds.x);
        writePixel(i,spatialEffect(globalXY,specialized-(1<<22)));
    } else {
        evaluatePixel(xy,i,specialized != 0 ? specialized : p.operation);
    }
}
#endif

#ifdef RM_YUV_PREVIEW
// A dedicated optional entry: the ordinary compositor binary and default
// device JIT do not acquire any YUV path or storage changes.
[shader("compute")]
[numthreads(8,8,1)]
void reamierYuvFit(uint3 id : SV_DispatchThreadID) {
    int2 xy=int2(id.xy);
    if(any(xy>=int2(p.canvas))) return;
    writePixel(xy.y*int(p.canvas.x)+xy.x,sampleImage(xy,0));
}
#endif
