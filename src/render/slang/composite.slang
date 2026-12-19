// SPDX-License-Identifier: GPL-3.0-or-later
#include "pixel.slang"
struct Constants {
    float4 color; // solid color or four point parameters
    float4 inverse_transform;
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

float4 fetchPixel(int2 xy, int op) {
    if (op == 3) {
        if (any(xy < 0) || any(xy >= int2(p.canvas))) return 0.f;
        return readA(xy.y*int(p.canvas.x)+xy.x);
    }
    xy = clamp(xy, int2(0), p.source_size-1);
    float4 v = readSource(xy.y*p.source_size.x+xy.x,op);
    return op == 0 ? float4(v.rgb*v.a,v.a) : v;
}
float4 sampleImage(int2 xy, int op) {
    float2 uv;
    if (op == 3) {
        float2 center = float2(p.canvas.x,p.bounds.y)*.5f;
        xy.y += p.bounds.x;
        float2 delta = float2(xy)+.5f-center-p.translation;
        uv = float2(dot(p.inverse_transform.xy,delta),dot(p.inverse_transform.zw,delta))
             + p.parent_offset + center - .5f;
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
float4 sourcePixel(int2 xy, int i, int op) {
    if (op == 9) return p.color;
    if (op == 0 || op == 10 || op == 3) return sampleImage(xy,op);
    float4 a = readA(i);
    if (op == 8) return convertPixel(a,p.in_space,p.out_space,p.depth_code);
    if (op == 1 || op == 2) return pointEffect(op,a,p.amount,p.managed != 0);
    if (op == 4) return blend(a,readB(i),p.amount);
    if (op == 7) return blend(a,readB(i),p.amount*readMask(i).a);
    if (op == 6) return over(a,readB(i));
    if (op == 5) {
        float4 q = storePrecision(a,1);
        return float4(min(q.rgb,q.aaa),q.a);
    }
    return a;
}
#ifndef RM_CPU
[[vk::constant_id(0)]] const int specialized = 0;
#endif
[shader("compute")]
[numthreads(8,8,1)]
void reamierComposite(uint3 id : SV_DispatchThreadID) {
    int2 xy = int2(id.xy);
    if (any(xy >= int2(p.canvas))) return;
    int i = xy.y*int(p.canvas.x)+xy.x;
    int code = p.operation;
#ifndef RM_CPU
    if (specialized != 0) code = specialized;
#endif
    int op = code & 15;
    float4 v = sourcePixel(xy,i,op);
    // Preserve the storage rounding of every removed image boundary.
    [unroll] for (int j=0; j<4; ++j) {
        int stage = (code >> (4*(j+1))) & 15;
        if (stage != 0) {
            if (j != 0 || op != 12) v = storePrecision(v,p.formats.w);
            v = pointEffect(stage,v,p.color[j],p.managed != 0);
        }
    }
    if ((code & (1<<20)) != 0) v = over(storePrecision(v,p.formats.w),readB(i));
    writePixel(i,v,op);
}
