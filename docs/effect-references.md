# Effect references and planned work

## Evidence from the reference tools

- Adobe's [effect inventory](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/effects-and-animation-presets/effect-list.html)
  establishes categories and supported features, not parameter defaults.
  [Color correction](https://helpx.adobe.com/after-effects/desktop/adjust-colors/work-with-color-correction-effects/color-correction-effects.html)
  establishes Exposure/Offset/Gamma, input/output points for Levels, tonal
  controls, Hue/Saturation/Lightness and color mapping controls. The
  [channel effects](https://helpx.adobe.com/ca/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/channel-effects.html)
  document Invert channel/blend controls and channel routing. The
  [stylize effects](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/stylize-effects.html)
  document Posterize's 2–255 level interval.
- The [AviUtl author site](https://spring-fragrance.mints.ne.jp/aviutl/) links
  ExEdit2. Its author-written bundled text is browsable through a
  [nonofficial mirror](https://docs.aviutl2.jp/usage). It informed the separation
  of color-space/clipping controls, gradient color interpolation, blur extent,
  masks and grayscale-image wipes. Exact native slider bounds/defaults were not
  verified there, and none are attributed to AviUtl2 in this table.
- For later work, Adobe's [blur/sharpen](https://helpx.adobe.com/ca/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/blur-sharpen-effects.html),
  [generate](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/generate-effects.html),
  [distort](https://helpx.adobe.com/uk/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/distort-effects.html),
  [matte](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/matte-effects.html)
  and [transition](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/transition-effects.html)
  document candidate controls such as radius, repeated edge pixels, radial
  center, directional angle, gradient endpoint positions, corner pins, mask
  softness, transition completion, direction and feather.

## Separate implementation batches

This list is exploration and implementation order, **not** a list of shipped
effects or a target count padded with variants. Pair the references with small
ReaMier-first controls, and combine synonymous features as modes where
appropriate. Count only distinct dispatches or graph operations with usable
controls, docs and passing reference tests.

| Batch | Candidate work (not shipped) | Representative controls and new contracts |
|---|---|---|
| More color and channels | Curves, Gradient Map, Tritone, Color Balance, Lift/Gamma/Gain, White Balance, CDL, Channel Mixer, False Color, Color Replace, Luma Roll-off, Gamut Compression, Selective Color, Color Adaptation, Chroma Smoothing, Split Toning, Luma-to-Alpha, Unpremultiply/Premultiply utility | Monotonic curves and bounded LUT interpolation; lift/gamma/gain triplets; target color, similarity, softness; explicit alpha conventions. Grayscale remains a Saturation setting. |
| Spatial filters | Radial, Zoom, Bilateral and Bokeh blur; Sharpen, Emboss, Laplacian, Morphological Open/Close, Outline, Glow, Drop Shadow, Gradient Edge, High Pass, Local Contrast, Pixel Sort, Halftone, Dither, Oil Paint, Kuwahara | Radius, angle, sigma, threshold, iterations, edge mode, horizontal/vertical blocks, glow threshold/radius/intensity. Explicit halo bounds; tiled reference for asymmetric input and insufficient halos. Some filters may share an implementation without being offered twice. |
| Coordinates and warp | Mirror, Tile, Crop, Lens Distortion, Pinch, Twirl, Wave, Ripple, Corner Pin, Mesh Warp, Polar Transform, Displacement Map, Vector Warp, Chromatic Aberration, Offset, Rolling Shutter, Fisheye, Page Curl | Global pixel center and normalized anchor; explicit second image and channel; amount, edge policy, mesh/inverse validity; immutable input IDs with cycle rejection. |
| Generators and textures | Gradient Ramp, Checker/Grid, Color Bars, Blue Noise, Fractal Noise, Voronoi, Cell Noise, Turbulence, Stripes, Scanlines, Dot Matrix, Grain, Vignette, Gradient Mesh, Lens Flare, Starfield, Shape Fill, Shape Stroke, Fractal Texture, Radial Rays | Seed, scale, octave count, phase and time; angle, radius, endpoints, blend; deterministic global coordinates across tiles; no browser- or hardware-random seed. |
| Mattes, compositing and transitions | Chroma Key, Luma Key, Difference Matte, Despill, Matte Cleanup, Edge Color Extend, Feather Matte, Blend Modes, Gradient/Image Wipe, Linear Wipe, Radial Wipe, Iris, Block Dissolve, Directional Slide, Push, Venetian Blinds, Luma Fade, Color Dip, Lens Reveal | Threshold, clip/soften, spill color/strength, masks, completion, feather and direction. Define straight versus premultiplied inputs, representative background controls, ROI and black/white-point inversion behavior. Existing dissolve is not a new effect. |
| Time and advanced input | Echo, Temporal Median, Motion Trail, Accumulation, Strobe, Frame Hold, Temporal Denoise, Time Displacement, Adaptive Motion Blur, Flow-based Interpolation, Film Gate Weave, Frame Difference, Temporal Luma Key, Stabilization, Motion Smear, Optical Distortion with Motion Vectors | Explicit requested offsets, frame selection and duration, flow diagnostics, history reset, reverse/random access and incomplete-source fallback. No time approximation substituted for exact source times. |
