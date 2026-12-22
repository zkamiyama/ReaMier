# Native Viewer disk history: Phase 12a feasibility

**This is a standalone benchmark and design note, not a shipped cache.**
It does not open media, project files, ReaMier settings or cache directories,
and there is no runtime, packaging, CI, coverage-bar or default change.
The optional hypothesis is intentionally separate from smooth playback.

## Exact format and test boundary

The opt-in in-memory Viewer path studied here (#88 and #92) retains
display-referred **RGBA32F**, 16 bytes per pixel, with a 32 MiB aligned
per-entry ceiling. A raw frame is 14.0625 MiB at 1280×720, 31.640625 MiB at
1920×1080, and 126.5625 MiB at 3840×2160. Only 720p and 1080p were measured;
a 4K request is rejected by the benchmark admission model to match the
current ceiling. The raw bytes alone at 60 fps would be 844, 1,898 and
7,594 MiB/s respectively, before filesystem/device overhead. This is an
arithmetic load estimate, not a storage-throughput result.

Each codec ran nine timed round trips across three deterministically
generated variants per case on a cloud AMD EPYC 9V74 worker, LZ4 1.10.0,
Zstd 1.5.7. Flat HDR-color fields and simple ramps were controls. The
“varied” plate used spatial/alpha masks and 12-bit quantized color with
mild grain; “noisy” used high-frequency unquantized noise, signed float
values and highlights above 1. Real footage, temporal compression,
byte/plane shuffle, GPU readback timing, desktop OS performance, filesystem
durability and device I/O were not tested. Timings exclude generation,
buffer preallocation, comparison, checksum and the anonymous file test.

## Results

Stored percentage is median bytes versus raw; the numbers after it are
median encode/decode milliseconds. Raw codec timings are memory copies,
not disk writes. [Full measured results](../tests/render/data/viewer_disk_feasibility.csv)
include nearest-rank p95 (maximum of nine samples) and one independent
8 ms block-probe observation per case.

| Frame | Raw copy ms | LZ4 stored / ms | Zstd-1 stored / ms | Zstd-3 stored / ms |
| --- | ---: | ---: | ---: | ---: |
| 720p ramp | 1.28 / 1.47 | 58.4%; 14.9 / 5.1 | 38.9%; 34.4 / 17.0 | 23.7%; 57.7 / 15.8 |
| 720p varied | 1.25 / 0.95 | 69.8%; 29.4 / 3.7 | 54.9%; 45.1 / 15.5 | 45.8%; 98.0 / 21.8 |
| 720p noisy | 1.24 / 1.06 | 85.3%; 25.2 / 3.0 | 68.9%; 44.0 / 15.5 | 71.2%; 92.0 / 18.1 |
| 1080p ramp | 2.92 / 3.15 | 57.8%; 33.4 / 12.6 | 38.3%; 67.4 / 32.5 | 23.4%; 131.4 / 33.3 |
| 1080p varied | 3.88 / 3.52 | 68.9%; 64.3 / 7.4 | 54.6%; 103.1 / 35.9 | 45.3%; 184.1 / 41.5 |
| 1080p noisy | 2.95 / 2.79 | 85.3%; 55.3 / 6.6 | 68.9%; 98.4 / 33.8 | 71.2%; 211.5 / 42.1 |

Flat fields are an outlier (1080p LZ4 130,135 stored bytes, about 5.58 ms
encode; Zstd-1 3,072 bytes, about 3.64 ms encode). Every non-flat compressed
case missed the one 8 ms cooperative probe at both sizes; overshoot is
possible within a codec call and under scheduling noise. The 1 MiB chunks
only measure abort checkpoints, not block-format size, decode latency,
hard deadlines or a product encoding. A raw-first prototype is preferable
to picking a production codec based on flat controls.

All 288 timed decode results compared every byte. All 32 codec/pattern/size
combinations separately verified an anonymous file round trip, truncation,
wrong geometry, unknown codec, altered checksum and changed encoded bytes.
Encoded mutations were rejected or recovered exactly, not exposed as
different pixels. CRC32 is only a non-adversarial corruption check in the
scratch witness, not a trusted cache identity or authentication scheme.
Admission checks also rejected non-idle, pressure, unverified identity,
over-cap frames and insufficient worst-case codec workspace.

## Product gate, not implemented here

- Keep it explicit opt-in, RAM and GPU hits preferred. A stopped frame is a
  candidate only after its existing last reader completes and identity is
  still current. Snapshot immutably; never map/read or wait on UI/audio, and
  never start optional work during playback. Use one low-priority pending
  worker, cancellable bounded blocks and generation validation at admission,
  publish and lookup. Saturation means skip, not eviction of the current
  frame or delay of composition. On a miss, show the existing rendering path.
- The current RAM cache's owner/snapshot identity cannot be persisted across
  sessions. First, define a versioned cache namespace with immutable source
  identities, scope, full composition generation/fingerprint, rational time,
  display and config identity, output format, codec and implementation
  version. Reject ambiguous inputs. Start session-only if cross-session
  identity is not fully proven; never treat filenames or mtimes alone as a
  reusable cache key.
- Reserve input, codec, output, disk and queue space against appropriate
  shared owners before spawning work. Carry leases through write, read and
  retirement. Use an explicitly owned directory, strict bounds, safe same-
  directory temp/rename, and validate key/size/checks before publication and
  reuse. Verify corrupt/torn records, pressure, quota/offline behavior,
  startup/restart and stale generations. Only manage cache entries owned by
  this implementation. Reopened, detached, REC and HDR/OCIO scopes need tests.
- Benchmark cold/warm devices, contention, upload/readback and recomposition
  opportunity cost before choosing retention. Test optional LZ4 or Zstd-1
  against a raw route on real mixed workloads; never promote from the
  present codec-only data or claim real-time playback.

## Reproduce

With ordinary C++17, LZ4, Zstd and zlib development packages:

```sh
c++ -std=c++17 -O3 -DNDEBUG tests/render/bench_viewer_disk.cpp -llz4 -lzstd -lz -o /tmp/reamier-viewer-disk-bench
/tmp/reamier-viewer-disk-bench 9
```

The optional numeric argument is 3–31 timed iterations. Temporary records
use `tmpfile()` and are closed by the benchmark; no project files, cache
files or installed application are prerequisites.
