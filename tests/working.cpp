#include "../src/render/demand.hpp"
#include "reamier/working.hpp"
#include "reamier/model.hpp"
#include <cassert>
#include <cmath>
using namespace reamier;
int main(){
    {
        Effect fx;
        auto frames=std::make_shared<StructuredFrames>();
        (*frames)[0]={{"a"},0,0,{{"stop_0_r",0}}};
        (*frames)[2]={{"a"},0,0,{{"stop_0_r",1}}};
        (*frames)[4]={{"b"},0,0,{{"stop_0_r",0}}};
        fx.frames=frames;
        auto sample=[&](int t){return evaluate_effect(fx,Time(t),{}).parameters.at("stop_0_r");};
        assert(sample(-1)==0 && sample(1)==.5 && sample(3)==1 && sample(4)==0 && sample(5)==0);
    }
    assert(!admit_job(1,~0ULL,4,true,false,false));
    assert(proxy_bits(3,4)==16 && proxy_bits(4,2)==32);
    {detail::DemandGraph<int> graph; detail::DemandKey key{"clip",1,Time(1),8,8,1,1,0,0,8,8};
     int calls=0; auto get=[&]{return ++calls;};
     assert(*graph.pull(key,{1,1,5,5},{0,0,8,8},4,16,get)==1);
     assert(*graph.pull(key,{2,2,4,4},{0,0,8,8},4,16,get)==1);
     std::get<2>(key)=Time(2); assert(*graph.pull(key,{1,1,5,5},{0,0,8,8},4,16,get)==2);}
    assert(!demand_edge(false,false,true) && covers_demand(1,5,2,5));
    assert(!reamier::use_bake(false,true,true,false,true));
    static_assert(!bind_bake(false,1) && !bind_bake(false,2) && !bind_bake(false,4));
    static_assert(bind_bake(true,1) && bind_bake(true,2) && bind_bake(true,4));
    static_assert(!bind_bake(true,-1) && !bind_bake(true,3));
    assert(lut_supported(0,1,33) && !lut_supported(1,1,33));
    assert(allow_local(6,8,1) && !allow_local(7,8,1));
    static_assert(host_heap_order(true,false,true)<host_heap_order(true,false,false));
    static_assert(host_heap_order(true,false,false)<host_heap_order(true,true,true));
    static_assert(host_heap_order(true,true,true)<host_heap_order(true,true,false));
    static_assert(host_heap_order(false,false,false)==host_heap_order(false,false,true));
    assert(!reuse_node(true,true,false,true) && !reuse_node(false,true,true,true));
    assert(canvas_fits(8192,4608,true) && !canvas_fits(8192,4608,false));
    assert(retry_rows(5,true)==2 && !retry_rows(1,true));
    assert(!permit_ahead(true,true,false,true) && !hit_ahead(true,false,true,true));
    assert(shader_view(true,true,false,false) && !shader_view(true,true,false,true));
    assert(!reuse_sample(true,true,true,1,2) && reuse_sample(true,true,true,5,5));
    assert(stripe_rows(17,5,true)==5 && stripe_rows(17,5,false)==17);
    assert(!device_allowed(false,true,true));
    assert(pixel_bytes(1)==4 && pixel_bytes(2)==8 && pixel_bytes(3)==8 && pixel_bytes(4)==16);
    assert(!can_reserve(UINT64_MAX,1,UINT64_MAX));
    assert(!flush_batch(2,16,false) && flush_batch(2,16,true));
    Scene scene;
    scene.working[""]={1,1};
    scene.working["cg"]={4,4};
    scene.viewed_source="cg";
    assert(scene.profile("").depth==4 && scene.profile("sibling").depth==1);
    assert(direct_exr(true,true,true,true) && !direct_exr(true,false,true,true));
    assert(gpu_route(true,true,false,false,true)==gpu_path);
    assert(gpu_route(true,true,true,false,true)==cpu_bridge);
    assert(gpu_route(true,false,false,true,true)==3);
    assert(!direct_preview(true,true,false));
    Working w{3,4};
    assert(!parse_working("8,bad",w) && w.depth==3 && w.space==4);
    assert(!parse_working("inherit,inherit",w,true));
    assert(parse_working("32f,acescg",w) && w.depth==4 && w.space==4);
    assert(parse_working("inherit,srgb",w) && w.depth==0 && w.space==1);
    assert(resolve_working({2,3},w).depth==2);
    assert(sample_depth(1.5f,4)==1.5f && sample_depth(1.5f,3)==1.5f);
    assert(sample_depth(-1.f,1)==0 && sample_depth(2.f,2)==1);
    assert(sample_depth(1.00048828125f,3)==1);
    assert(std::abs(linear_srgb(0.5f)-0.21404114f)<1e-6f);
    assert(std::abs(encoded_srgb(linear_srgb(.63f))-.63f)<1e-6f);
    assert(needs_view(4,1,0) && !needs_view(4,4,0) && !needs_view(4,1,3));
    float rgb[]={.25f,.1f,0.f};
    convert_rgb(rgb,1,2);
    assert(std::abs(rgb[0]-.050876f)<1e-5f);
    convert_rgb(rgb,2,4);
    convert_rgb(rgb,4,1);
    assert(std::abs(rgb[0]-.25f)<1e-5f && std::abs(rgb[1]-.1f)<1e-5f);
    for(int d=1;d<=4;d++){
        PackedChannels cache(d,4);
        assert(cache.bytes()==(d==1 ? 4u : d==4 ? 16u : 8u));
        int i=0;
        for(float v:{-2.f,.23f,0x1p-24f,2.5f}){
            cache.set(i,v);
            assert(cache.get(i)==sample_depth(v,d));
            ++i;
        }
    }
}
