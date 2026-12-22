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
