# Slang effect catalog

Use **+ Color FX…** in Effect Controls on a selected Video take or track. The
same parameter marker JSFX can be added directly in REAPER's FX chain. These
JSFX carry controls, envelopes and saved identity; they do not process audio.
The native renderer evaluates the effect stack, in order, on CPU or Vulkan.
New effects can be bypassed, reset, reordered and duplicated like the existing
effects. Existing REAPER regular wet/delta controls are not used for video.
Unsupported nesting (an FX Container or Input FX) is rejected by the host audit,
rather than silently ignored. Full native REAPER interaction still needs testing.

## Implemented in this batch: 11

All values and ranges below are ReaMier choices except the explicitly credited
Posterize level interval. The links describe reference applications, not
compatibility promises. Input RGB is unpremultiplied and decoded to linear
light in the current primaries (linear Rec.709 or ACEScg/AP1); the result is
encoded to the same working space and multiplied by the original alpha. For
unstyled input without a working profile the boundary is sRGB. This stage
leaves alpha alone, and passes through a zero-alpha sample without dividing or
zeroing its RGB. Some upstream or output conversions have their **own** behavior
for zero-alpha RGB; a preserved point pass is not an end-to-end glow guarantee.

| Effect | Parameters and defaults | Behavior |
|---|---|---|
| Exposure | Exposure 0 EV (−10…10), Offset 0 (−2…2), Gamma 1 (0.25…4) | Multiply by 2^EV, add offset, apply sign-preserving inverse gamma. |
| Contrast | Amount 1 (0…4), Pivot 0.18 (0…1) | Scale the distance from the pivot, with no output gamut clamp. |
| Levels | Input Black 0 and White 1 (each −1…2), Output Black 0 (−2…2), Output White 1 (−2…4), Gamma 1 (0.25…4) | Normalize by the positive input span (at least 10⁻⁶ in the denominator), apply signed inverse gamma, then map to output endpoints. White must exceed black. Outside-range floating values extrapolate. |
| Saturation | Amount 1 (0…4) | Scale chroma away from working-primary luminance. 0 produces grayscale. |
| Hue Rotate | Angle 0° (−180…180) | Rotate around the neutral axis; restore working-primary luminance by adding a neutral offset. Not an HSV or gamut-limited rotation. |
| RGB Gain | Red, Green, Blue gains all 1 (0…8) | Scale each linear-light channel independently. |
| Tint | Black and White RGB, 0/1 per channel (0…1); Mix 1 (0…1) | Map luminance between the two colors and blend. Color controls are scalar RGB channels in this version. Extrapolates in floating storage. |
| Invert | RGB/Red/Green/Blue (default RGB), Mix 1 (0…1) | Blend with 1−x on selected channels. Floating values outside the SDR range are not clipped here. |
| Channel Swizzle | Output red, green, blue; each selects Red, Green, Blue, Alpha, Luminance, Black or White (default R/G/B) | Read each source from the original sample, not sequential reassignment. Alpha selection copies coverage to a color channel; does not replace coverage. |
| Threshold | Level 0.5 (0…1), Softness 0 (0…1) | Compare luminance, or use a smoothstep centered on the level with width Softness. Output neutral 0…1. |
| Posterize | Levels 8 (integer 2…255) | Clamp straight linear RGB to 0…1; quantize to the nearest of N uniformly spaced levels with half-up ties. |

Sliders and app defaults are generated from the manifest. For discrete controls,
fractional evaluated envelope values round to the nearest legal index (half up);
an enum is never interpolated as a mixture of operations. The integer 8/16-bit
working formats still clip and quantize at each stored boundary. Half and float
working formats preserve out-of-range values where the effect allows it, subject
to existing format range, precision, and floating-point limits.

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
| Spatial filters | Box, Gaussian, Directional, Radial, Zoom, Bilateral and Median blur; Bokeh Blur, Sharpen, Unsharp Mask, Emboss, Sobel, Laplacian, Dilate, Erode, Morphological Open/Close, Outline, Glow, Drop Shadow, Mosaic, Gradient Edge, High Pass, Local Contrast, Pixel Sort, Halftone, Dither, Oil Paint, Kuwahara | Radius, angle, sigma, threshold, iterations, edge mode, horizontal/vertical blocks, glow threshold/radius/intensity. Explicit halo bounds; tiled reference for asymmetric input and insufficient halos. Some filters may share an implementation without being offered twice. |
| Coordinates and warp | Mirror, Tile, Crop, Lens Distortion, Pinch, Twirl, Wave, Ripple, Corner Pin, Mesh Warp, Polar Transform, Displacement Map, Vector Warp, Chromatic Aberration, Offset, Rolling Shutter, Fisheye, Page Curl | Global pixel center and normalized anchor; explicit second image and channel; amount, edge policy, mesh/inverse validity; immutable input IDs with cycle rejection. |
| Generators and textures | Gradient Ramp, Checker/Grid, Color Bars, Blue Noise, Fractal Noise, Voronoi, Cell Noise, Turbulence, Stripes, Scanlines, Dot Matrix, Grain, Vignette, Gradient Mesh, Lens Flare, Starfield, Shape Fill, Shape Stroke, Fractal Texture, Radial Rays | Seed, scale, octave count, phase and time; angle, radius, endpoints, blend; deterministic global coordinates across tiles; no browser- or hardware-random seed. |
| Mattes, compositing and transitions | Chroma Key, Luma Key, Difference Matte, Despill, Matte Cleanup, Edge Color Extend, Feather Matte, Blend Modes, Gradient/Image Wipe, Linear Wipe, Radial Wipe, Iris, Block Dissolve, Directional Slide, Push, Venetian Blinds, Luma Fade, Color Dip, Lens Reveal | Threshold, clip/soften, spill color/strength, masks, completion, feather and direction. Define straight versus premultiplied inputs, representative background controls, ROI and black/white-point inversion behavior. Existing dissolve is not a new effect. |
| Time and advanced input | Echo, Temporal Median, Motion Trail, Accumulation, Strobe, Frame Hold, Temporal Denoise, Time Displacement, Adaptive Motion Blur, Flow-based Interpolation, Film Gate Weave, Frame Difference, Temporal Luma Key, Stabilization, Motion Smear, Optical Distortion with Motion Vectors | Explicit requested offsets, frame selection and duration, flow diagnostics, history reset, reverse/random access and incomplete-source fallback. No time approximation substituted for exact source times. |

## Add a point effect

Use a stable new ID and service key in the manifest. Treat a saved JSFX slider
order and semantics as immutable; incompatible revisions need a new identity.
Run python3 tools/generate_point_effects.py to regenerate C++, Slang IDs,
Lua controls and silent audio markers. Register the original kernel mathematics
in point_effects.slang, add distinct non-identity analytic fixtures, and
extend the Lean arity model and oracle. The formal pass checks that generated
files match the manifest. The release archiver requires the generated files in
both packages.

The first point dispatch uses at most eight scalar values in existing reflected
128-byte push constants: four in color, four in inverse_transform, and a
separate effect ID in depth_code. This is **not** another encoded stage
inside the legacy Brightness/Opacity fusion. Materialize this pass before
sampling, outside plugins, following stages or parent composition. Later
effects that need more values, curves, additional images or a stencil require
a typed buffer/resource contract and new acceptance tests rather than squeezing
them into this point ABI.

Verification separates model proofs, C++ conformance, analytic pixel checks
against each backend, and native acceptance. The GPU test runs the same
independent numeric oracle and rejects CPU fallback; CPU/Vulkan agreement
alone is not a color-correctness oracle. Native acceptance should verify
take and track insertion in an actual REAPER session, disabled effects,
keyframes, Undo/redo, saved/reopened project, and render output before comparing
physical GPU performance or estimating parity with the reference apps.
