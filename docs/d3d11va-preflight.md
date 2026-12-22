# Windows D3D11VA preflight (Phase 10a)

This is a developer diagnostic, **not a hardware decoding mode**. It is not
installed with ReaMier, not linked into the extension, and cannot change a
REAPER profile, environment variables, media, or a render. Regular CPU
original decode and the existing opt-in CPU-origin YUV preview path are
unchanged. No intermediate video is generated. ReaMier does not enable the
experimental sharing path even if both diagnostics below pass.

## Physical Windows acceptance, stage 1

Use a clean Windows x64 profile on a test machine with physical hardware, the
pinned ReaMier Windows FFmpeg 9.1 build, and the installed vendor GPU driver.
Build with the ordinary project Windows runtime settings plus tests/GPU
enabled. The CMake-built diagnostic only looks in System32 for the process's
normal Vulkan loader. It cannot enable the Vulkan extensions of an existing
host device or prefer a different adapter. Use an explicit DXGI adapter index:

```powershell
cmake --build build --config Release --target reamier_d3d11va_preflight
# Use build\Release\... for a multi-config generator.
.\build\reamier_d3d11va_preflight.exe 0 96 64
python tests/render/run_d3d11va_reference.py --ffmpeg 'C:\path\to\runtime\bin\ffmpeg.exe' --adapter 0
```

* `CANDIDATE_QUERY_ONLY` is a prerequisite, **not a usable pipeline**. The
  preflight requires a hardware DXGI adapter, nonzero matching valid Vulkan
  LUID, single node (mask 1), one matching physical GPU, Vulkan 1.1, device
  extensions `VK_KHR_external_memory_win32` and `VK_KHR_win32_keyed_mutex`,
  a compute queue, and multi-planar sampler feature. It specifically queries
  importability of an optimal, single-sample, 2D `G8_B8R8_2PLANE_420_UNORM`
  sampled image at the requested extent as a D3D11 NT texture. It opens the
  same D3D11 video device and creates an actual one-layer NV12 texture with
  an NT handle and keyed mutex. No payload is copied, imported or sampled.
  `NOT_CANDIDATE` (exit 3) is fail-closed; do not try WARP, a different
  adapter, KMT handles, legacy sharing flags, or reinterpret the format.
* The reference program uses the named executable, refuses other FFmpeg
  versions in hardware mode, selects D3D11VA explicitly on that adapter
  ordinal and requires `hwdownload` to consume a `d3d11` frame. It compares
  all 280 ordered 96×64 H.264 B-frame fixture results and the 265-frame
  sequence after seeking to 0.5 s against software: rational time base,
  PTS, duration, active NV12 byte length and SHA-256 on the complete frame.
  A format fallback, wrong timestamp, different frame, missing frame or
  download failure fails the test. Use developer test media only; copies
  of the checked-in synthetic fixture live in a temporary directory.
  This route **reads back to CPU** on purpose and is the comparison oracle.
  Hosted Windows without a physical GPU can compile and run the missing
  loader negative and bundled **software** reference, not the hardware
  extraction check.

## Before any actual shared-texture path

1. Require the existing original media metadata/time constraints plus the
   exact codec's `avcodec_get_hw_config` for modern `AV_PIX_FMT_D3D11`. Use
   the ABI-checked private FFmpeg libraries with a ref-counted hardware
   context on the proved adapter, not the legacy D3D11VA_VLD API or a
   default adapter. Validate each AVFrame's texture and array slice
   (including slice zero), visible/coded extent, and underlying DXGI NV12.
   A CPU transfer or `DXGI_FORMAT_420_OPAQUE` is not sharing; do not infer
   alpha/HDR, P010, non-square pixels, crop/alignment, interlace or new
   chroma-siting support. Keep REAPER audio and original PTS/seek policy.
2. A decoder may produce a larger fixed array with decoder bind flags; a
   shader resource view and a portable shared NT handle are not promised.
   For the first independent round-trip, GPU-copy one verified decoder
   subresource into a bounded, dedicated, shareable NV12 texture with
   `SHARED_NTHANDLE|SHARED_KEYEDMUTEX`. Hold the decoder frame through
   actual D3D copy completion; do not pin its fixed pool with software
   cached frames. This would be **one GPU-local copy**, not zero-copy.
3. Enable extensions on the owned Vulkan device, not a borrowed host
   queue. Match the queried image and its external handle create info;
   validate `vkGetMemoryWin32HandlePropertiesKHR` type bits intersect the
   actual image requirements, honor dedicated allocation, allocate/bind
   and test the imported payload. Close the caller-owned NT handle on all
   paths; it is not a KMT handle with different lifetime rules. Neither
   the capability probe nor CLI attests to these operations.
4. Test NT resource/keyed mutex and external queue ownership separately:
   D3D acquires an exact key, queues the copy and hands off the next key;
   an owned Vulkan submit acquires that key, performs the external
   ownership acquire from GENERAL, samples/copies the planes, releases
   ownership back to GENERAL and releases the next key after GPU work.
   Check both queues' completion before recycling slices/slots or
   destroying resources. Treat timed-out or abandoned acquisitions as
   failures, use bounded waits off the UI/audio threads, and keep the
   previously accepted frame on stale/failed requests. Do not assume
   keyed mutex replaces Vulkan barriers, or that an independent imported
   D3D fence is available.
5. Run a synthetic pattern through the actual shared image and compare
   correct shader output and each plane to the hardware CPU readback and
   existing CPU/CPU-YUV paths. Cover 720p and larger visible extents,
   exact VFR/B-frame seeks, reverse/nonmonotone requests, stale
   generation/tab switch, multiple slots, dock/close, device loss,
   adapter mismatch, ambiguous LUID, unsupported format/extension and
   timeout recovery. Use real Windows REAPER plus vendor device/driver,
   validation, and separate CPU transfer and GPU-local-copy counters.
   No application deployment until correctness, lifetime/pressure and
   actual presentation evidence are available. Do not compare or rank
   Vulkan Video (Phase 11) until it has its own exact adapter/codec/format
   and measured working decode on equivalent workloads.

Primary contracts: [FFmpeg 9.1 D3D11 context and frame descriptor](https://github.com/FFmpeg/FFmpeg/blob/n9.1/libavutil/hwcontext_d3d11va.h),
[DXGI NT handle creation](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgiresource1-createsharedhandle),
[Vulkan device LUID](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceIDProperties.html),
[external image layouts](https://docs.vulkan.org/spec/latest/chapters/resources.html#resources-image-layouts-external),
and [keyed-mutex queue submission](https://docs.vulkan.org/refpages/latest/refpages/source/VkWin32KeyedMutexAcquireReleaseInfoKHR.html).
