// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef RM_CPU
// Host surfaces are float4. Keep input/output byte arrays typed so even
// unaligned decoder buffers can be consumed without aliasing casts.
StructuredBuffer<float4> raw;
StructuredBuffer<float4> other;
StructuredBuffer<float4> mask;
RWStructuredBuffer<float4> outputData;
StructuredBuffer<uint8_t> sourceBytes;
RWStructuredBuffer<uint8_t> resultBytes;
StructuredBuffer<float> baked;
StructuredBuffer<float> controls;
float4 readA(int i) { return raw[i]; }
float4 readB(int i) { return other[i]; }
float4 readMask(int i) { return mask[i]; }
float4 readSource(int i, int op) {
    if (op == 0) {
        int k = i*4;
        return float4(sourceBytes[k],sourceBytes[k+1],sourceBytes[k+2],sourceBytes[k+3])/255.f;
    }
    if (p.formats.x == 0) {
        int k = i*4;
        return float4(baked[k],baked[k+1],baked[k+2],baked[k+3]);
    }
    return raw[i];
}
void writePixel(int i, float4 v) {
    outputData[i] = storePrecision(v,p.formats.w);
}
#else
[[vk::binding(0)]] StructuredBuffer<uint> raw;
[[vk::binding(1)]] StructuredBuffer<uint> other;
[[vk::binding(2)]] StructuredBuffer<uint> mask;
[[vk::binding(3)]] RWStructuredBuffer<uint> outputData;
float4 unpackPixel(StructuredBuffer<uint> image, int i, int d) {
    if (d == 1) return float4((uint4(image[i]) >> uint4(0,8,16,24)) & 255u)/255.f;
    if (d == 4) return asfloat(uint4(image[4*i],image[4*i+1],image[4*i+2],image[4*i+3]));
    uint2 words = uint2(image[2*i],image[2*i+1]);
    uint4 q = (words.xxyy >> uint4(0,16,0,16)) & 65535u;
    return d == 2 ? float4(q)/65535.f : float4(unpackHalf2x16(words.x),unpackHalf2x16(words.y));
}
float4 readA(int i) { return unpackPixel(raw,i,p.formats.x); }
float4 readB(int i) { return unpackPixel(other,i,p.formats.y); }
float4 readMask(int i) { return unpackPixel(mask,i,p.formats.z); }
float4 readSource(int i, int op) { return readA(i); }
void writePixel(int i, float4 v) {
    int d = p.formats.w;
    if (d == 4) {
        [unroll] for (int j=0; j<4; ++j) outputData[4*i+j] = asuint(v[j]);
    } else if (d == 1) {
        uint4 q = quantize(v,255.f);
        outputData[i] = q.x | (q.y<<8) | (q.z<<16) | (q.w<<24);
    } else {
        if (d == 3) {
            v = clamp(v,-65504.f,65504.f);
            outputData[2*i] = packHalf2x16(v.xy);
            outputData[2*i+1] = packHalf2x16(v.zw);
            return;
        }
        uint4 q = quantize(v,65535.f);
        outputData[2*i] = q.x | (q.y<<16);
        outputData[2*i+1] = q.z | (q.w<<16);
    }
}
#endif

// Catalog passes never sample a compositing mask. Binding 2 is their read-only
// FP32 stream, keeping the existing four storage-buffer descriptor layout.
// parameter_span.x and parameter_span.y are the float offset and count for these opcodes.
float control(int i) {
    if(i<0 || i>=p.parameter_span.y) return 0.f;
#ifdef RM_CPU
    return controls[p.parameter_span.x+i];
#else
    return asfloat(mask[p.parameter_span.x+i]);
#endif
}
float4 control4(int i) {
    return float4(control(i),control(i+1),control(i+2),control(i+3));
}

// Ordered position + RGB records. The host validates both endpoints.
float3 stopSample(int baseIndex,int stride,float inputValue,out float2 profile) {
    int lo=0,hi=(p.parameter_span.y-baseIndex)/stride-1;
    float t=saturate(inputValue);
    while(hi-lo>1) {
        int mid=lo+(hi-lo)/2;
        if(control(baseIndex+mid*stride)<=t) lo=mid;
        else hi=mid;
    }
    float4 a=control4(baseIndex+lo*stride);
    float4 b=control4(baseIndex+hi*stride);
    float q=(t-a.x)/(b.x-a.x);
    int handleOffset=baseIndex+(lo+1)*stride-2;
    float u=control(handleOffset),v=control(handleOffset+1);
    if(u!=1.f/3.f || v!=2.f/3.f) {
        float r=1.f-q;
        q=q*(3.f*r*(r*u+q*v)+q*q);
    }
    profile=float2(1.f);
    if(stride==8) profile=lerp(control4(baseIndex+lo*stride+4).xy,control4(baseIndex+hi*stride+4).xy,q);
    return lerp(a.yzw,b.yzw,q);
}
float3 stopRGB(int baseIndex,float inputValue) {
    float2 unused;
    return stopSample(baseIndex,6,inputValue,unused);
}
