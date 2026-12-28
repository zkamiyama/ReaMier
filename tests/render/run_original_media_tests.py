#!/usr/bin/env python3
"""Build a finite color-coded PTS/chroma oracle without using ReaMier's reader."""
import base64
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import wave
import zlib


def make(root, ffmpeg, ffprobe):
    def ff(*args):
        subprocess.run([ffmpeg, "-v", "error", "-y", *map(str, args)], check=True, timeout=45)

    # Finite synthetic 96x64 source bytes generated from RGB green with
    # alpha bands 0/128/255, saved rather than requiring the redistributed
    # encoder to include libvpx or x264. The test uses the native decoder.
    for name, encoded in json.loads(Path(__file__).with_name("original_fixture_media.json").read_text()).items():
        (root / name).write_bytes(base64.b64decode(encoded, validate=True))
    alpha = (root / "alpha-vp9.webm").read_bytes()
    declaration = bytes.fromhex("53c08101")  # EBML AlphaMode uint(1)
    assert alpha.count(declaration) == 1
    # Same VP9 BlockAdditional ID 1 payload, only the declaration disabled.
    (root / "alpha-block-only.webm").write_bytes(alpha.replace(declaration, bytes.fromhex("53c08100")))
    probe = json.loads(subprocess.check_output([
        ffprobe, "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=codec_name,pix_fmt:stream_tags=alpha_mode",
        "-of", "json", str(root / "alpha-vp9.webm")], timeout=30))["streams"][0]
    assert probe["codec_name"] == "vp9" and probe["pix_fmt"] == "yuv420p", probe
    assert probe["tags"].get("alpha_mode") == "1", probe

    # No configured PNG encoder or image library required for straight RGBA.
    def png_chunk(typ, data):
        return struct.pack(">I", len(data)) + typ + data + struct.pack(">I", zlib.crc32(typ + data))
    rgba_line = b"\0" + b"".join(bytes((0, 255, 0, v)) * 32 for v in (0, 128, 255))
    (root / "alpha.png").write_bytes(b"\x89PNG\r\n\x1a\n" +
        png_chunk(b"IHDR", struct.pack(">IIBBBBB", 96, 64, 8, 6, 0, 0, 0)) +
        png_chunk(b"IDAT", zlib.compress(rgba_line * 64)) + png_chunk(b"IEND", b""))
    ff("-i", root / "opaque-h264.mp4", "-i", root / "alpha.png", "-map", "0:v",
       "-map", "1:v", "-c", "copy", "-disposition:v:1", "attached_pic", root / "cover-h264.mp4")

    art = json.loads(subprocess.check_output([
        ffprobe, "-v", "error", "-show_entries", "stream=codec_name:stream_disposition=attached_pic",
        "-of", "json", str(root / "cover-h264.mp4")], timeout=30))["streams"]
    assert sorted((t["codec_name"], t["disposition"]["attached_pic"]) for t in art) == [
        ("h264", 0), ("png", 1)], art

    fixture = root / "fixture.rgb"
    with fixture.open("wb") as raw:
        for i in range(15):
            color = [(255, 0, 0), (0, 150, 0), (0, 0, 255), (255, 255, 0)][min(i // 4, 3)]
            for y in range(64):
                for x in range(96):
                    raw.write(bytes((255, 255, 255) if x < 12 and y < 12 else color))

    # Long-distance/reverse sampling uses the fixed synthetic H.264 B-frame
    # fixture loaded above. MPEG-4's reordered seek behavior is tested
    # separately at known PTS boundaries below instead of relying on it as
    # an oracle for arbitrary positions across native libav builds.

    # Packaged FFmpeg on Windows has no libavdevice/lavfi input. Use exact
    # raw RGB and PCM inputs, not build-dependent source generators.
    def tone(path, seconds):
        with wave.open(str(path), "wb") as output:
            output.setparams((1, 2, 48000, 0, "NONE", ""))
            output.writeframes(b"".join(struct.pack("<h", round(8000 * math.sin(2*math.pi*997*i/48000)))
                                       for i in range(round(48000*seconds))))

    native_audio = root / "audio-tail.wav"
    tone(native_audio, 2.4)
    tone(root / "sound.wav", 0.5)

    def encode(name, offset=0, transfer="bt709"):
        # Native MPEG-4 encoder exists even in redistributed FFmpeg variants
        # that deliberately omit x264. Local H.264 compatibility is tested
        # separately against the same explicit PTS table.
        ff("-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "96x64", "-framerate", "10",
           "-i", fixture, "-i", native_audio,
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
    (root / "broken.mp4").write_bytes(b"not a movie")
    for name in ("same-a", "same-b"):
        (root / name).mkdir(exist_ok=True)
    blue_raw = root / "blue.rgb"
    blue_raw.write_bytes(bytes((0,0,255)) * 96 * 64 * 20)
    ff("-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "96x64", "-framerate", "10",
       "-i", blue_raw, "-c:v", "mpeg4", "-pix_fmt", "yuv420p", root / "blue.mp4")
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
        # MPEG-4 Part 2 headers do not carry all these declarations. Pin the
        # ISO BMFF nclx box so decoder versions receive the same source intent.
        movie = bytearray(original.read_bytes())
        nclx = movie.index(b"colrnclx") + 8
        struct.pack_into(">HHHB", movie, nclx, 1, 1, 1, 128 if value == "pc" else 0)
        original.write_bytes(movie)
        ff("-i", original, "-frames:v", "1", "-c:v", "rawvideo", "-pix_fmt", "yuv420p",
           "-f", "rawvideo", root / (label + ".yuv"))
        ff("-i", original, "-frames:v", "1",
           "-vf", f"scale=in_color_matrix=bt709:in_range={value}:out_range=pc:flags=bicubic+accurate_rnd+bitexact,format=rgba",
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
