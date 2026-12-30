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

## Native Viewer playback

For forward playback, one worker asks the existing cursor pool for exact
source times. It prepares the first eligible active root video clip, up to
five frames ahead. The pool serializes access to each decoder and demuxer.
Prediction ends at the cut or a non-increasing source time or a jump over
250 ms. Remaining reads use normal demand. Only a matching immutable scene,
epoch, file identity, stream and source time can supply pixels. A change of
target cancels obsolete work. A late tick may finish decoding a skipped frame
to keep the cursor moving, but cannot display that frame as the new target.

Six RGBA8 slots share up to 192 MiB of the preview RAM budget. Reservations
include in-flight slots and remain charged while consumers retain the image.
Decoder reference pictures, conversion scratch and GPU working images use
their own allocations. The queue holds source pixels before compositing and
does not mark the cache bar on the Arrange ruler. Set `REAMIER_VIEWER_READ_AHEAD=0`
before starting REAPER to disable it.

When one opaque SDR original covers the canvas at source resolution with
no effects, fades, transforms, working profile or composited history, the
native Viewer uploads the decoded RGBA8 bytes to a host-visible Vulkan
buffer. This skips the identity composite and RGBA32F expansion during
playback. The presentation lease carries the pixel format. A format change
recreates the blit image, and the same transfer fence protects reuse.
Set `REAMIER_VIEWER_PACKED_SDR=0` to force the full graph. The two settings
are independent. The normal history path still receives float output only.

To reproduce the Linux source measurement with a warm filesystem cache,
build with renderer tests enabled and run the following commands.

```sh
ffmpeg -v error -f lavfi -i testsrc2=s=3840x2160:r=30 -frames:v 1801 -c:v libx264 -preset ultrafast -g 60 -bf 3 -pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709 -threads 4 -movflags +faststart /tmp/uhd30.mp4
build/reamier_playback_bench /tmp/uhd30.mp4 direct 1801
build/reamier_playback_bench /tmp/uhd30.mp4 ahead 1801
```

First-frame time includes inspection. The next 1,800 requests follow an
absolute 30 Hz clock. Late requests stay in the sequence so a stall can
affect several deadlines. Percentiles measure time spent obtaining a source
frame. Late counts measure missed deadlines, not visible drops. Linux CI
also runs the actual Viewer timer, renderer and native presentation under
Xvfb with software Vulkan for four seconds, both with and without read-ahead.
It counts distinct frames observed on the UI thread and times the worker
and the presentation API. A separate full-graph control records late work.
Both packed runs must advance and match the full-graph X11 RGB pixels after
seeking and stopping. Monitor
scan-out and playback in a desktop REAPER session require a separate test.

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

## CPU decoding and conversion

H.264 and HEVC use FFmpeg decoder threads. FFmpeg also converts eligible
frames to RGBA in parallel. Auto uses half the reported logical CPU count,
rounded down and clamped to 1–4 workers per stage. Small video frames below
640 × 360 pixels and stills stay serial. Set `REAMIER_ORIGINAL_THREADS=1`
before starting REAPER for a serial comparison or use 2–4 to override Auto
for video. Each cursor owns its own FFmpeg contexts.

The reader reuses output storage only after its last consumer releases it.
Every newly converted frame receives a fresh GPU upload identity.
Before and after each Pool sample, ReaMier checks the source file identity.

A cursor retains up to 12 native frames within 12 MiB. A backward request
can expand this to 32 frames within 64 MiB. At most two cursors in the
module can expand at once. Forward requests shrink the window again after
63 calls. Only observed intervals `[PTS, next PTS)` are eligible. A hit
leaves the decoder position unchanged. The limits cover native frame
buffers. FFmpeg internals, a converted frame, one returned RGBA buffer
and images held by consumers have separate lifetimes.

## Earlier measurements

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
/tmp/ReaMier-bench /tmp/ReaMier-bench.mp4 burst
```

Use `burst` to time 240 consecutive requests with one sampled byte per frame.
Use `sequential`, `reverse`, `jog` or `random` to hash every returned RGBA
byte outside the timed interval. These numbers measure the reader through
RGBA conversion. Measure Viewer presentation separately.

## Alternating source positions

Auto keeps one decoder on a single seek. For example, when two visible
layers read the same stream at 1 s, 8 s and then 1.04 s, the return to the
first layer can open a second decoder. The current jump must span at least
2 s and land within 250 ms of the position two requests ago. Subsequent
requests use the closer decoder. Each decoder resolves exact PTS itself.

Set `REAMIER_ORIGINAL_DISTANT_CURSORS=0` for one cursor per stream or
`REAMIER_ORIGINAL_DISTANT_CURSORS=1` to split on the first distant jump.
Leave it unset for Auto. The pool permits up to two cursors per file and
stream, eight total and 64 Mi source pixels. A second cursor can use only
available capacity. Closing contexts count until they close. Waiting for a
busy cursor checks cancellation every five milliseconds. A blocked file
system call inside FFmpeg may take longer.

The original reader has a separate **demanded packet** step for `av_read_frame`: one packet per call, with no separate compressed packet queue, auxiliary handles or disk writes. The native playback worker can request future frames through this same mechanism. The local benchmark records packet count and optional host-wall time around that call only. It does not count packet wait as decode, and does not time scan-out. Existing audio, stream selection and packet/frame alpha rejection remain unchanged.

### Why a separate compressed packet queue is deferred (Phase 4b)

Libav's format context also owns the seek and keyframe index state. A second thread must not share it concurrently with a foreground read/seek. The interrupt callback is cooperative and cannot guarantee preemption of a file protocol blocked in a filesystem syscall. Synchronously reading ahead in the foreground would add that latency to the frame we are trying to show. The tested benefit here is avoiding distant cursor thrash, not prefetching bytes.

A further experiment should first demonstrate an I/O stall not explained by decoder work or cursor churn. It needs a single explicit demux owner, generation-bound packet handoff, a byte/packet/duration budget including the in-flight packet, foreground command priority, and a provider contract for bounded read/cancel that is verified across supported filesystems. Slow/unsupported providers must disable prefetch without changing fallback decode behavior. Do not add a speculative worker just by sharing the existing AVFormatContext.

For a Linux developer repro, compile the benchmark as above, then generate a finite H.264 B-frame clip and run the fixed 192-request alternating/reverse case:

```sh
ffmpeg -f lavfi -i "testsrc2=s=640x360:r=30" -frames:v 360 -c:v libx264 -preset ultrafast -g 30 -bf 2 -pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709 -threads 1 -an /tmp/ReaMier-distant.mp4
/tmp/ReaMier-bench /tmp/ReaMier-distant.mp4 distant
```

The fixture changes source positions between two far-apart windows in one file. Compare decoded frames, seeks, demanded packet work and RGBA signature before comparing timing. The native codec fixture also tests byte-for-byte output and a two-layer renderer with forced splitting enabled and disabled. These are synthetic CPU/FFmpeg results, not Windows desktop, physical GPU, or arbitrary filesystem performance claims.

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
