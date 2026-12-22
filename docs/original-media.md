# Original media, no automatic intermediate

ReaMier opens regular local video asynchronously and reads it on demand through
FFmpeg's libraries. Neither Python, FFmpeg CLI, ffprobe, a full-file hash,
a complete PTS index nor an FFV1/MKV conversion is needed before showing a
picture. No other media variant is chosen when direct input fails. Old cache
files are not read or removed by the direct input route. The standalone
`tools/normalize_media.py` remains an explicit tool, not a playback fallback.

At the requested REAPER take offset/playrate/stretch/reverse/Time Remap
position, ReaMier chooses the decoded presentation at or immediately before
that source time, with the next known PTS as the exclusive boundary. Negative
DTS and B-frame reorder are handled by the decoder; average frame rate is
never used to select an original frame. Seek and preroll are bounded. The
audio path remains REAPER's existing take/Sound path. In MP4, the common epoch
is removed once and a finite trailing hold uses declared audio extent and
the actual terminal decoded video interval, not the container-wide length.
A bad or absent source can remain black; the Viewer marks queued, opening,
frame-read, ready and failure states without claiming a percentage.

The initial direct input contract covers supported local demuxers and
8-bit progressive square-pixel SDR decoded frames, the declared limited/full
range and basic color matrices, and unscaled, unmirrored 90° rotations.
Unsupported transforms, interlacing or HDR are reported rather than converted
or reinterpreted. A manually selected compatible proxy is a separate user
choice. Original-source timestamps are not a replacement for content hashes:
the renderer does not create persistent render checkpoints from those
observations. Native-window desktop and physical GPU coverage must be recorded
separately from shared-code and hosted Windows package tests.

[InputPipePlugin](https://github.com/amate/InputPipePlugin) is a useful
reference if decoding later needs process isolation. It uses a stateful helper
with frame requests and shared memory/pipe replies rather than converting a
whole clip. A ReaMier helper would need the same local-file, exact-PTS,
multi-request-generation and cancellation rules. This change does not add
that process or claim hardware-assisted video decoding; the current Vulkan
compositor can still upload a frame decoded by the CPU.

## Alpha and multilayer inputs

An ordinary RGBA conversion cannot establish that the original decoder
preserved alpha: swscale also emits A=255 when its input has no alpha plane.
Only the selected picture stream is examined; MP4/MOV cover art does not
change that stream's mode. Tested 8-bit straight RGBA PNG and packed ARGB
QuickTime Animation retain their decoded plane. This is not general
transparency support:

* Matroska/WebM track AlphaMode, and VP8/VP9's alpha BlockAdditional ID 1
  even without a track flag, are rejected rather than shown as opaque.
  The package does not select a separately installed libvpx decoder.
* Layered HEVC declarations in hvcC/VPS or in-band HEVC NAL layers are
  conservatively rejected; this includes Apple's single-track HEVC alpha
  and other multilayer constructs, not ordinary single-layer HEVC and not
  all MOV files. Do not infer alpha from a MOV filename, an HEVC or ProRes
  sample-entry type alone, or the presence of an audio/artwork stream.
* Modern FFmpeg-provided straight declarations require a decoded plane;
  reported premultiplied input is rejected. Explicit alpha-bearing Avid
  MJPEG tags also require a plane. Older runtimes do not export all MOV
  graphics modes or arbitrary auxiliary-track associations. Unexposed or
  nonstandard metadata is not exhaustive alpha detection. Use a compatible
  manually selected source when alpha handling cannot be verified.

These checks use selected stream metadata and packets already read for a
request. They do not scan a full file, change it, or create a fallback.

The Windows extension binds the previously validated private FFmpeg set.
Linux has no new eager ELF dependency on libav: it binds the FFmpeg ABI
it was built against only on the first original read. The CI package is built
on Ubuntu 24.04. On a Linux distribution with only another ABI major, the
extension still loads, but original input reports the compatible library
requirement. Use a distribution-matched build; no incompatible library
substitution, CLI fallback, file conversion or system configuration is attempted.

## Measured reader cost

The direct reader retains only certified decoded intervals `[PTS, next PTS)`
for reverse/jog requests: at most 12 native decoded frames and 12 MiB per
lease, up to eight leases. Reuse never advances the actual decoding cursor.
An available intervening keyframe can skip forward work, and aligned
unrotated RGBA goes straight into its owned result buffer. File identity is
checked before and after each sample, so a changed original cannot inherit
an old decode even if its path, size and modification time match.

On one Linux CPU environment with FFmpeg 7.1.6, a synthetic 32-second
1280×720 H.264 clip at 30000/1001 (960 frames, GOP 30, two B frames, 26.7 MB)
took **52.301 s** for the explicit v0.26.0 normalizer to finish: 28.897 s FFV1
transcode and 21.239 s derivative verification, writing a 136.5 MB MKV. The
optimized direct reader's median fresh-decoder probe/open/first RGBA was
**58.7 ms** over twelve fresh processes against a warm filesystem, including
first acquisition of the optional compatible FFmpeg ABI. With that provider
already loaded, optimized direct was 25.9 ms (initial direct: 38.0 ms).
This is not a native Viewer or physical-disk-cold timing.

Median of three interleaved trials on the same file, initial direct reader
versus optimized direct reader. Latencies measure only in-process sample
requests, excluding RGBA signature calculation. All four output sequence
signatures matched across variants and runs.

| Access pattern | Requests | Frames/s before → after | p50 ms | p95 ms | Decoded frames |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sequential | 240 | 124.7 → 117.1 | 7.5 → 7.0 | 10.9 → 12.4 | 240 → 240 |
| Near reverse | 204 | 53.4 → 112.0 | 10.5 → 6.6 | 47.5 → 18.7 | 1684 → 306 |
| Short jog | 132 | 38.9 → 107.0 | 15.1 → 6.8 | 71.7 → 26.8 | 1332 → 180 |
| Arbitrary seek | 100 | 29.0 → 30.0 | 34.4 → 32.9 | 55.2 → 58.0 | 1762 → 1688 |

This run shows clear reverse/jog gains, not a speedup for every access pattern.
Windows hardware/video decode and the reporter’s source were not tested here.

To recreate the synthetic CPU benchmark in Linux (requires the developer FFmpeg
headers and the optional `libx264` command-line encoder):

```sh
ffmpeg -f lavfi -i testsrc2=s=1280x720:r=30000/1001:d=32 \
  -c:v libx264 -preset ultrafast -g 30 -bf 2 -pix_fmt yuv420p \
  -colorspace bt709 -color_primaries bt709 -color_trc bt709 -threads 2 \
  -movflags +faststart /tmp/ReaMier-bench.mp4
c++ -O2 -std=c++17 -Iinclude $(pkg-config --cflags libavformat libavcodec libavutil libswscale) \
  tests/render/original_bench.cpp src/render/original_media.cpp src/core/model.cpp \
  -ldl -o /tmp/ReaMier-bench
/tmp/ReaMier-bench /tmp/ReaMier-bench.mp4 jog
```

## Opt-in distant source cursors (Phase 4a)

Launch REAPER or the renderer with `REAMIER_ORIGINAL_DISTANT_CURSORS=1` to use this experimental original-file policy. It is off by default. For the same current file identity, absolute path and selected stream, a foreground request far from the most recent cursor position (at least 2 seconds) can start a second cursor. Once two exist, the nearest is used. The seconds-based hint only chooses a cursor; the existing rational seek, decoded PTS interval, color, rotation and alpha checks still select the output frame. Nearby reads and still images do not open a second cursor.

There are at most two cursors per current file/stream and eight total, within the existing 64M source-pixel budget. Closing contexts count until they actually close. This is a source-pixel cap, not a total resident-memory guarantee: each retained cursor may also use up to 12 MiB of recent native frames, a converted frame, and libav internal buffers. An optional cursor cannot evict another source. A needed slot evicts only an unreserved cursor; an independent source does not wait behind someone else's decoder lease under the registry mutex. Waiters can cancel every approximately five milliseconds. This is a wait-to-acquire policy, **not** a promise to interrupt a filesystem syscall already in libav.

The original reader has a separate **demanded packet** step for `av_read_frame`: one packet at a time, no queued compressed bytes, speculative reads, auxiliary handles, or disk writes. The local benchmark records packet count and optional host-wall time around that call only. It does not count packet wait as decode, and does not time scan-out. Existing audio, stream selection and packet/frame alpha rejection remain unchanged.

### Why asynchronous read-ahead is deferred (Phase 4b)

Libav's format context also owns the seek and keyframe index state. A second thread must not share it concurrently with a foreground read/seek. The interrupt callback is cooperative and cannot guarantee preemption of a file protocol blocked in a filesystem syscall. Synchronously reading ahead in the foreground would add that latency to the frame we are trying to show. The tested benefit here is avoiding distant cursor thrash, not prefetching bytes.

A further experiment should first demonstrate an I/O stall not explained by decoder work or cursor churn. It needs a single explicit demux owner, generation-bound packet handoff, a byte/packet/duration budget including the in-flight packet, foreground command priority, and a provider contract for bounded read/cancel that is verified across supported filesystems. Slow/unsupported providers must disable prefetch without changing fallback decode behavior. Do not add a speculative worker just by sharing the existing AVFormatContext.

For a Linux developer repro, compile the benchmark as above, then generate a finite H.264 B-frame clip and run the fixed 192-request alternating/reverse case:

```sh
ffmpeg -f lavfi -i "testsrc2=s=640x360:r=30" -frames:v 360 -c:v libx264 -preset ultrafast -g 30 -bf 2 -pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709 -threads 1 -an /tmp/ReaMier-distant.mp4
/tmp/ReaMier-bench /tmp/ReaMier-distant.mp4 distant
```

The fixture changes source positions between two far-apart windows in one file. Compare decoded frames, seeks, demanded packet work and RGBA signature before comparing timing. The native codec fixture also tests byte-for-byte output and a two-layer renderer with opt-in on/off. These are synthetic CPU/FFmpeg results, not Windows desktop, physical GPU, or arbitrary filesystem performance claims.

One Linux FFmpeg 7.1.6 run of the above 192 requests returned the same RGBA signature for both policies (`11977228329031464941`). Decoded frames went from 2,223 to 258, seeks from 134 to 9, and demanded packets from 2,493 to 278. Total demand-read host wall time was 24.35→3.36 ms; per-request p50 was 5.71→1.54 ms and p95 11.98→3.49 ms. Peak reader count rose from one to two, so this trades bounded memory for less seek/decode work; only counts and output correctness are CI requirements.

### Existing MPEG-4 distant seek limit

On Linux FFmpeg 7.1.6, original reader `6a5fb887` (the untouched parent) returned a frame at `9/30 s`, then rejected `155/30 s` with `Original video had no frame at or before this presentation time` in a single reader. The file was the synthetic B-frame MPEG-4 MP4 below. This phase does not change how seeks resolve presentation predecessors, and does not claim to fix this known input. The distant alternating regression uses the fixed synthetic H.264 B-frame fixture; the separate MPEG-4 VFR test at known PTS boundaries remains active.

```sh
python3 - <<'PY'
with open('/tmp/ReaMier-seek-limit.rgb', 'wb') as raw:
    for n in range(234):
        raw.write(bytes((13*n % 256, (29*n+11) % 256, (7*n+3) % 256)) * 96 * 64)
PY
ffmpeg -f rawvideo -pixel_format rgb24 -video_size 96x64 -framerate 30 \
  -i /tmp/ReaMier-seek-limit.rgb -c:v mpeg4 -bf 2 -g 15 -q:v 2 -threads 1 \
  -colorspace bt709 -color_primaries bt709 -color_trc bt709 -pix_fmt yuv420p \
  -movflags +write_colr /tmp/ReaMier-seek-limit.mp4
```

With the file inspected via `original::inspect`, call `Reader::sample(Time(9,30))` then `Reader::sample(Time(155,30))` on the same `Reader` to check this behavior, independently of the new cursor policy.

## Experimental native plane upload (Phase 5)

Launch REAPER with `REAMIER_VIEWER_YUV_UPLOAD=1` to opt in. The default remains CPU decode + libswscale RGBA + Vulkan upload. This option applies only to foreground requests in the native Viewer (direct surface and composited readback), not the preview worker, REAPER video bridge, export, proxies, or renderer/backend selection. It is not a persistent project or application preference.

For the experimental path FFmpeg still decodes on the CPU and selects the same PTS interval. An immutable reference to the decoded frame holds its backing allocation until active rows have been copied into a mapped Vulkan storage buffer. Row padding is never uploaded; signed strides are range-checked. NV12 UV pairs are copied in their original interleaved order, not split on the CPU. The existing Vulkan submission/barrier lifecycle keeps the mapped buffer's contents valid while the shader reads it. A separate lazy Slang pipeline (not loaded for ordinary requests) reconstructs chroma and produces clipped 8-bit encoded RGB with opaque alpha at the existing source boundary. The working-space conversion, fitting and downstream effects remain the same. The shader's rounding is not permission to treat the experimental and libswscale rasters as bit-for-bit interchangeable.

Admission is deliberately narrow: software-decoded progressive 8-bit YUV420P (including the full-range YUVJ alias) or NV12; square pixels as validated by the original reader; centered chroma explicitly declared; BT.709 primaries and transfer; BT.709 or BT.601-family matrix; explicit full or limited range; no rotation, crop, declared alpha, or still image. Coded active width and height each must be at least 32 and multiples of 16. libswscale ABI majors 7–10 are in the validated set; other ABIs, absent metadata and unsupported phase/layout/geometry keep the existing RGBA source path rather than assuming a conversion. Mid-render GPU failure uses the existing backend fallback and re-renders the same scene/time with the original validated CPU conversion. Nothing in this experiment writes a media derivative.

The software-Vulkan gate uses decoded synthetic sources with independent luma/chroma edges, both matrices and ranges, real interleaved NV12, and rotated/unaligned/left-sited controls. It checks that the ordinary Vulkan and CPU rasters still agree, and separately limits the experiment's source-byte rounding differences. It checks source tokens, owned lifetime across decoder closure, two-frame software-Vulkan retention (no CPU fallback on accepted frames), direct surface and readback, injected fallback, and ordinary output isolation. The trace counters measure bytes written into source staging, not actual PCIe traffic, scan-out latency, or frame-rate improvement:

| Source | RGBA staging | Native plane staging |
| --- | ---: | ---: |
| 1280×720 | 3,686,400 bytes | 1,382,400 bytes |
| 3840×2160 | 33,177,600 bytes | 12,441,600 bytes |

Those are 62.5% fewer source payload bytes when the experiment wins, not a throughput forecast. GPU work increases, the decoder still runs on the CPU, and the new path is disabled unless requested. For exact visual reproduction or any unexplained color difference, launch without the environment variable.
