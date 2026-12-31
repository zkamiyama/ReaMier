// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/render/spatial_footprint.hpp"
#include "../src/render/ramp_options.hpp"
#include <cassert>
using namespace reamier;
int main(){
    static_assert(detail::gradient_ramp_options(0,0)==0 && detail::gradient_ramp_options(1,0)==1);
    static_assert(detail::gradient_ramp_options(0,1)==2 && detail::gradient_ramp_options(1,1)==3);
    static_assert(detail::gradient_ramp_options(0,2)==4 && detail::gradient_ramp_options(1,2)==5);
    static_assert(!detail::package_input_slot(true,1,1));
    static_assert(detail::package_input_slot(true,0,1).value()==0);
    assert(detail::replay_layer(1,2,true) && !detail::replay_layer(1,2,false));
    int builtins=0;
    for(const auto& fx:point_effects) {
        if(int(fx.id)<=184) ++builtins;
        else if(detail::temporal_effect(fx.id)) {
            assert(!detail::catalog_key(spatial_dispatch,int(fx.id)));
            assert(point_operation(int(fx.id),fx.count)==spatial_dispatch);
        } else if(fx.spatial) {
            int id=int(fx.id);
            assert(spatial_package(id,fx.count,package_halo(id)));
            assert(point_operation(id,fx.count)==spatial_dispatch);
            assert(detail::catalog_key(spatial_dispatch,id)==(1<<22)+id);
            assert(&point_effects[detail::catalog_slot(id)]==&fx);
            assert(detail::spatial_halo(fx.id,0,0)==package_halo(id));
        } else assert(package_point(int(fx.id),fx.count) && point_operation(int(fx.id),fx.count)==point_dispatch);
    }
    assert(builtins==184);
    const auto& cloner=point_effects[183];
    assert(cloner.id==PointId::cloner && cloner.count==11 && cloner.spatial);
    assert(detail::spatial_halo(cloner.id,0,0)==4096 && detail::catalog_slot(184)==183);
    assert(cloner.parameters[1].discrete && cloner.parameters[1].low==1 && cloner.parameters[1].high==2147483647);
    assert(point_effects[158].count==7);
    for(auto id:{PointId::box_blur,PointId::gaussian_blur,PointId::directional_blur})
        assert(point_effects[int(id)-1].parameters[0].high==256);
    for(int i=1;i<=184;++i){
        const auto& e=point_effects[i-1];
        assert(int(e.id)==i && point_operation(i,e.count));
        assert(!point_operation(i,e.count-1));
        assert(bool(detail::catalog_key(spatial_dispatch,i))==((i>=12 && i<=168) || i==184));
    }
    for(int r=1;r<=8;++r) assert(detail::spatial_halo(PointId(123),r,0)==2*r);
    assert(point_operation(73,6)==spatial_dispatch);
    assert(point_operation(146,28)==spatial_dispatch);
}
