# Viewer performance capture

Phase 1 measures existing behavior. No scheduler, decoder policy, render setting or cache policy changes.

Open the Viewer and position the cursor before the clip. In **ReaMier → Status** choose **Start Viewer performance capture (8 s)** and then Play. Choose **Save Viewer performance capture** to stop and save. A new folder is created only on Save under the active REAPER resource directory at `ReaMier/ViewerTraces/`. The CSV contains relative host times, anonymous IDs and numeric flags, not project/media paths, names, messages or pixels. Treat frame timing as potentially private if sharing the CSV.

The UI records at most 768 rows or eight seconds. It never waits for an extra renderer or GPU event. The existing future owns its numeric request sample until the existing workers join; the recording path has no file I/O, heap allocations or locks, and does not run on the audio callback. Profiling scopes do not read the clock while off. A capture may end with submitted work still pending.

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
