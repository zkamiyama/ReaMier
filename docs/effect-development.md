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
