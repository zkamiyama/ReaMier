#!/usr/bin/env python3
"""Build a finite color-coded PTS/chroma oracle without using ReaMier's reader."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def make(root, ffmpeg, ffprobe):
    def ff(*args):
        subprocess.run([ffmpeg, "-v", "error", "-y", *map(str, args)], check=True, timeout=45)

    fixture = root / "fixture.rgb"
    with fixture.open("wb") as raw:
        for i in range(15):
            color = [(255, 0, 0), (0, 150, 0), (0, 0, 255), (255, 255, 0)][min(i // 4, 3)]
            for y in range(64):
                for x in range(96):
                    raw.write(bytes((255, 255, 255) if x < 12 and y < 12 else color))

    def encode(name, offset=0, transfer="bt709"):
        # Native MPEG-4 encoder exists even in redistributed FFmpeg variants
        # that deliberately omit x264. Local H.264 compatibility is tested
        # separately against the same explicit PTS table.
        ff("-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "96x64", "-framerate", "10",
           "-i", fixture, "-f", "lavfi", "-i", "sine=997:d=2.4",
           "-vf", f"setpts=N+3*gte(N\\,4)+2*gte(N\\,8)+{offset}",
           "-fps_mode", "vfr", "-c:v", "mpeg4", "-q:v", "2", "-bf", "2", "-g", "12",
           "-video_track_timescale", "90000", "-pix_fmt", "yuv420p",
           "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", transfer,
           "-c:a", "aac", "-movflags", "+write_colr", "-threads", "1", root / name)

    encode("vfr.mp4")
    encode("late.mp4", 10)
    hdr = bytearray((root / "vfr.mp4").read_bytes())
    colr = hdr.index(b"colrnclx") + 8
    struct.pack_into(">HHH", hdr, colr, 9, 16, 9)  # BT.2020 / PQ / BT.2020-NCL
    (root / "hdr.mp4").write_bytes(hdr)
    # Install a deterministic display matrix directly into the synthetic
    # first tkhd; no dependency on version-specific CLI rotation flags.
    rotated = bytearray((root / "vfr.mp4").read_bytes())
    header = rotated.index(b"tkhd")
    matrix = header + (56 if rotated[header + 4] == 1 else 44)
    struct.pack_into(">9i", rotated, matrix, 0, -65536, 0, 65536, 0, 0, 0, 0, 1073741824)
    (root / "回転.mp4").write_bytes(rotated)
    ff("-f", "lavfi", "-i", "sine=997:d=0.5", root / "sound.wav")
    (root / "broken.mp4").write_bytes(b"not a movie")
    for name in ("same-a", "same-b"):
        (root / name).mkdir(exist_ok=True)
    ff("-f", "lavfi", "-i", "color=blue:size=96x64:rate=10:d=2",
       "-c:v", "mpeg4", "-pix_fmt", "yuv420p", root / "blue.mp4")
    # Append harmless 'free' atoms so the two different valid originals
    # can be swapped without changing recorded size or mtime.
    copies = [((root / item).read_bytes(), root / variant / "clip.mp4")
              for item, variant in (("vfr.mp4", "same-a"), ("blue.mp4", "same-b"))]
    exact_size = max(len(buf) for buf, _ in copies) + 8
    for buf, out in copies:
        pad = exact_size - len(buf)
        out.write_bytes(buf + struct.pack(">I4s", pad, b"free") + bytes(pad - 8))
    for label, value in (("limited", "tv"), ("full", "pc")):
        original = root / (label + ".mp4")
        ff("-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "96x64", "-framerate", "10",
           "-i", fixture, "-frames:v", "4", "-vf", "scale=out_color_matrix=bt709:out_range=" + value,
           "-c:v", "mpeg4", "-pix_fmt", "yuv420p", "-colorspace", "bt709",
           "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", value,
           "-movflags", "+write_colr", original)
        ff("-i", original, "-frames:v", "1", "-sws_flags", "accurate_rnd+bitexact",
           "-pix_fmt", "rgba", "-f", "rawvideo", root / (label + ".rgba"))
    probe = subprocess.check_output([
        ffprobe, "-v", "error", "-select_streams", "v:0",
        "-show_frames", "-show_entries", "frame=best_effort_timestamp",
        "-of", "json", str(root / "vfr.mp4")], timeout=30)
    actual = [f["best_effort_timestamp"] for f in json.loads(probe)["frames"]]
    expected = [9000 * (i + (3 if i >= 4 else 0) + (2 if i >= 8 else 0)) for i in range(15)]
    # The built-in MPEG-4 encoder can omit its trailing B frame, depending
    # on FFmpeg version. All sampled phase boundaries precede that frame.
    assert len(actual) in (14,15) and actual == expected[:len(actual)], actual


def main():
    app = Path(sys.argv[1]).resolve()
    prefix = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else None
    ffmpeg = str(prefix / "bin" / "ffmpeg.exe") if prefix is not None else "ffmpeg"
    ffprobe = str(prefix / "bin" / "ffprobe.exe") if prefix is not None else "ffprobe"
    with tempfile.TemporaryDirectory(prefix="reamier-original-") as directory:
        root = Path(directory)
        make(root, ffmpeg, ffprobe)
        subprocess.run([str(app), str(root), *([str(prefix)] if prefix else [])], check=True, timeout=60)


if __name__ == "__main__":
    main()
