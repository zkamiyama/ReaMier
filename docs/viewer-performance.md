# Viewer performance capture

Starting a trace during playback keeps the current transport running. An earlier version reset the playback clock at capture start. Measure device startup separately.

Open the Viewer and position the cursor before the clip. In **ReaMier → Status** choose **Start Viewer performance capture (8 s)** and then Play. Choose **Save Viewer performance capture** to stop and save. A new folder is created only on Save under the active REAPER resource directory at `ReaMier/ViewerTraces/`. The CSV contains relative host times, anonymous IDs and numeric flags, not project/media paths, names, messages or pixels. Treat frame timing as potentially private if sharing the CSV.

The UI records at most 768 rows or eight seconds. It never waits for an extra renderer or GPU event. The existing future owns its numeric request sample until the existing workers join; the recording path has no file I/O, heap allocations or locks, and does not run on the audio callback. Profiling scopes do not read the clock while off. A capture may end with submitted work still pending.

## Measuring submission error

For a successful hardware presentation during playback, compare `queue_begin_ns` with the planned `slot_ns`. Report the nearest-rank p99 of the absolute differences in milliseconds. Include late frames. Count unscheduled rows (`slot_ns == 0`), skips and missing frames separately. A positive slot with `refresh_ns == 0` uses the audio deadline at a 1:1 refresh rate. A positive refresh interval identifies a display-grid slot. These are host timestamps at admission to the present queue. Copy submission, presentation, content time and the audio cursor are distinct.

During ordinary 1x playback on Windows the worker estimates how late its timer wakes. It can start a grid handoff up to 0.5 ms or one sixteenth of a refresh early, whichever is smaller. The trace retains the original midpoint. The trace summary reports both early and late submissions in `queue_absolute_error_ms`, with `queue_early` and `queue_over_1ms` counts. This adjustment never advances a 1:1 audio deadline, a loop or an interactive preview.

REAPER can request Bridge video ahead of the audio cursor. The Bridge normally keeps up to two predictions from adjacent requests. With enough history RAM and a request rate of at least 50 fps, it can keep four. Without history RAM it uses one delivery slot. When rendering takes more than a frame, it can target up to eight requests ahead without increasing the number of reserved frames. Measure the age of the image returned for each request and count misses, including refusals under load. There is no equivalent presentation slot in the Bridge callback. Sending compute work ahead of a request leaves time for rendering and readback. An early compute submission is not a late presentation.

## Interpret correlations and boundaries

- Viewer timer decisions are `submitted`, `hidden`, `closing`, `no_snapshot`, `invalid`, `busy`, or `repeat`. Accepted, stale, failed and discarded-on-close results keep the submitting request ID. Restarting the capture fences older in-flight results. Busy/repeat is not a count of frames lost at the monitor.
- `worker_begin_ns - submit_ns` measures the host start/queue delay; `worker_end_ns - worker_begin_ns` measures the request worker's wall interval. `newer_frame_while_pending` labels older-time results without changing the baseline generation policy.
- `accepted` means the existing UI generation check accepted a result. `direct_api_ok` means the native surface calls succeeded, possibly **before** UI acceptance on this baseline. `frame_to_paint` means CPU image data was handed to native paint, not necessarily displayed. Uncollected results have `result_observed=0`. None of these fields is a monitor scan-out or compositor timestamp.
- A stage count is the number of measured spans; zero is absent telemetry, not a measured zero cost. Nested stages overlap; parallel CPU spans can sum to more than the enclosing request wall time.

| Stage | What is measured |
| --- | --- |
| Source open/seek/pull | MLT avformat producer open, MLT seek API, and forced frame pull. Lazy demux, seek/preroll, decode and conversion **cannot** be separated inside that MLT pull. Decoded byte copy is a separate host scope. |
| CPU compose / Vulkan host compose | Host wall time enclosing existing composition. The Vulkan interval may include nested work/waits; it is not device execution time. |
| GPU staging, submit, wait, readback | Upload staging memory operations, existing submission API calls and semaphore/fence/WSI waits, and host buffer copies. No GPU timestamp queries, waits or readbacks are added. |
| CPU display transform | Existing viewport transforms and pixel conversion, including CPU OCIO when active; not an isolated OCIO duration. |
| Direct native presentation and CPU native paint | Time in the respective API helpers. Does not measure actual scan-out or window-compositor visibility. |
| Effect pipeline | `effect_pipeline_wall_ns` and `effect_pipeline_count` measure foreground Vulkan spatial pipeline creation within GPU host composition. A timed call may use cached data. Background warmup and any deferred work on first submission are excluded. |
| Checkpoint I/O | Attempted feedback checkpoint read/write; the current Viewer normally disables it. |
| Original reader | Separate demux, seek/preroll, decode and conversion fields are reserved for Phase 2 and unobtainable here. |

For integration with #77, keep direct API timing *inside* its actual ticket admission guard and record rejection separately. Do not treat that guard as physical display confirmation.

## Reproduce the baseline

Build `reamier_viewer_perf_bench`. The CTest `viewer_perf_pixels` checks trace-on vs trace-off bytes on a small scene and is not an elapsed-time gate. The full CLI matrix measures 720p30 and 4K30 single layers, plus a 720p30 three-layer case. It reports first frame of a new renderer and nearest-rank p50/p95/p99 for subsequent frames. With 30 observations, p99 equals the maximum and is not a robust tail estimate. These are renderer times, not physical REAPER playback rates.

```sh
reamier_viewer_perf_bench --baseline 30
ffmpeg -f lavfi -i "testsrc2=s=1280x720:r=30" -frames:v 36 -c:v ffv1 -threads 1 -an fixture-720.mkv
ffmpeg -f lavfi -i "testsrc2=s=3840x2160:r=30" -frames:v 36 -c:v ffv1 -threads 1 -an fixture-4k.mkv
reamier_viewer_perf_bench --baseline 30 fixture-720.mkv fixture-4k.mkv
```

When supplied with these files, the three-layer case uses two independent MLT producers plus a generated layer. A Vulkan build can also run `--software-vulkan`, which rejects CPU fallback. Both modes verify identical frame-zero output with and without tracing.

For physical Windows, use the same clip, dimensions, 30 fps project, layering, color settings, and backend. Note REAPER/ReaMier versions, GPU and driver. Capture the same playback range on at least three runs and compare acceptance and elapsed time per request ID, not timer tick counts or extrapolated scan-out. Physical display latency needs a separate OS/compositor or external measurement.

## Experimental device-local Viewer history (Phase 7)

Launch REAPER with `REAMIER_VIEWER_GPU_HISTORY=1` to try completed-frame replay. It is off by default, enabled only for the native Vulkan Viewer, and changes neither the preview-RAM cap nor disk caching. Zero-copy normal presentation remains available when the optional cache cannot be used. The buffer exposed to the Vulkan presenter (201) is tightly packed display-referred RGBA32F, not a working-space image, display sample, portable cache, or substitute for the fallback's FP32 render.

This pilot retains at most four completed frames, charged by the Vulkan aligned allocation size. The ceiling is the smaller of 128 MiB and one eighth of the current compositor buffer limit. GPU memory budget headroom is required on physical devices; no second heap, host mapping, GPU readback, disk, extra fence wait or copy submission is used to populate the cache. Copy is recorded after the final display shader on the existing private windowed device/queue and only published after its completion and the current-work check. Fixed storage owns each allocation independently. A cached presentation takes the same short Phase 6 lease to serialize the queue through its last read; a retained entry does not hold the scratch buffer or that lease between requests. Evict least recently used entries; if a working allocation needs space or fails allocation, reclaim optional ready entries before affecting the working path. Rejected/pending copy allocations stay charged until the same submission retires. No UI or audio callback waits for these operations.

An exact frame-time match is required in the same current project/view target scope, immutable revision, renderer configuration/device, display state and packed format. The first version admits only neutral native RGB A without overlays/guides, difference/wipe/ROI, inspection/color picking/readout, OCIO changes, third-party/stateful effects, nested composition/proxies or known incomplete media. Stable normalized stand-ins require their existing verified timestamp/hash metadata and matching process-local file identity, including replacement metadata. This is not a persistent content proof, watcher on this code path, or an atomic filesystem snapshot. A mismatched identity on a requested frame drops history and the old producer; uncached rendering/retry retains the existing authority. Direct original media is excluded from this pilot pending integrated identity validation. Seeking to an already cached frame of the same unchanged scope is intentional reuse, whereas stale requests still go through the existing presentation CAS and can never become visible. Any WSI failure uses the existing fallback. Exposed as `resident_viewer_hit` in the opt-in Viewer trace; a hit is not an accepted or displayed first-frame metric by itself.

### Experimental native Viewer RAM backing (Phase 8a)

Launch REAPER with `REAMIER_VIEWER_RAM_HISTORY=1` to try a separate, bounded RAM backing for the native display history. The default does not change. This flag also enables the Phase 7 GPU history for eligible native requests. The GPU history still wins on a resident hit; RAM is considered only when that exact GPU entry has been evicted. Phase 7's input-identity, owner/revision, native RGB A, guide/overlay and presentation-admission rules still apply. There is no disk cache, compression, coverage bar, new cache location, or automatic intermediate media.

Only a **successfully presented, stopped** frame offers an optional copy. Production never reads pixels from a mapped Vulkan allocation or waits for this copy. After the existing presentation fence and swapchain call, the compositor owner gives pending foreground work priority. At most one native VkBuffer→VkBuffer copy writes a separately charged coherent host allocation; its fence is polled on later requests, not waited in rendering or WSI presentation. An invalidated incoming buffer cannot be published. If its GPU source is evicted while the copy is pending, it remains charged and owned until completion. Playback does not submit new RAM captures, but an already-submitted copy on the same private queue cannot be preempted and may slightly delay the next GPU job. Normal teardown can drain its already-submitted work on the device owner.

The stored bytes remain the **exact display-referred RGBA32F source buffer** (16 bytes/pixel), not an RGBA8 screenshot. A RAM hit uses the existing WSI buffer-to-image transfer and same short native reservation, without another decode or compositor dispatch. CPU processing, OCIO/ROI/inspection fallbacks and render/export do not consume this store. This phase admits coherent non-device-local allocations on validated hardware only; if the memory type or budget is unavailable it keeps Phase 7 behavior. CPU Vulkan's local heap is system memory. No physical adapter benefit or PCIe speedup is assumed.

This isolated proof caps the RAM tier at eight entries, one pending transfer, 32 MiB aligned bytes per frame and the smaller of 64 MiB and one eighth of the configured Preview RAM bytes, including in-flight host allocations. For example, 1920×1080 consumes **33,177,600 bytes** before alignment; 3840×2160 exceeds the per-entry cap. Retiring GPU sources remain counted in the compositor GPU budget; the RAM tier is separate from the Bridge Preview store and does not yet negotiate a machine-wide allocation with it. Shared/Auto budgeting is the next phase. This setting does not raise the GPU buffer limit or add any default cache.

The strict software-Vulkan tests read back the native pre-WSI bytes only in the test harness, compare them byte-for-byte after real GPU eviction, and inject delayed fence observation to audit retention and stale disposal. The separate X11 test confirms the displayed pixels, no new decode/compositor work, stale admission, source/owner changes and unchanged media directory. The Windows bundled software-Vulkan test exercises the transfer/ownership path without claiming Windows desktop WSI acceptance.


## Shared preview RAM (experimental)

Viewer and Bridge share a RAM history budget. The new default, **Auto**, allows
up to half the installed RAM, with no fixed 8 GiB cap. Unknown capacity uses
512 MiB. A numeric setting is a fixed MiB limit. Zero disables optional history.
Existing manual settings remain in force. The experimental Vulkan history tier
is separate and still uses `REAMIER_VIEWER_RAM_HISTORY=1`.

The renderer samples available RAM on demand, including Linux cgroup v2
constraints. Auto allows growth only from the space above a 2 GiB reserve.
Below 2 GiB both modes suspend admissions until at least 3 GiB is available.
`ReaMier_GetRenderDiagnostics` reports the nominal `preview_budget`, the
effective `preview_history_limit`, and `preview_history_charged`.
The Viewer disk Auto limit is independently 1 GiB for new installations.
A saved installer value or explicit manual cap takes precedence.

The quota accounts for Bridge preview frames and compressed blocks until
their consumers and caches release them, and for native host-visible Vulkan
allocations until their fence and ownership permit destruction. It never
takes bytes away from an active reader. Archive scratch has a separate
128 MiB optional allowance. Bridge foreground RGBA8 delivery can hold one
current picture and one replacement independently of history; it does not
reclaim a frame REAPER is still reading and can drop an overlapping delivery
if both slots are held. Already-outstanding legacy frames from before the
first opt-in are not retroactively counted; start REAPER with the setting
enabled for session-wide accounting. Quota and allocator overhead, driver
and decode/compositor working buffers, GPU-resident history, and compression
workspace internal to the codecs are not all counted against this RAM
history limit. This is not a process-wide memory cap or a GPU adapter budget.

## Shared Vulkan heap accounting (experimental)

`REAMIER_SHARED_VULKAN_BUDGET=1` starts one opt-in budget owner per loaded
ReaMier instance. It does not turn on GPU or RAM history, change adapter
selection, change the numeric GPU buffer setting, or affect CPU-only work.
Bridge and the native Viewer can open different Vulkan devices on the same
adapter. Their ReaMier-owned `VkDeviceMemory` reservations share a heap only
when Vulkan device and driver UUID, adapter identity (including Windows LUID
and node when valid), and the complete heap layout agree. Unknown identities,
heap-layout conflicts and device-group multi-instance heaps do not participate
in optional admission. Foreground on an unidentifiable local heap retains its
existing local limits. No UUIDs or volatile heap identities are saved.

Allocation charges come from `VkMemoryRequirements::size`, including working
and upload pages, queued resident copies, coherent readback buffers, and a GPU
source retained by an in-flight RAM copy. A new request reserves before
allocation; allocation failure returns its reservation. A stale or evicted
copy keeps its charge during last use. Destruction frees memory before
returning its reservation. Optional replacement does not evict an old entry
just because the new reservation was denied. The accounting adds no
audio/main-thread lock or GPU wait. Context binding uses a short registry
lock on its worker; retirement uses existing owner/queue/fence boundaries.

The heap cap is at most twice the numeric per-context working cap and at
most three quarters of a verified dedicated heap, or one quarter of a
system heap (at most 1 GiB for software or 2 GiB for other system heaps).
Optional entries may use only an eighth of that cap, and must additionally
fit conservatively reported remaining headroom after a guard (up to 256 MiB).
The [Vulkan memory-budget extension](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_memory_budget.html)
reports estimates, not ownership; no local byte count is added back to the
driver's reported headroom. Without a valid measurement, a verified software
adapter can use its small static quota; hardware optional admission is denied
rather than guessing. A smaller configured cap blocks new claims without
taking memory away from pending or active work.

Software, integrated and non-local memory can also use system RAM. Optional
buffers there compete with Bridge/archive/Viewer in the **same** host history
quota, once per buffer. Vulkan foreground working uses a separate bounded
2 GiB host-backed allowance; Phase 8b1's CPU current-picture handoff remains
independent. Setting Preview RAM to zero therefore disables host-backed
optional history but not ordinary rendering or delivery. Under restrictive
budgets some render work can still take the existing fallback route. The
diagnostic JSON reports the number of bound identities and live tracked
Vulkan working/optional bytes, as well as the host-backed working subset.

This is not a whole-process VRAM or RAM cap. MLT and Vulkan driver-private
allocations, device objects, unobservable WSI swapchain storage, and other
applications are not ledger entries. Dedicated and UMA values are not
interchangeable, and a driver estimate is not a guarantee of performance.
