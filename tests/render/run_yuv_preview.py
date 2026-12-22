#!/usr/bin/env python3
"""Finite synthetic source clips; compare the real Viewer render path offline."""
import argparse
import base64
import json
import struct
from pathlib import Path
import subprocess
import tempfile


def make_h264(root: Path):
    for name,w,h,colors,full,siting in (
        ("small-709-limited",32,32,"bt709",False,"center"),
        ("small-709-full",32,32,"bt709",True,"center"),
        ("small-601-limited",32,32,"smpte170m",False,"center"),
        ("small-601-full",32,32,"smpte170m",True,"center"),
        ("small-64-chroma",64,48,"bt709",False,"center"),
        ("left-fallback",32,32,"bt709",False,"left"),
        ("unaligned-fallback",34,32,"bt709",False,"center"),
        ("hd",1280,720,"bt709",False,"center"),
        ("uhd",3840,2160,"bt709",True,"center"),
    ):
        raw = root / (name + ".yuv")
        with raw.open("wb") as output:
            for frame in range(2):
                if w > 64:
                    output.write(bytes([80+frame*45])*(w*h))
                    output.write(bytes([93+frame*4])*(w*h//4))
                    output.write(bytes([158-frame*3])*(w*h//4))
                else:
                    # Independent red/blue opponent edges, directional
                    # vertical chroma variation, saturated legal excursions
                    # and asymmetric luma; channel swaps and flips fail.
                    output.write(bytes((x*11+y*13+frame*31)%256 for y in range(h) for x in range(w)))
                    output.write(bytes((27+87*(x>=w//4)+34*(y//3)+frame*17)%256
                                       for y in range(h//2) for x in range(w//2)))
                    output.write(bytes((193-56*(y>=h//4)+29*(x//3)-frame*8)%256
                                       for y in range(h//2) for x in range(w//2)))
        subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "rawvideo", "-pixel_format", "yuv420p",
                        "-video_size", f"{w}x{h}", "-framerate", "24", "-i", str(raw), "-frames:v", "2",
                        "-an", "-c:v", "libx264", "-threads", "1", "-qp", "0", "-x264-params", "qp=0",
                        "-pix_fmt", "yuv420p", "-colorspace", colors, "-color_primaries", "bt709",
                        "-color_trc", "bt709", "-color_range", "pc" if full else "tv",
                        "-chroma_sample_location", siting, "-bsf:v",
                        "h264_metadata=colour_primaries=1:transfer_characteristics=1:"
                        f"matrix_coefficients={1 if colors == 'bt709' else 6}:video_full_range_flag={int(full)}:"
                        f"chroma_sample_loc_type={1 if siting == 'center' else 0}",
                        "-movflags", "+write_colr", str(root/(name + ".mp4"))],
                       timeout=35, check=True)
        raw.unlink()

FIXTURE = Path(__file__).with_name("yuv_preview_media.json")


def fixtures(root: Path, ffmpeg):
    # Windows redistribution need not contain libx264. These short exact
    # H.264 assets were produced from the deterministic synthetic source above.
    for path, text in json.loads(FIXTURE.read_text(encoding="ascii")).items():
        (root/path).write_bytes(base64.b64decode(text, validate=True))
    for name,siting in (("nv12", "center"), ("nv12-left-fallback", "left")):
        subprocess.run([ffmpeg, "-nostdin", "-v", "error", "-i", str(root/("small-709-limited.mp4" if siting == "center" else "left-fallback.mp4")),
                        "-c:v", "rawvideo", "-pix_fmt", "nv12", "-vtag", "NV12", "-color_primaries", "bt709",
                        "-color_trc", "bt709", "-colorspace", "bt709", "-color_range", "tv",
                        "-chroma_sample_location", siting, "-allow_raw_vfw", "1", str(root/(name+".mkv"))],
                       timeout=20, check=True)
    odd = root/"odd.yuv"
    odd.write_bytes(b"".join(bytes([y])*(33*33)+bytes([90,100])*(17*17) for y in (64,143)))
    subprocess.run([ffmpeg, "-nostdin", "-v", "error", "-f", "rawvideo", "-pixel_format", "yuv420p",
                    "-video_size", "33x33", "-framerate", "24", "-i", str(odd),
                    "-frames:v", "2", "-c:v", "ffv1", "-threads", "1",
                    "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace", "bt709",
                    "-color_range", "tv", "-chroma_sample_location", "center", str(root/"odd-fallback.mkv")],
                   check=True, timeout=15)
    odd.unlink()
    rotated = bytearray((root/"small-709-full.mp4").read_bytes())
    header = rotated.index(b"tkhd")
    matrix = header + (56 if rotated[header + 4] == 1 else 44)
    struct.pack_into(">9i", rotated, matrix, 0, -65536, 0, 65536, 0, 0, 0, 0, 1073741824)
    (root/"rotated-fallback.mp4").write_bytes(rotated)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path, nargs="?")
    parser.add_argument("--refresh-fixtures", action="store_true")
    parser.add_argument("runtime", type=Path, nargs="?")
    parser.add_argument("--device", choices=("optional", "software"), default="optional")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="reamier-yuv-preview-") as path:
        root = Path(path)
        if args.refresh_fixtures:
            make_h264(root)
            data = {path.name:base64.b64encode(path.read_bytes()).decode("ascii") for path in sorted(root.glob("*.mp4"))}
            FIXTURE.write_text(json.dumps(data, indent=2) + "\n", encoding="ascii")
            return 0
        if not args.executable:
            parser.error("executable required unless regenerating fixtures")
        ffmpeg = str(args.runtime.resolve()/"bin"/"ffmpeg.exe") if args.runtime else "ffmpeg"
        fixtures(root, ffmpeg)
        check = [str(args.executable.resolve()), str(root), args.device]
        if args.runtime:
            check.append(str(args.runtime.resolve()))
        initial = set(root.iterdir())
        result = subprocess.run(check, timeout=140)
        if set(root.iterdir()) != initial:
            raise RuntimeError("Viewer render unexpectedly created, removed, or moved a source file")
        return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
