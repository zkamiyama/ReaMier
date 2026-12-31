#include "../../../tools/effects/alpha_convert/effect.slang"
#include "../../../tools/effects/audio_display/effect.slang"
#include "../../../tools/effects/beam/effect.slang"
#include "../../../tools/effects/bend/effect.slang"
#include "../../../tools/effects/bevel/effect.slang"
#include "../../../tools/effects/bezier_warp/effect.slang"
#include "../../../tools/effects/bilateral_blur/effect.slang"
#include "../../../tools/effects/blend_modes/effect.slang"
#include "../../../tools/effects/block_dissolve/effect.slang"
#include "../../../tools/effects/block_reveal/effect.slang"
#include "../../../tools/effects/blue_noise/effect.slang"
#include "../../../tools/effects/bokeh_blur/effect.slang"
#include "../../../tools/effects/box_blur/effect.slang"
#include "../../../tools/effects/brush_strokes/effect.slang"
#include "../../../tools/effects/cartoon/effect.slang"
#include "../../../tools/effects/caustics/effect.slang"
#include "../../../tools/effects/cdl/effect.slang"
#include "../../../tools/effects/cell_pattern/effect.slang"
#include "../../../tools/effects/channel_mixer/effect.slang"
#include "../../../tools/effects/checkerboard/effect.slang"
#include "../../../tools/effects/chroma_key/effect.slang"
#include "../../../tools/effects/chroma_smoothing/effect.slang"
#include "../../../tools/effects/chromatic_aberration/effect.slang"
#include "../../../tools/effects/cloner/effect.slang"
#include "../../../tools/effects/color_adaptation/effect.slang"
#include "../../../tools/effects/color_bars/effect.slang"
#include "../../../tools/effects/color_dip/effect.slang"
#include "../../../tools/effects/color_shift/effect.slang"
#include "../../../tools/effects/color_smooth/effect.slang"
#include "../../../tools/effects/corner_pin/effect.slang"
#include "../../../tools/effects/crop/effect.slang"
#include "../../../tools/effects/cross_blur/effect.slang"
#include "../../../tools/effects/curves/effect.slang"
#include "../../../tools/effects/despill/effect.slang"
#include "../../../tools/effects/difference_matte/effect.slang"
#include "../../../tools/effects/directional_blur/effect.slang"
#include "../../../tools/effects/directional_slide/effect.slang"
#include "../../../tools/effects/displacement_map/effect.slang"
#include "../../../tools/effects/dither/effect.slang"
#include "../../../tools/effects/dot_matrix/effect.slang"
#include "../../../tools/effects/dust_removal/effect.slang"
#include "../../../tools/effects/edge_color_extend/effect.slang"
#include "../../../tools/effects/edge_light/effect.slang"
#include "../../../tools/effects/ellipse/effect.slang"
#include "../../../tools/effects/emboss/effect.slang"
#include "../../../tools/effects/false_color/effect.slang"
#include "../../../tools/effects/feather_matte/effect.slang"
#include "../../../tools/effects/film_burn/effect.slang"
#include "../../../tools/effects/film_gate_weave/effect.slang"
#include "../../../tools/effects/fisheye/effect.slang"
#include "../../../tools/effects/flow/effect.slang"
#include "../../../tools/effects/four_color_gradient/effect.slang"
#include "../../../tools/effects/fractal/effect.slang"
#include "../../../tools/effects/fractal_noise/effect.slang"
#include "../../../tools/effects/gamut_compression/effect.slang"
#include "../../../tools/effects/gaussian_blur/effect.slang"
#include "../../../tools/effects/glow/effect.slang"
#include "../../../tools/effects/gradient_edge/effect.slang"
#include "../../../tools/effects/gradient_map/effect.slang"
#include "../../../tools/effects/gradient_mesh/effect.slang"
#include "../../../tools/effects/gradient_ramp/effect.slang"
#include "../../../tools/effects/gradient_wipe/effect.slang"
#include "../../../tools/effects/grid/effect.slang"
#include "../../../tools/effects/grid_displace/effect.slang"
#include "../../../tools/effects/hair/effect.slang"
#include "../../../tools/effects/halftone/effect.slang"
#include "../../../tools/effects/high_pass/effect.slang"
#include "../../../tools/effects/image_tiles/effect.slang"
#include "../../../tools/effects/iris/effect.slang"
#include "../../../tools/effects/kaleidoscope/effect.slang"
#include "../../../tools/effects/kuwahara/effect.slang"
#include "../../../tools/effects/laplacian/effect.slang"
#include "../../../tools/effects/lens/effect.slang"
#include "../../../tools/effects/lens_flare/effect.slang"
#include "../../../tools/effects/lens_reveal/effect.slang"
#include "../../../tools/effects/lift_gamma_gain/effect.slang"
#include "../../../tools/effects/light_rays/effect.slang"
#include "../../../tools/effects/light_sweep/effect.slang"
#include "../../../tools/effects/lightning/effect.slang"
#include "../../../tools/effects/linear_wipe/effect.slang"
#include "../../../tools/effects/local_contrast/effect.slang"
#include "../../../tools/effects/luma_fade/effect.slang"
#include "../../../tools/effects/luma_key/effect.slang"
#include "../../../tools/effects/luma_roll_off/effect.slang"
#include "../../../tools/effects/luma_to_alpha/effect.slang"
#include "../../../tools/effects/matte_cleanup/effect.slang"
#include "../../../tools/effects/matte_morphology/effect.slang"
#include "../../../tools/effects/matte_open_close/effect.slang"
#include "../../../tools/effects/median_filter/effect.slang"
#include "../../../tools/effects/mesh_warp/effect.slang"
#include "../../../tools/effects/mirror/effect.slang"
#include "../../../tools/effects/mosaic/effect.slang"
#include "../../../tools/effects/noise/effect.slang"
#include "../../../tools/effects/offset/effect.slang"
#include "../../../tools/effects/oil_paint/effect.slang"
#include "../../../tools/effects/outline/effect.slang"
#include "../../../tools/effects/page_curl/effect.slang"
#include "../../../tools/effects/particles/effect.slang"
#include "../../../tools/effects/pinch/effect.slang"
#include "../../../tools/effects/pixel_sort/effect.slang"
#include "../../../tools/effects/polar_coordinates/effect.slang"
#include "../../../tools/effects/push/effect.slang"
#include "../../../tools/effects/radial_blur/effect.slang"
#include "../../../tools/effects/radial_ramp/effect.slang"
#include "../../../tools/effects/radial_rays/effect.slang"
#include "../../../tools/effects/radial_wipe/effect.slang"
#include "../../../tools/effects/radio_waves/effect.slang"
#include "../../../tools/effects/raindrops/effect.slang"
#include "../../../tools/effects/raster_wave/effect.slang"
#include "../../../tools/effects/readout/effect.slang"
#include "../../../tools/effects/rgb_threshold/effect.slang"
#include "../../../tools/effects/ripple/effect.slang"
#include "../../../tools/effects/rough_edges/effect.slang"
#include "../../../tools/effects/scanlines/effect.slang"
#include "../../../tools/effects/scatter/effect.slang"
#include "../../../tools/effects/selective_color/effect.slang"
#include "../../../tools/effects/shadow/effect.slang"
#include "../../../tools/effects/shape_fill/effect.slang"
#include "../../../tools/effects/shape_stroke/effect.slang"
#include "../../../tools/effects/sharpen/effect.slang"
#include "../../../tools/effects/slant/effect.slang"
#include "../../../tools/effects/smear/effect.slang"
#include "../../../tools/effects/sobel_edges/effect.slang"
#include "../../../tools/effects/split/effect.slang"
#include "../../../tools/effects/split_toning/effect.slang"
#include "../../../tools/effects/spotlight/effect.slang"
#include "../../../tools/effects/starfield/effect.slang"
#include "../../../tools/effects/stripes/effect.slang"
#include "../../../tools/effects/strobe/effect.slang"
#include "../../../tools/effects/surface_lighting/effect.slang"
#include "../../../tools/effects/surface_projection/effect.slang"
#include "../../../tools/effects/texturize/effect.slang"
#include "../../../tools/effects/threads/effect.slang"
#include "../../../tools/effects/tile/effect.slang"
#include "../../../tools/effects/turbulence/effect.slang"
#include "../../../tools/effects/turbulent_displace/effect.slang"
#include "../../../tools/effects/twirl/effect.slang"
#include "../../../tools/effects/unsharp_mask/effect.slang"
#include "../../../tools/effects/vector_warp/effect.slang"
#include "../../../tools/effects/venetian_blinds/effect.slang"
#include "../../../tools/effects/vignette/effect.slang"
#include "../../../tools/effects/voronoi/effect.slang"
#include "../../../tools/effects/warp/effect.slang"
#include "../../../tools/effects/weather/effect.slang"
#include "../../../tools/effects/white_balance/effect.slang"
#include "../../../tools/effects/zoom_blur/effect.slang"
float4 packageGradient(int id,float4 x,float4 y,float4 z,float4 a,float2 extra) {
    if(id==159) return gradient_gradient_wipe(x,y,z,a,extra);
    return x;
}
float4 packageSpatial(int id,int2 xy,float4 center) {
    if(id==116) return effect_alpha_convert(xy,center);
    if(id==101) return effect_audio_display(xy,center);
    if(id==86) return effect_beam(xy,center);
    if(id==69) return effect_bend(xy,center);
    if(id==60) return effect_bevel(xy,center);
    if(id==79) return effect_bezier_warp(xy,center);
    if(id==119) return effect_bilateral_blur(xy,center);
    if(id==158) return effect_blend_modes(xy,center);
    if(id==163) return effect_block_dissolve(xy,center);
    if(id==55) return effect_block_reveal(xy,center);
    if(id==141) return effect_blue_noise(xy,center);
    if(id==120) return effect_bokeh_blur(xy,center);
    if(id==12) return effect_box_blur(xy,center);
    if(id==58) return effect_brush_strokes(xy,center);
    if(id==57) return effect_cartoon(xy,center);
    if(id==95) return effect_caustics(xy,center);
    if(id==107) return effect_cdl(xy,center);
    if(id==83) return effect_cell_pattern(xy,center);
    if(id==108) return effect_channel_mixer(xy,center);
    if(id==35) return effect_checkerboard(xy,center);
    if(id==151) return effect_chroma_key(xy,center);
    if(id==121) return effect_chroma_smoothing(xy,center);
    if(id==137) return effect_chromatic_aberration(xy,center);
    if(id==184) return effect_cloner(xy,center);
    if(id==113) return effect_color_adaptation(xy,center);
    if(id==140) return effect_color_bars(xy,center);
    if(id==167) return effect_color_dip(xy,center);
    if(id==41) return effect_color_shift(xy,center);
    if(id==53) return effect_color_smooth(xy,center);
    if(id==63) return effect_corner_pin(xy,center);
    if(id==133) return effect_crop(xy,center);
    if(id==44) return effect_cross_blur(xy,center);
    if(id==103) return effect_curves(xy,center);
    if(id==154) return effect_despill(xy,center);
    if(id==153) return effect_difference_matte(xy,center);
    if(id==14) return effect_directional_blur(xy,center);
    if(id==164) return effect_directional_slide(xy,center);
    if(id==73) return effect_displacement_map(xy,center);
    if(id==130) return effect_dither(xy,center);
    if(id==145) return effect_dot_matrix(xy,center);
    if(id==49) return effect_dust_removal(xy,center);
    if(id==156) return effect_edge_color_extend(xy,center);
    if(id==89) return effect_edge_light(xy,center);
    if(id==85) return effect_ellipse(xy,center);
    if(id==45) return effect_emboss(xy,center);
    if(id==109) return effect_false_color(xy,center);
    if(id==157) return effect_feather_matte(xy,center);
    if(id==54) return effect_film_burn(xy,center);
    if(id==139) return effect_film_gate_weave(xy,center);
    if(id==138) return effect_fisheye(xy,center);
    if(id==74) return effect_flow(xy,center);
    if(id==82) return effect_four_color_gradient(xy,center);
    if(id==84) return effect_fractal(xy,center);
    if(id==48) return effect_fractal_noise(xy,center);
    if(id==111) return effect_gamut_compression(xy,center);
    if(id==13) return effect_gaussian_blur(xy,center);
    if(id==47) return effect_glow(xy,center);
    if(id==125) return effect_gradient_edge(xy,center);
    if(id==104) return effect_gradient_map(xy,center);
    if(id==146) return effect_gradient_mesh(xy,center);
    if(id==37) return effect_gradient_ramp(xy,center);
    if(id==159) return effect_gradient_wipe(xy,center);
    if(id==36) return effect_grid(xy,center);
    if(id==78) return effect_grid_displace(xy,center);
    if(id==100) return effect_hair(xy,center);
    if(id==129) return effect_halftone(xy,center);
    if(id==126) return effect_high_pass(xy,center);
    if(id==99) return effect_image_tiles(xy,center);
    if(id==162) return effect_iris(xy,center);
    if(id==77) return effect_kaleidoscope(xy,center);
    if(id==132) return effect_kuwahara(xy,center);
    if(id==122) return effect_laplacian(xy,center);
    if(id==66) return effect_lens(xy,center);
    if(id==90) return effect_lens_flare(xy,center);
    if(id==168) return effect_lens_reveal(xy,center);
    if(id==105) return effect_lift_gamma_gain(xy,center);
    if(id==92) return effect_light_rays(xy,center);
    if(id==91) return effect_light_sweep(xy,center);
    if(id==94) return effect_lightning(xy,center);
    if(id==160) return effect_linear_wipe(xy,center);
    if(id==127) return effect_local_contrast(xy,center);
    if(id==166) return effect_luma_fade(xy,center);
    if(id==152) return effect_luma_key(xy,center);
    if(id==110) return effect_luma_roll_off(xy,center);
    if(id==115) return effect_luma_to_alpha(xy,center);
    if(id==155) return effect_matte_cleanup(xy,center);
    if(id==18) return effect_matte_morphology(xy,center);
    if(id==123) return effect_matte_open_close(xy,center);
    if(id==15) return effect_median_filter(xy,center);
    if(id==135) return effect_mesh_warp(xy,center);
    if(id==42) return effect_mirror(xy,center);
    if(id==19) return effect_mosaic(xy,center);
    if(id==32) return effect_noise(xy,center);
    if(id==65) return effect_offset(xy,center);
    if(id==131) return effect_oil_paint(xy,center);
    if(id==124) return effect_outline(xy,center);
    if(id==80) return effect_page_curl(xy,center);
    if(id==97) return effect_particles(xy,center);
    if(id==134) return effect_pinch(xy,center);
    if(id==128) return effect_pixel_sort(xy,center);
    if(id==64) return effect_polar_coordinates(xy,center);
    if(id==165) return effect_push(xy,center);
    if(id==117) return effect_radial_blur(xy,center);
    if(id==38) return effect_radial_ramp(xy,center);
    if(id==150) return effect_radial_rays(xy,center);
    if(id==161) return effect_radial_wipe(xy,center);
    if(id==87) return effect_radio_waves(xy,center);
    if(id==96) return effect_raindrops(xy,center);
    if(id==40) return effect_raster_wave(xy,center);
    if(id==102) return effect_readout(xy,center);
    if(id==56) return effect_rgb_threshold(xy,center);
    if(id==71) return effect_ripple(xy,center);
    if(id==50) return effect_rough_edges(xy,center);
    if(id==33) return effect_scanlines(xy,center);
    if(id==51) return effect_scatter(xy,center);
    if(id==112) return effect_selective_color(xy,center);
    if(id==61) return effect_shadow(xy,center);
    if(id==148) return effect_shape_fill(xy,center);
    if(id==149) return effect_shape_stroke(xy,center);
    if(id==46) return effect_sharpen(xy,center);
    if(id==43) return effect_slant(xy,center);
    if(id==75) return effect_smear(xy,center);
    if(id==17) return effect_sobel_edges(xy,center);
    if(id==70) return effect_split(xy,center);
    if(id==114) return effect_split_toning(xy,center);
    if(id==93) return effect_spotlight(xy,center);
    if(id==147) return effect_starfield(xy,center);
    if(id==144) return effect_stripes(xy,center);
    if(id==62) return effect_strobe(xy,center);
    if(id==52) return effect_surface_lighting(xy,center);
    if(id==81) return effect_surface_projection(xy,center);
    if(id==59) return effect_texturize(xy,center);
    if(id==88) return effect_threads(xy,center);
    if(id==76) return effect_tile(xy,center);
    if(id==143) return effect_turbulence(xy,center);
    if(id==72) return effect_turbulent_displace(xy,center);
    if(id==67) return effect_twirl(xy,center);
    if(id==16) return effect_unsharp_mask(xy,center);
    if(id==136) return effect_vector_warp(xy,center);
    if(id==39) return effect_venetian_blinds(xy,center);
    if(id==34) return effect_vignette(xy,center);
    if(id==142) return effect_voronoi(xy,center);
    if(id==68) return effect_warp(xy,center);
    if(id==98) return effect_weather(xy,center);
    if(id==106) return effect_white_balance(xy,center);
    if(id==118) return effect_zoom_blur(xy,center);
    return center;
}
