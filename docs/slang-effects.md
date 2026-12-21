# Slang effect catalog

Select a Video take or track and choose **More FX...** in Effect Controls.
ReaMier saves the effect stack in the project. Use **Pub** to expose a parameter
to REAPER. Legacy JSFX run before the internal stack.

[Adding an effect](effect-development.md) · [References and planned effects](effect-references.md)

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
