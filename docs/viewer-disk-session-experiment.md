# Phase 12b: bounded session-only RAW disk experiment

**Standalone experiment only. No installed Viewer route.** No product Env
flag, menu option, default change, existing cache access, automatic media
conversion, CI change, or cache-bar change. The optional test fixture can
supply real software-Vulkan bytes, but does not display a disk-restored
frame in REAPER.

## What the experiment actually does

- Default construction and explicit opt-in with a zero byte budget launch
  no worker or file; opt-in plus a positive byte budget starts one disk
  worker. It must acquire a lower scheduling priority or fails closed
  without opening a file. Linux nice level is a CPU scheduling courtesy,
  not a guarantee against I/O contention or a real-time bound.
- A single operation can be queued or executing, and only one ready
  restore is published. The foreground test interface uses try-lock and
  immediate ready-or-miss; it never performs a synchronous OS read,
  write or wait for the worker. A busy, late, missing, corrupt, truncated
  or mismatched record has no output. No decode/composite operation is
  suppressed by an unfinished restore.
- The producer supplies a **completed** immutable RGBA32F copy and
  identifies the authorized, session-local scope. The copy is charged
  against the common preview RAM history owner; a decoded/returned copy
  holds a separate lease until its consumer drops it. The two allocations
  are charged separately only while both exist. The test worker does
  not borrow mapped Vulkan pointers or own Vulkan/WSI handles.
- An opaque scope token stands for the current source/owner/device/display
  context. It is paired with a generation, exact frame token and raster
  dimensions. Active scope changes advance the generation; playback or
  pressure stops optional work and invalidates the old generation.
  Rebinding while I/O is pending prevents stale publication. Already
  returned payloads stay charged but may no longer authorize a present:
  a real caller would still run its usual final generation/admission gate.
  The compact record does not serialize any user path, media identity,
  persistent hash, or cookies.
- RAW means a fixed 48-byte header followed by exact display pixels.
  Records are exclusive anonymous/delete-on-close test files from
  `tmpfile()`. No directory is scanned, no old files are deleted or
  migrated. Up to four records, up to 32 MiB payload per record and no
  more than 128 MiB total including headers. A worker reserves the whole
  record before writing, checks the resulting logical length, and returns
  capacity only after close. Filesystem metadata/block overhead is not
  counted. The experiment can inject real truncation, bit flips and
  missing files; header identity, length and payload CRC are checked
  before publishing. CRC is accidental-corruption detection, not
  authentication. Bounds apply before any decode/read buffer allocation.
- No codec in the RAW path. [Phase 12a](viewer-disk-feasibility.md) found
  that all non-flat LZ4/Zstd cases missed an 8 ms cooperative probe and
  RAW made the tightest single-copy bounds easier to establish. This is
  not evidence of a sustainable storage throughput.

## Verification

Standalone Linux test: 8,294,400 exact bytes, including safe cap retirement,
zero/disabled, wrong allocator ownership, scope identity, artificially held
worker and immediate miss, stale generation, pressure/playback, retained
host leases, and real file mutations. The optional test fixture provided
65,536 exact display-referred bytes from a real Lavapipe frame that had
already replayed from the #88 RAM tier after GPU eviction without another
decode or compositor dispatch. Those bytes then round-tripped through
this worker unchanged. The existing delayed-fence native assertions ran
afterward; the test does **not** prove disk-to-Vulkan upload/WSI or a
headless compositor disk hit. Windows desktop REAPER, physical GPUs,
and default release performance were not exercised.

```sh
c++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -Iinclude \
  tests/render/viewer_disk_session_prototype.cpp -o /tmp/reamier-viewer-raw-prototype
/tmp/reamier-viewer-raw-prototype
```

For the optional native test define `REAMIER_VULKAN_RAW_TEST=1` and
`REAMIER_GPU_TEST_HOOKS=1`, and link the same Vulkan, render, threads
and MLT dependencies as the existing `reamier_viewer_ram_transfer` test.
Run with software Vulkan explicitly selected. No checkout or output path
is opened by either test except anonymous scratch records.

## Why this is not an installed route

The existing #88 coherent VkDeviceMemory has compositor-owned Vulkan
lifetime. Disk I/O cannot retain its mapped pointer across renderer shutdown;
giving it a safe CPU-owned copy needs an independently bounded off-playback
export handoff and duplication charge. On arbitrary storage an OS file call
can also stall indefinitely. This prototype joins its worker at standalone
test shutdown and cannot promise a cancellable REAPER UI or extension
unload. Running that join on a product UI/render/RT path, or detaching a
worker that may outlive the loaded extension, would be unsafe.

Before integrating, prove a reclaimable CPU snapshot path from **completed**
RAM only (no readback on playback), storage cancellation or process
isolation with safe shutdown, upload of fully prefetched exact pixels
through an existing WSI lease, final epoch/device/source validation,
and deadlines on supported systems. Keep the regular recompute route as
fallback and never require a synchronous restore. Use a private OS-owned
storage namespace and the common quotas, not the app's existing disk cache.
