# Slang effect catalog

Use **+ More FX…** in Effect Controls on a selected Video take or track. The
same parameter marker JSFX can be added directly in REAPER's FX chain. These
JSFX carry controls, envelopes and saved identity; they do not process audio.
The native renderer evaluates the effect stack, in order, on CPU or Vulkan.
New effects can be bypassed, reset, reordered and duplicated like the existing
effects. Existing REAPER regular wet/delta controls are not used for video.
Unsupported nesting (an FX Container or Input FX) is rejected by the host audit,
rather than silently ignored. Full native REAPER interaction still needs testing.

## Color and channel batch: 11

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

## Spatial batch: 8

The eight distinct effects below sample a **materialized, immutable** input.
They operate on premultiplied samples in the current working space (choose a
linear working profile for linear-light filtering). Unlike the earlier point
batch these do not implicitly decode an encoded profile around every tap.
**Repeat** clamps taps to the nearest canvas pixel; **Transparent** supplies
zero RGBA outside the canvas. Filter support and Mosaic grids are measured in
global project pixels, never in strip-local coordinates. Radius and block sizes
are discrete (nearest integer, half-up).

| Effect | Default controls and ReaMier bounds | Behavior |
|---|---|---|
| Box Blur | Horizontal and vertical radii 2 px each (0…8), Edges Repeat | Uniform rectangular average of premultiplied RGB and coverage. Set both radii to 0 for identity. |
| Gaussian Blur | Radius 3 px (0…8), Sigma 1.2 px (0.25…8), Edges Repeat | Normalized Gaussian over a bounded square; radius truncates support and sigma controls falloff. Alpha is filtered with color. |
| Directional Blur | Half Length 3 px (0…8), Direction 0° (−180…180), Edges Repeat | Average uniformly spaced symmetric taps along the angle, with bilinear reconstruction. At 0° the path is horizontal; positive angles rotate toward increasing screen Y. |
| Median Filter | Mix 1 (0…1), Edges Repeat | Fixed 3×3 component-wise median; Mix blends with the center. |
| Unsharp Mask | Radius 2 px (0…8), Amount 0.8 (0…4), Threshold 0.02 (0…1), Edges Repeat | Subtract the neighborhood's alpha-weighted color and add back scaled detail per channel when its magnitude meets Threshold. Keeps center coverage. |
| Sobel Edges | Strength 1 (0…4), Mix 1 (0…1), Edges Repeat | 3×3 Sobel gradient magnitude of premultiplied working luminance, shown as neutral intensity with center coverage. |
| Matte Morphology | Radius 1 px (0…8), Expand/Contract (default Expand), Edges Transparent | Expand takes the largest-alpha tap and its color; center wins ties, then row order. Contract reduces center coverage to the lowest alpha, preserving its straight RGB where defined. Two modes of one effect, not a doubled count. |
| Mosaic | Block Width and Height 8 px each (1…16) | Use the center sample of a canvas-anchored block; the last partial block clamps at the canvas boundary. No per-block averaging. |

The CPU reference renders a full image. Vulkan retains conservative full-width
strips and adds upstream vertical support as each spatial pass runs. The
compositor discards exploratory strips whose requested neighbor halo was too
small and retries before publishing their cropped centers. It sums the support
of stacked effects even across a point stage; using only the largest radius
would produce seams. This is **not** a new arbitrary-graph ROI API or a claim
that every CPU or external-effect allocation is cropped.

Box and Gaussian use a horizontal pass followed by a vertical pass, with
the same bounded radius controls as before. A radius-8 square visits 17 + 17
taps rather than a 17×17 footprint. Gaussian weights are normalized once by
the host. The horizontal result is FP32 (including for an 8-/16-bit comp), and
only the vertical result is written at the requested precision. A horizontal
radius of zero skips that identity pass but keeps the final precision write.
Horizontal filtering adds no vertical halo; vertical filtering adds the
original radius. Transparent outside samples keep their weights, so borders
are not implicitly renormalized. Unsharp Mask and the other spatial effects
retain their existing passes. Vulkan uses the same ping-pong buffer roles,
but the FP32 horizontal plane is wider than packed integer/half storage.
Existing allocation limits and strip retry logic still apply.

The separable and direct forms are mathematically equivalent; finite floating
operation order can differ. Tests use independent two-dimensional references
at bounded tolerance and explicit integer-rounding fixtures. For example,
three source row sums of 1, 1 and 3 integer codes under a 3×3 box must round
5/9 to one only at the final write; rounding each horizontal row first gives
the wrong output of zero. This is not a playback, high-radius filter or
physical-GPU performance guarantee.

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

## Add a catalog effect

Use a stable new ID and service key in the manifest. Treat a saved JSFX slider
order and semantics as immutable; incompatible revisions need a new identity.
Run python3 tools/generate_point_effects.py to regenerate C++, Slang IDs,
Lua controls and silent audio markers. Register the original kernel mathematics
in point_effects.slang, add distinct non-identity analytic fixtures, and
extend the Lean arity model and oracle. The formal pass checks that generated
files match the manifest. The release archiver requires the generated files in
both packages.

Each dispatch carries a span into an immutable stream of FP32 values. The
reflected 128-byte push block stores the base and count in words in
`parameter_span.xy`. The CPU binds one record at offset zero. Vulkan binds
the current bank's mapped storage buffer at binding 2. Mask compositing uses
that slot in separate passes. A whole record must fit the device's storage
range and the renderer's memory budget. A full page ends the current batch.
The next page can be reused after its last timeline value completes, or after
the fence path retires the previous submission.

Catalog values follow manifest order. Gaussian taps follow the three blur
controls. Affine passes start with eight transform coefficients followed by
any fused scalar gains. Audio Display accepts additional contiguous
`band_8`, `band_9`, ... values through the renderer API. Effect Controls reads the full
schema. The legacy JSFX adapter exposes its original prefix (up to 64).
Each explicitly published parameter gets a separate normalized envelope.

For a spatial effect set spatial=true, implement its original kernel in
spatial_effects.slang, and add its maximum vertical support to
spatial_footprint.hpp and the independent Lean/fixture oracle. The spatial
opcode is distinct from the point opcode and from the existing fusion encoding.
Sampling uses a separate output and does not mutate its current source.
If your effect cannot bound its footprint, disable strip routing instead of
assuming its neighborhood fits. In addition to ordinary numeric tests, verify
top, bottom, short final strips, nonuniform alpha, and cross-stage support.

Verification separates model proofs, C++ conformance, analytic pixel checks
against each backend, and native acceptance. The GPU test runs the same
independent numeric oracle and rejects CPU fallback; CPU/Vulkan agreement
alone is not a color-correctness oracle. Native acceptance should verify
take and track insertion in an actual REAPER session, disabled effects,
keyframes, Undo/redo, saved/reopened project, and render output before comparing
physical GPU performance or estimating parity with the reference apps.
