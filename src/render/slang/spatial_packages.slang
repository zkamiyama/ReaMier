// SPDX-License-Identifier: GPL-3.0-or-later
float4 effect_mosaic(int2 xy, float4 center) {
    int2 block = int2(control4(0).xy);
    return spatialLoad((xy/block)*block+block/2,true);
}
float4 packageSpatial(int id,int2 xy,float4 center) {
    if(id==19) return effect_mosaic(xy,center);
    return center;
}
