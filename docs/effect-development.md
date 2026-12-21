# Add a catalog effect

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
These declarations cannot register a new rendering kernel.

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
