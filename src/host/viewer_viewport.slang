// SPDX-License-Identifier: GPL-3.0-or-later
// Input is the unmodified premultiplied display image (float RGBA or RGBA8).
// Axis maps use signed -1 for background and are supplied by View::source.
[[vk::binding(0,0)]] Texture2D<float4> frame;
[[vk::binding(1,0)]] RWStructuredBuffer<uint> scratch;

struct Viewport {
    uint width;
    uint height;
    uint start;
    uint rows;
    uint bgra;
    uint checker;
};
[[vk::push_constant]] ConstantBuffer<Viewport> viewport;

[shader("compute")]
[numthreads(8,8,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    if(tid.x>=viewport.width || tid.y>=viewport.rows)return;
    int u=int(scratch[tid.x]);
    int v=int(scratch[viewport.width+viewport.start+tid.y]);
    uint3 color=uint3(18,20,23);
    if(u>=0 && v>=0) {
        uint4 rgba=uint4(round(saturate(frame.Load(int3(u,v,0)))*255.f));
        color=rgba.rgb;
        if(viewport.checker!=0) {
            // Keep the checker phase across strips. Blend after display
            // conversion, leaving the original RGBA lease reusable.
            uint cell=tid.x/8u+(viewport.start+tid.y)/8u;
            uint shade=(cell&1u)==0u?96u:144u;
            color=min(color+((255u-rgba.a)*shade+127u)/255u,uint3(255u));
        }
    }
    if(viewport.bgra!=0)color=color.bgr;
    scratch[viewport.width+viewport.height+tid.y*viewport.width+tid.x]=
        color.x | (color.y<<8) | (color.z<<16) | 0xff000000u;
}
