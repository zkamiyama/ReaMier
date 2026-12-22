# Add a catalog effect

Edit the single descriptor at `tools/effects/<key>/effect.lua`. The build
generator produces the Lua controls and C++ registry from those descriptors.
Projects store `reamier.<key>` and stable parameter keys. Ordinary edits
require no REAPER FX instance. The first key on an independently editable scalar
creates one `video_control_v1.jsfx` receiver and binds its normalized Value
envelope by GUID. The generated native-curve eligibility is shared by C++ and
Lua. Color groups, dedicated editors, ordered inputs, track references and
categorical selectors keep their own internal controls instead. User UI
profiles can restrict new envelope creation but do not replace the native
source of an already bound eligible scalar. Obsolete non-scalar binding
tokens do not take ownership of any host FX.
Time Remap uses a separate instance of the same file and its Source Time
envelope. A take stores the matching GUID in `P_EXT:ReaMier.timeRemap`.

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
schema. The number of fields is independent of the JSFX slider count.

Spatial packages declare a vertical halo. Check boundaries, short final
strips, nonuniform alpha and cumulative support across consecutive filters.

Verification separates model proofs, C++ conformance, analytic pixel checks
against each backend, and native acceptance. The GPU test runs the same
independent numeric oracle and rejects CPU fallback; CPU/Vulkan agreement
alone is not a color-correctness oracle. Native acceptance should verify
take and track insertion in an actual REAPER session, disabled effects,
keyframes, Undo/redo, saved/reopened project, and render output before comparing
physical GPU performance or estimating parity with the reference apps.

## Panel and Viewer declarations

For a registered service such as `reamier.beam`, the panel reads optional
`tools/effects/beam/ui.lua` and `tools/effects/beam/viewer.lua` at startup.
Use one declaration per line with single-quoted literal arguments. Each
file may contain up to 16 KiB. The reader accepts comments and validates
field names against the catalog. It never runs the files as Lua programs.
An invalid file falls back to the bundled version, then to the standard controls.

To customize a registered effect without a rebuild, put a UTF-8 declaration
in `ReaMier/effects/<key>/ui.lua` or `viewer.lua` under the REAPER resource
directory. Press **Reload UI** to re-read both sets of declarations. Each
override replaces its whole file independently. The panel lists invalid
paths after reload. Remove an override and reload to restore the bundled UI.

For example, this complete Beam panel adds a two-axis control for the
start position while retaining the profile editor.

```lua
group('始点','start_x')
pad('start_x','start_y')
group('Appearance','width_px')
editor('profile')
```

A pad binds two distinct continuous parameters in the same effect.
Horizontal and vertical positions span the declared numeric limits.
A panel may include four pads. Clicking writes both values as one edit.
For new kernels, see the build-time package format below.

- `group('Endpoints','start_x')` adds a heading before the named field.
- `wheel('Gain','gain_r')` binds an adjacent RGB triplet to a color wheel.
- `editor('profile')` selects the registered size, opacity and color editor
  for Beam or Particles. Other editors require matching kernel support.
- `point('start_x','start_y')` in viewer.lua binds two adjacent normalized
  controls to a draggable Viewer handle. Up to 64 points can be displayed together.
  A drag edits one point. The selected row wins ties.

The host stores stable point IDs in the private stack. A K record has a
position in millionths and three RGB components. An L record adds size and
opacity. For rendering, dense stop indices replace IDs and positions are
normalized. An optional Q record stores two ordered cubic control heights
in millionths. Linear segments use one third and two thirds. The two heights
follow RGB or profile data in the device stream. Each record occupies six
or eight FP32 words after the fixed
parameters. The first and last positions must be 0 and 1. M records carry
columns, rows, channel count and row-major samples. The kernel derives the
channel count from the service and receives dimensions followed by samples.

Readout stores a static H record with width, height, hex-encoded UTF-8 font
family and text, and a hex-encoded 8-bit mask. Three samples fit in one
FP32 integer in the device stream. Mask dimensions precede the packed data.

T records store local seconds and one shape payload with spaces encoded
as tildes. Only D (vertex ID, XY, relative incoming and outgoing XY), F, K/L with optional Q, M and W are accepted inside a key.
Nested timelines are invalid. Interpolate values only if ordered IDs,
dimensions and field sets agree. Otherwise hold until the next key.

A viewer declaration can request one of `overlay('alpha')`, `overlay('edges')`,
`overlay('histogram')`, `overlay('motion')` or `overlay('clipping')`. On a direct Vulkan preview, the compositor copies
the selected catalog stage to transient device buffer 177. The final display
pass reads it as input B. Capture and export requests never enable the
diagnostic. The UI receives no pixel data. Keep overlays out of the
parameter stream and out of cached image data.

## Build a Slang effect package

Copy `tools/effects/invert/` for straight linear RGB or
`tools/effects/mosaic/` for spatial RGBA. Set the directory name and key
to the same lowercase identifier. Choose a unique ID from 1024 to 65535.
Build only trusted sources. Loading a project never compiles shader code.

| File | Contract |
|---|---|
| effect.lua | Return one Lua long string containing the JSON descriptor. |
| effect.slang | Implement the entry point below. |
| ui.lua | Place panel declarations here. |
| viewer.lua | Declare handles and optionally `overlay('package')`. |
| overlay.slang | Define `float4 overlay_<key>(float4 shown,float4 stage,int2 xy)` for preview only. Stage contains premultiplied RGBA and shown contains display RGB. |
| tests/defaults.json | Give expected results for black and white inputs at 50% coverage. Both backends run the fixtures. |

### Point filters

Define `float3 effect_<key>(float3 x,float4 a,float4 b,float alpha,float3 w)`. The first four
parameters are in a and the next four in b. The host supplies coverage in alpha and luminance weights in w. Supply one to eight parameters.
Expected values are straight linear RGB triples. The host retains alpha.

### Spatial filters

Set `"spatial":true` and declare `halo`, the maximum number of extra rows
needed above and below an output strip. Use 0 for same-row access or
4096 for arbitrary input rows. Underestimating this bound can cause seams.

Define `float4 effect_<key>(int2 xy,float4 center)`. Coordinates are global
pixels. Read the immutable input with `spatialLoad(xy,true)` for clamped
edges or `spatialLoad(xy,false)` for transparent edges. Use `spatialBilinear`
for fractional coordinates. Read one to 64 scalar parameters with zero-based
`control(i)`. Input, output and expected fixtures are premultiplied RGBA.
See `tests/sdk/coverage_shift/` for a filter that changes alpha.

### Temporal filters

Copy `tools/effects/frame_difference/`. Set group to `Time` and select
a `temporal` mode. The host requests the chosen upstream prefix at the
specified step, clamps past requests to the start and applies Mix once.
The shader entry is `float4 effect_<key>(int2 xy,float4 x,float4 y,float4 z,float4 a)`.
The four controls in a begin with Step and Mix. Use premultiplied RGBA fixtures.

| Mode | Inputs after current pixel x |
|---|---|
| past, pair | Previous y, with future z for pair |
| absolute | Frame selected by control 3 |
| sequence, average, trail | Past y and accumulated z, count in control 3 |
| decay | Past y and accumulated z, decay and count in controls 3 and 4 |
| motion, flow, stabilize | Past or future y and a motion field, search and amount in controls 3 and 4 |

Stabilize accepts a fifth host control for rotation and scale. Use
`timeVector(xy)` for block motion and `timeSample(q,otherFrame)` for sampling.
### Additional inputs and payloads

All 183 catalog shaders live in their package directory. Spatial packages
can declare a zero-based `input` index pointing at a track selector. Use
`mapFX` to sample that image. The seven-control gradient layout also binds
a third image through `gradient_<key>`. See `gradient_wipe` for the exact ABI.
Use `passes` with `box` or `gaussian` for separable passes. A dynamic halo
can use `first`, `second`, `twice`, `half` or `directional`, as defined
in the generator. The `editor` field selects a supported payload layout.
New kinds of payloads or scheduling require host changes.

Each parameter uses the catalog order of key, label,
default, minimum, maximum, step and optional choice array. Use a step of
one for integers. Keep names and keys stable after shipping. The host
routes the resulting controls through the same edit, keyframe, persistence and
Undo paths as the built-in effects. Native envelopes are created automatically
only for the eligible scalar fields when the first key is added.

Run `python3 tools/generate_point_effects.py` and commit the generated
adapters, package shader and test cases. Run `bash formal/check.sh`, rebuild,
then run the CPU and software Vulkan catalog tests. Use Reload UI for
panel-only edits after installation. A kernel or schema change requires
a rebuild. The SDK does not execute arbitrary Lua callbacks.


### 色のスウォッチ宣言

`color('Low','low_r')` は連続する RGB 3成分を、ひとつの色行に表示する任意の UI 宣言です。`*_r/g/b`、`*_red/green/blue`、`red/green/blue` の順序に対応します。パラメーターID、保存形式、描画や各チャンネルのキーは変わりません。色を表す項目にだけ使い、行列・ゲイン・しきい値などには使いません。
### Fixed vector eligibility

`tools/fixed_vectors.json` is the stock host allowlist. An entry pins the
engine component IDs, arity and normalization ranges. The same generated
registry exposes the individual receivers to Lua and the renderer; an
override UI layout does not grant automation eligibility. XY and RGB are
shipped. Arity 4 is verified in the transaction model but no stock RGBA
property is declared. An independent Alpha, Merge amount or Mix is not an
RGB component.

An explicit first group key allocates independent REAPER receivers only at
the chosen local time (no implicit t=0). Newly eligible component bindings
emit the optional `V <component> <min> <max>` record referencing the just
serialized `P` binding. Only an exact pinned range is read as a new
component receiver; older obsolete GUIDs stay inert. C++ split serialization
preserves the marker. Transform Position continues to accept its older scalar
bindings. For a range change, migrate authored envelopes before enabling a
new range; do not reinterpret normalized Arrange values.

A whole vector writes its owner only once, after generation of all component
keys succeeds. The track/item snapshot is bounded; an incomplete snapshot,
foreign/missing envelope or unsupported automation item causes a safe refusal.
Before restoring a chunk, the panel compares the full owner and reverses
successful new-receiver allocations (by GUID) or point writes narrowly.
An unchanged owner needs no rewrite. On a Video track, new receivers go
directly before the stock last Audio Gate to avoid a separate Reorder FX undo.
The only permitted byte difference on verified track restore is the observed
REAPER default top-level `LANEREC -1 -1 -1 0` inserted between its
`FIXEDLANES` and `REC` headers. A nondefault or nested line, FX, GUID,
visibility, activity and point changes are never masked.
Preserve native point shape/tension and independent envelope visibility. Keep
ramp topology and shape-frame interpolation out of this model.

### Scene-linear color editor contract

Named RGB groups alone do not imply scene-linear color. Use the optional literal
`color('Label','first_r','scene_linear')` only where the effect’s shader evaluates
the triplet in scene-linear composition primaries. The current HDR ranges are
explicitly declared on the Fill and fixed Gradient Map schema, including the
negative domain that was verified in the kernels. Other color groups keep their
original interpretation and schema. No OCIO inverse is used for an edit or pick.

Design references: [Houdini Color Editor](https://www.sidefx.com/docs/houdini/ref/windows/coloreditor)
uses an expanded color UI with original/current and a separate image sampler;
[Blender Color Picker](https://docs.blender.org/manual/en/latest/interface/controls/templates/color_picker.html)
separates scene-linear values from perceptual display; [Krita LUT Management](https://docs.krita.org/en/reference_manual/dockers/lut_management.html)
separates input state from Display/View and exposure.
[OpenColorIO's developer guide](https://opencolorio.readthedocs.io/en/latest/guides/developing/developing.html)
documents applying a cached forward CPU processor for display. ReaMier shares
the completed Viewer's native processor for Original/Current swatches; only
the output chips become SDR display bytes, not the input floats. These stock
HDR triplets are not in the pinned Arrange vector allowlist. Their storage must
never be recast as a normalized [0,1] receiver. Gradient Map's explicit
Color Ramp conversion refuses signed/HDR values without editing the owner;
ordinary normalized ramp point colors still reject out-of-range channels.
Alpha and the separate Mix/dry/wet controls are not part of an RGB edit.
