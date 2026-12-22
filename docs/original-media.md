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
