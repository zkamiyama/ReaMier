# Phase 11: Vulkan Video preflight for the native Viewer

**Decision: blocked on a coherent Vulkan-enabled FFmpeg candidate and physical hardware evidence.**
This draft changes neither playback nor packaging. An exit 0 from the capability probe means only
that the default loader exposes a narrowly suitable physical-device/profile/format combination.
None of the checks below enables a route in REAPER.

## Evidence at the baseline

- Exact CPU → YUV baseline: [#85 at 08c9f92](https://github.com/zkamiyama/ReaMier/tree/08c9f92f28a26704412a739083e7c563a784fe04).
  The Windows runtime's `dependency-manifest.json` from [exact workflow run 51123352963](https://github.com/zkamiyama/ReaMier/actions/runs/51123352963)
  records FFmpeg 9.1/MSVC 19.44 with `--enable-d3d11va --disable-vulkan`. A newer graphics driver cannot
  enable a FFmpeg backend omitted from this build.
- The read-only Linux cloud had libvulkan 1.4.309 but no default physical adapter/ICD.
  A direct Vulkan 1.3 `vkCreateInstance` probe returned `-9` (`VK_ERROR_INCOMPATIBLE_DRIVER`).
  System FFmpeg 7.1.6 recognizes the Vulkan route; explicitly requesting its device failed at instance
  creation with the same error (FFmpeg exit 187; comparison exit 2). No driver overrides were set.
  This is **not** a result about a supported Windows driver or the performance of a physical GPU.
- On that Linux build the comparator software reference returned **280 sequential / 265 seek frames**
  for `distant.mp4` (SHA-256 `744cde53bb63f0d994e3822eb33bcc0fb3520a0901753066fe9354447e153200`).
  The seek hashes match the sequential suffix from PTS 7680. Ordered DTS/PTS/duration/size/hash
  digests: sequential `a586eb5169129656718df5dbae67fa02de87c858ed05ff313e803ca6cea3eec7`,
  seek `4b8e3a10c7f56bbb661e4f4acfc5d32a064d936177eb3b0862ef81a0dcfa8ebc`.
  The standalone C++ file passed strict Linux syntax checking against Vulkan 1.4.309 headers;
  the low-level equivalent instance probe and the comparator ran, not the linked C++ probe.
  Physical Vulkan decode, D3D11VA decode, Windows Viewer interop and GPU timings remain unmeasured.

## Existing ownership and integration boundary

The [native Viewer Vulkan path](https://github.com/zkamiyama/ReaMier/blob/08c9f92f28a26704412a739083e7c563a784fe04/src/render/vulkan_compute.hpp)
owns its instance/device with a graphics/compute queue, a Vulkan 1.2 ceiling and no enabled video
decode extensions or queue. Selecting a hardware renderer does **not** select hardware decoding.
The separate MLT/libplacebo borrow path does not provide a Viewer video-decode queue or a decode
surface lifetime contract. A logical device cannot gain extensions or queues after creation.

`src/host/windows_runtime.cpp` keeps six FFmpeg components in one coherent DLL/module context.
Build a separate test-only runtime from the existing pinned FFmpeg/vcpkg source with its Vulkan
feature; keep FFmpeg headers, binary, DLLs, loader, versions and optional dependencies coherent and
record exact hashes. The [pinned port](https://github.com/microsoft/vcpkg/blob/3a05e733cb7f1740214b9e3476b6bf5b7a6aaae6/ports/ffmpeg/portfile.cmake)
chooses `--enable-vulkan` or `--disable-vulkan`; never inject an unrelated or second same-major
set of FFmpeg DLLs into REAPER. Confirm the **loaded** in-process library as well as the standalone
CLI build, and inspect `avcodec_get_hw_config` for H.264 Vulkan hardware frames with a supported
hardware-context method. `ffmpeg -hwaccels` alone is not evidence.

A decoder-library swap is not intrinsically required: FFmpeg n9.1's
[AVVulkanDeviceContext](https://github.com/FFmpeg/FFmpeg/blob/n9.1/libavutil/hwcontext_vulkan.h)
accepts an app-owned Vulkan 1.3 instance, the same private loader's `get_proc_addr`,
`VkPhysicalDevice`, `VkDevice`, actual enabled extension lists/features, and queue family,
creation flags, count and video codec-operation metadata. Provide these to
`av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_VULKAN)` and `av_hwdevice_ctx_init` only after
device admission. The correct decoder route returns an actual `AV_PIX_FMT_VULKAN`
frame with a hardware-frame context. Vulkan profiles, output images and DPB setup are handled by
[FFmpeg's Vulkan decoder](https://github.com/FFmpeg/FFmpeg/blob/n9.1/libavcodec/vulkan_decode.c),
not by a local H.264 parser.

A same-device decode+render design is the first interop candidate. Retain the `AVFrame` reference
until the Viewer GPU submission using it has completed. Read and update
[AVVkFrame](https://ffmpeg.org/doxygen/9.0/structAVVkFrame.html) synchronization/layout/access/
queue-family metadata under the documented frame lock; wait and advance the relevant timeline
values. Honor actual queue sharing rules and release/acquire ownership where required. Do not
assume NV12-plane layout, usage, chroma swizzle, or independent DPB/output. Do not destroy borrowed
resources or substitute a CPU-backed frame after a successful hardware admission without counting
and reporting that fallback. The scope of this draft does not implement the handoff.

A second `VkDevice` does **not** share image handles even if it targets the same physical
adapter. For cross-device or D3D11-to-Vulkan designs, match identity (UUID; on Windows compare
valid adapter LUID and node where relevant), then query the exact compatible external
memory/image and semaphore handle types, allocation restrictions, resource ownership and
signal/wait sequence for that video image/profile and adapter. Enumeration ordinals are not
identities. No compatible handle/fence path means GPU-local copy only if one is independently
proven, otherwise measured CPU transfer or CPU → YUV fallback. None is implied by successful
hardware decode.

## Run the isolated witness on Windows

Run from the draft checkout in an x64 developer shell with a suitable Vulkan SDK
(headers/import library used only for this probe), Python 3, the default installed driver, and
an absolute path to the FFmpeg candidate staged separately from REAPER. Do not change driver,
OS, profile or cache settings. Adjust adapter ordinals only after independently matching the
Vulkan UUID/LUID to the D3D11 adapter LUID. The Linux probe uses SDK headers and `-lvulkan`;
there is no macOS route declared in this draft.

```powershell
cl /nologo /EHsc /std:c++17 /W4 /I "$env:VULKAN_SDK\Include" tests\render\vulkan_video_preflight.cpp /link /LIBPATH:"$env:VULKAN_SDK\Lib" vulkan-1.lib
.\vulkan_video_preflight.exe
python tests\render\run_vulkan_video_reference.py --ffmpeg 'C:\test-runtime\bin\ffmpeg.exe' --expect-ffmpeg-9-1 --vulkan-adapter 0 --d3d-adapter 0 --repeat 3
```

Use stdout/stderr as an evidence bundle. Probe exit 2 = no admitted candidate. Comparator
exit 2 = requested hardware not admitted, witness mismatch, or unavailable platform; missing
adapter flags mean the corresponding route is explicitly not tested. Use `--vulkan-transfer
yuv420p` only if that is the candidate's explicitly reported download format; the comparator
normalizes CPU and hardware results to packed NV12 before comparison. The input/output is
synthetic: SHA-256, B-frame ordering, exact 1/15360 PTS, duration, byte size, 280 linear frames and
265 frames after the 0.5 s seek must agree. `hwdownload` requires hardware frames but deliberately
moves them to CPU for the oracle; **this is not zero-copy or a real-time Viewer benchmark**.

The capability probe uses the default Vulkan 1.3 loader and enumerates physical device
extensions, [queue codec operations](https://docs.vulkan.org/refpages/latest/refpages/source/VkQueueFamilyVideoPropertiesKHR.html),
and [H.264 High progressive 4:2:0/8-bit video capabilities](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetPhysicalDeviceVideoCapabilitiesKHR.html).
It separately asks for [profile-aware image format properties](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetPhysicalDeviceVideoFormatPropertiesKHR.html)
for distinct vs coincident DPB and for sampled vs copy-source NV12. Its default coded size is
96×64. The optional argument triplet is coded width, coded height and minimum DPB slot count;
the default one-slot query is an initial floor, not proof of a particular SPS. The actual
decoder must accept frame/DPB/ref requirements, coded alignment, StdVideo version, output format
and image usage; for a copy path check transfer-destination and shader usage separately. For
direct YCbCr sampling, also check needed format features, plane views/conversion, color range,
matrix and chroma location. These preconditions precede device creation.

## Physical Windows acceptance before enabling anything

1. **Identify the same hardware.** Keep exact package/commit/FFmpeg checksums, Windows build,
   REAPER version, Vulkan loader and GPU driver, UUID/LUID plus actual presenting device,
   queue capabilities and codec profile. Use the witness above first; if any requested route
   cannot start or actually produce GPU-backed frames, mark it unmeasured instead of treating
   a silent CPU fallback as hardware. D3D11VA admission comes from the independent Phase 10 route.
2. **Correctness before speed.** Test CPU → YUV, D3D11VA and Vulkan Video independently; store
   per-frame accepted/displayed request IDs, media epoch, generation, presentation timestamps
   and plane layout/format/range/matrix. As well as the exact 96×64 reference and 0.5 s seek,
   use fixed-hash 1080p/4K inputs up to target frame rate, B-frame reordering, backward/forward
   seeks, cancellation/superseded requests, source replacement and an unsupported 10-bit/alpha
   input. Verify the GPU-composited image against CPU → YUV (predeclared per-channel tolerance
   and frame/ROI identity, including nonuniform chroma edges); only do oracle readback in this
   untimed phase. Verify exact seek presentation, no stale display, no missing/duplicate frame,
   correct colors, no lifetime/ownership warnings and safe fallback. A cheap “device created”
   test, successful CLI output, or CPU checksums alone are insufficient.
3. **Prove transfers.** Per requested and per displayed frame count `gpu_video_jobs`,
   `software_decode_frames`, `source_gpu_local_copy_ops/bytes`,
   `source_cpu_download_bytes`, `source_cpu_upload_bytes`, and `cpu_map_count`. Count actual
   decoded-source handoff operations, not presentation/compositor output writes or compressed
   bitstream upload. Prove same-device frame retention and semaphore/ownership sequencing.
   **Zero-copy handoff** requires zero raw-source GPU copies and no raw-source CPU transfer
   or map. **GPU-local copy** has nonzero GPU source-copy count with zero CPU transfer/map.
   Hardware download + CPU upload is a separate route even when hardware decode is real.
4. **Benchmark actual presentation.** Lock input/display dimensions, render settings, GPU
   target, audio/transport, version and workload. Capture cold open→first accepted displayed
   frame and separately 30+ repeated warm passes with randomized/interleaved route order on
   the same physical adapter. Record wall time for decode readiness, handoff, render,
   present, p50/p95 input/seek→display latency, achieved FPS, missed deadlines, superseded
   frames, and fallback reasons. Use GPU timestamps only for queues with valid timestamps and
   comparable domains. Disable correctness readback in timing runs and record warm/cold state;
   no cache flushing or OS setting changes are needed. CLI process/CPU-download wall time is
   diagnosis only.
5. **Use an explicit configurable gate.** Before testing, set minimum p95 improvement for the
   target workload (example 15%, not a measured fact), maximum cold/seek regression, target FPS
   and allowed deadline misses. Compare against CPU → YUV and, only if measured, D3D11VA;
   require all correctness and transfer gates before interpreting speed. Pick the simpler
   proven route if gains are within noise. No hardware or interop data means no auto-enable.
