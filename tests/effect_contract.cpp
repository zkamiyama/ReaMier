// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/render/spatial_footprint.hpp"
#include <cassert>
using namespace reamier;
int main(){
    assert(detail::replay_layer(1,2,true) && !detail::replay_layer(1,2,false));
    int builtins=0;
    for(const auto& fx:point_effects) {
        if(int(fx.id)<=183) ++builtins;
        else assert(package_point(int(fx.id),fx.count) && point_operation(int(fx.id),fx.count)==point_dispatch);
    }
    assert(builtins==183);
    assert(point_effects[158].count==7);
    for(auto id:{PointId::box_blur,PointId::gaussian_blur,PointId::directional_blur})
        assert(point_effects[int(id)-1].parameters[0].high==256);
    for(int i=1;i<=183;++i){
        const auto& e=point_effects[i-1];
        assert(int(e.id)==i && point_operation(i,e.count));
        assert(!point_operation(i,e.count-1));
        assert(bool(detail::catalog_key(spatial_dispatch,i))==(i>=12 && i<=168));
    }
    for(int r=1;r<=8;++r) assert(detail::spatial_halo(PointId(123),r,0)==2*r);
    assert(point_operation(73,6)==spatial_dispatch);
    assert(point_operation(146,28)==spatial_dispatch);
}
