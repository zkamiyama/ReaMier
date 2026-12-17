#!/usr/bin/env python3
"""Prepare an immutable, video-only CFR derivative of a local video source.

The original is never replaced. A completed content-addressed directory contains
media.mkv and manifest.json; an interrupted/failed job stays in an .incomplete
directory and cannot be mistaken for a ready asset. Sound continues using the
original file. The working format is progressive square-pixel
8-bit SDR FFV1 BGRA. A verified single
image stores one frame and is explicitly marked for holding over its Clip range.

This is free and unencumbered software released into the public domain.
"""

from __future__ import annotations

import argparse
import errno
from fractions import Fraction
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import uuid
from typing import Any

PIPELINE_VERSION = "reamier-cfr-bgra-v3"


class NoVideoStream(RuntimeError):
    """A readable input with audio but no moving picture or still image."""


class NormalizationError(RuntimeError):
    pass


def _run(argv: list[str], *, cwd: Path | None = None) -> bytes:
    try:
        return subprocess.run(argv, cwd=cwd, check=True, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE).stdout
    except FileNotFoundError as exc:
        raise NormalizationError(f"Executable not found: {argv[0]}") from exc
    except subprocess.CalledProcessError as exc:
        detail = exc.stderr.decode("utf-8", errors="replace")[-8192:]
        raise NormalizationError(f"{argv[0]} exited {exc.returncode}: {detail}") from exc


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _json_bytes(value: Any) -> bytes:
    return (json.dumps(value, ensure_ascii=False, sort_keys=True, indent=2) + "\n").encode("utf-8")


def _atomic_json(path: Path, value: Any) -> None:
    temp = path.with_name(path.name + ".tmp")
    with temp.open("wb") as stream:
        stream.write(_json_bytes(value))
        stream.flush()
        os.fsync(stream.fileno())
    os.replace(temp, path)


def _ratio(value: Fraction) -> str:
    return f"{value.numerator}/{value.denominator}"


def _fraction(value: Any, label: str) -> Fraction:
    try:
        return Fraction(str(value))
    except (ValueError, ZeroDivisionError) as exc:
        raise NormalizationError(f"Missing or invalid {label}: {value!r}") from exc


def probe_audio_ends(path: Path, ffprobe: str) -> list[dict[str, Any]]:
    """Read finite audio presentation ends without interpreting format.duration."""
    data = json.loads(_run([
        ffprobe, "-v", "error", "-select_streams", "a", "-show_streams", "-show_packets",
        "-show_entries", "stream=index,time_base,start_pts,duration_ts:packet=stream_index,pts,duration",
        "-of", "json", str(path),
    ]))
    results = []
    for stream in data.get("streams", []):
        index = int(stream["index"])
        base = _fraction(stream.get("time_base"), "audio time_base")
        packets = [packet for packet in data.get("packets", []) if packet.get("stream_index") == index]
        if not packets:
            continue  # An empty audio stream contributes no tail to hold.
        if base <= 0 or any(packet.get("pts") is None for packet in packets):
            raise NormalizationError("Cannot determine an audio stream's presentation end from timestamped packets")
        final = max(packets, key=lambda packet: int(packet["pts"]))
        duration = final.get("duration")
        if duration is None or int(duration) <= 0:
            # Some demuxers omit the last duration but report an exact stream
            # extent in the same time base. Never substitute container length.
            if stream.get("start_pts") is not None and int(stream.get("duration_ts", 0)) > 0:
                end = int(stream["start_pts"]) + int(stream["duration_ts"])
                if end > int(final["pts"]):
                    results.append({"stream_index": index, "time_base": _ratio(base),
                                    "method": "stream_start_plus_duration",
                                    "end_presentation_seconds": _ratio(end * base)})
                    continue
            raise NormalizationError("Cannot determine the audio end without a positive final packet duration")
        pts, ticks = int(final["pts"]), int(duration)
        results.append({
            "stream_index": index, "time_base": _ratio(base),
            "final_packet_pts": pts, "final_packet_duration": ticks,
            "end_presentation_seconds": _ratio((pts + ticks) * base),
            "method": "final_audio_packet_pts_plus_duration",
        })
    return results


def probe_source(path: Path, ffprobe: str, video_stream: int) -> dict[str, Any]:
    data = json.loads(_run([
        ffprobe, "-v", "error", "-select_streams", f"V:{video_stream}",
        "-show_streams", "-show_format", "-show_frames",
        "-show_entries", "frame=pts,best_effort_timestamp,duration,pkt_duration,interlaced_frame",
        "-of", "json", str(path),
    ]))
    streams = data.get("streams", [])
    if not streams and video_stream == 0:
        audio = _run([ffprobe, "-v", "error", "-select_streams", "a:0",
                      "-show_entries", "stream=index", "-of", "json", str(path)])
        if json.loads(audio).get("streams"):
            raise NoVideoStream("Audio only. Associate an original video to display this item.")
    if len(streams) != 1:
        raise NormalizationError("The selected video stream does not exist")
    stream = streams[0]
    declared_alpha = any(k.lower() == "alpha_mode" and str(v) == "1" for k, v in stream.get("tags", {}).items())
    alpha_formats = {"rgba", "bgra", "argb", "abgr", "gbrap", "ya8", "pal8", "yuva420p", "yuva422p", "yuva444p"}
    fmt = stream.get("pix_fmt", "")
    has_alpha = fmt in alpha_formats or fmt.startswith(("yuva", "gbrap", "rgba", "bgra", "ya16", "ayuv"))
    if declared_alpha and not has_alpha:
        raise NormalizationError("The selected decoder does not expose the stream's declared alpha channel")
    frames = data.get("frames", [])
    if not frames:
        raise NormalizationError("The selected video stream has no decoded frames")
    interlaced = stream.get("field_order", "unknown") not in ("unknown", "progressive") or any(
        frame.get("interlaced_frame", 0) for frame in frames)
    source_format = data.get("format", {}).get("format_name", "")
    # FFmpeg's *_pipe demuxers are image sequences. A single decoded picture
    # from one of these image formats has no intrinsic timeline duration. Do
    # not apply this rule to a one-frame MOV/MKV or yuv4mpegpipe video stream.
    image_demuxer = any(name.endswith("_pipe") or name in {"image2", "image2pipe", "apng", "gif", "ico"}
                        for name in source_format.split(","))
    is_still_image = image_demuxer and len(frames) == 1
    base = _fraction(stream.get("time_base"), "video time_base")
    if base <= 0:
        raise NormalizationError("Video time base must be positive")
    pts = []
    for frame in frames:
        timestamp = frame.get("pts", frame.get("best_effort_timestamp"))
        if timestamp is None:
            raise NormalizationError("A decoded frame lacks a usable presentation timestamp")
        pts.append(int(timestamp))
    if any(a >= b for a, b in zip(pts, pts[1:])):
        raise NormalizationError("Video presentation timestamps must be strictly increasing")
    first = pts[0] * base
    last = pts[-1] * base
    duration_ticks = frames[-1].get("duration", frames[-1].get("pkt_duration"))
    if duration_ticks is not None and int(duration_ticks) > 0:
        end = last + int(duration_ticks) * base
        duration_method = "last_frame_pts_plus_duration"
    elif stream.get("duration_ts") is not None:
        start_ticks = int(stream.get("start_pts", pts[0]))
        end = (start_ticks + int(stream["duration_ts"])) * base
        duration_method = "stream_start_plus_duration"
    else:
        raise NormalizationError("Cannot determine the logical end without guessing the final frame duration")
    if end <= last:
        raise NormalizationError("Logical media end does not follow the final frame")
    format_start = data.get("format", {}).get("start_time")
    epoch = _fraction(format_start, "container start time") if format_start is not None else Fraction(0)
    duration = end - first
    normalization_start = first - epoch
    # Matroska can report an absolute end in format.duration when timestamps
    # start after zero. Derive the original source end from presentation
    # timestamps instead, then subtract the common epoch exactly once.
    # Audio codec priming/discard padding is not interpreted here; native
    # compatibility of this finite hold is currently verified for PCM/MKV.
    audio_ends = [] if is_still_image else probe_audio_ends(path, ffprobe)
    source_end = max([end, *(Fraction(item["end_presentation_seconds"]) for item in audio_ends)]) - epoch
    # A CFR Matroska stream may quantize nominal 30000/1001 timestamps to
    # milliseconds. Applying preceding-frame hold to this quantization noise
    # would duplicate/drop perfectly valid source frames at the same rate.
    # Recognize only a declared matching grid verified against every decoded
    # PTS and the final duration. A coarse time base cannot certify a grid.
    verified_grid: dict[str, Any] = {"verified": False}
    try:
        average = Fraction(stream.get("avg_frame_rate", "0/1"))
        nominal = Fraction(stream.get("r_frame_rate", "0/1"))
        if average == nominal and nominal > 0 and base < Fraction(1, 4) / nominal:
            deviation = max(abs((timestamp - pts[0]) * base - Fraction(index, 1) / nominal)
                            for index, timestamp in enumerate(pts))
            end_deviation = abs(duration - Fraction(len(pts), 1) / nominal)
            if deviation <= base and end_deviation <= base:
                verified_grid = {
                    "verified": True, "nominal_rate": _ratio(nominal),
                    "tolerance_seconds": _ratio(base),
                    "maximum_pts_deviation_seconds": _ratio(deviation),
                    "end_deviation_seconds": _ratio(end_deviation),
                }
    except (ValueError, ZeroDivisionError):
        pass
    return {
        "stream": stream, "interlaced": interlaced, "has_alpha": has_alpha,
        "source_format": source_format,
        "is_still_image": is_still_image,
        "cfr_grid": verified_grid,
        "original_timing": {
            "time_base": _ratio(base), "first_pts": pts[0], "last_pts": pts[-1],
            "container_epoch_seconds": _ratio(epoch),
            "container_epoch_rule": "format_start_time" if format_start is not None else "zero_no_format_start_time",
            "first_presentation_seconds": _ratio(first),
            "normalization_start_seconds": _ratio(normalization_start),
            "logical_duration_seconds": _ratio(duration),
            "logical_original_start_seconds": _ratio(normalization_start),
            "logical_original_end_seconds": _ratio(end - epoch),
            "source_end_seconds": _ratio(source_end),
            "source_end_method": "max_selected_video_end_and_audio_packet_ends_minus_container_epoch",
            "audio_presentation_ends": audio_ends,
            "format_duration_reported_seconds": data.get("format", {}).get("duration"),
            "duration_method": duration_method,
            "duration_semantics": "image_demuxer_placeholder" if is_still_image else "video_presentation_extent",
            "input_frame_count": len(pts),
            "avg_frame_rate": stream.get("avg_frame_rate"),
            "r_frame_rate": stream.get("r_frame_rate"),
        },
    }


def _read_ready(directory: Path, key: str) -> dict[str, Any]:
    try:
        manifest = json.loads((directory / "manifest.json").read_text(encoding="utf-8"))
        receipt = json.loads((directory / "job.json").read_text(encoding="utf-8"))
        if (not isinstance(receipt, dict) or not isinstance(manifest, dict)
                or receipt.get("manifest_sha256") != _sha256(directory / "manifest.json")
                or manifest.get("status") != "ready" or manifest.get("cache_key") != key
                or _sha256(directory / "media.mkv") != manifest.get("output_sha256")):
            raise NormalizationError("Existing derivative failed integrity verification")
        return manifest
    except (OSError, ValueError) as exc:
        raise NormalizationError(f"Existing derivative is incomplete/corrupt: {directory}") from exc


def _hdr_cube(path: Path, transfer: str, primaries: str) -> None:
    # Use the standard lut3d filter even on builds without libzimg. Decode
    # PQ (ST 2084) or HLG, convert linear BT.2020 to BT.709, then compress
    # highlights with one common gain to preserve RGB ratios.
    def linear(v: float) -> float:
        if transfer == "smpte2084":
            p = v ** (32 / 2523)
            return 100 * (max(p - 3424 / 4096, 0) / (2413 / 128 - 2392 / 128 * p)) ** (16384 / 2610)
        return v * v / 3 if v <= .5 else (math.exp((v - .55991073) / .17883277) + .28466892) / 12

    def encode(v: float) -> float:
        v = max(0., v)
        return 4.5 * v if v < .018 else 1.099 * v ** .45 - .099

    levels = [linear(i / 32) for i in range(33)]
    with path.open("w", encoding="ascii") as out:
        print("LUT_3D_SIZE 33", file=out)
        for b in levels:
            for g in levels:
                for r in levels:
                    rgb = (r, g, b)
                    if primaries == "bt2020":
                        rgb = (1.66049*r - .58764*g - .07285*b, -.12455*r + 1.1329*g - .00835*b,
                               -.01815*r - .10058*g + 1.11873*b)
                    # HLG reference display at 1000 nits, system gamma 1.2.
                    gain = 10 * (.2627*r + .678*g + .0593*b) ** .2 if transfer == "arib-std-b67" else 1.
                    gain /= 1 + gain * max(rgb)
                    print(*(f"{encode(c * gain):.7f}" for c in rgb), file=out)


def _picture_filters(metadata: dict[str, Any], staging: Path) -> list[str]:
    stream = metadata["stream"]
    filters = []
    if metadata["interlaced"]:
        filters.append("bwdif=mode=send_frame:parity=auto:deint=all")
    sar = stream.get("sample_aspect_ratio", "1:1")
    if sar not in ("1:1", "0:1", "N/A"):
        # FFmpeg autorotation precedes the user filter and inverts SAR on
        # quarter turns. Use the resulting dimensions and SAR, not coded width.
        ratio = Fraction(sar.replace(":", "/"))
        if ratio <= 0 or max(int(stream["width"]) * ratio, int(stream["height"]) / ratio) > 16384:
            raise NormalizationError("Invalid or excessive display dimensions")
        filters.append("scale=w='max(1,round(iw*sar))':h=ih:flags=lanczos")
    filters.append("setsar=1")
    color_start = len(filters)
    transfer = stream.get("color_transfer", "unknown")
    primaries = stream.get("color_primaries", "unknown")
    if transfer in ("smpte2084", "arib-std-b67"):
        if primaries == "unknown":
            primaries = "bt2020"
        if primaries not in ("bt709", "bt2020"):
            raise NormalizationError(f"Unsupported HDR primaries: {primaries}")
        _hdr_cube(staging / "hdr.cube", transfer, primaries)
        if stream.get("color_space", "unknown") == "unknown":
            filters.append("setparams=colorspace=" + ("bt2020nc" if primaries == "bt2020" else "bt709"))
        filters += ["format=gbrp16le", "lut3d=file=hdr.cube:interp=tetrahedral"]
    elif primaries not in ("unknown", "bt709"):
        if primaries not in {"bt2020", "bt470bg", "smpte170m", "smpte240m", "bt470m", "smpte431", "smpte432"}:
            raise NormalizationError(f"Unsupported SDR primaries: {primaries}")
        options = "colorspace=all=bt709"
        if stream.get("color_space", "unknown") == "unknown":
            options += ":ispace=" + ("bt2020nc" if primaries == "bt2020" else "smpte170m")
        if transfer == "unknown":
            options += ":itrc=bt709"
        filters.append(options)
    if transfer in ("smpte2084", "arib-std-b67") or primaries not in ("unknown", "bt709"):
        if metadata["has_alpha"]:
            # colorspace and lut3d can negotiate a non-alpha pixel format.
            # Split after geometry conversion so alpha stays pixel-aligned.
            color = ",".join(filters[color_start:])
            filters[color_start:] = [
                f"split=2[c][a];[a]alphaextract,format=gray[mask];[c]{color},format=bgra[rgb];[rgb][mask]alphamerge"]
        filters.append("setparams=color_primaries=bt709:color_trc=bt709")
    return filters


def _transcode(argv, output, staging, backend, codec):
    # Keep the normalizer's exact CPU filter and FFV1/BGRA output contract.
    # Only decoding of the original compressed stream is eligible.
    if backend != "none" and codec in {"h264", "hevc", "av1", "vp9", "mpeg2video"}:
        i = argv.index("-i")
        accelerated = argv[:i] + ["-hwaccel", backend] + argv[i:]
        try:
            _run(accelerated, cwd=staging)
            return accelerated
        except NormalizationError:
            # output is inside this job's exclusive temporary directory.
            output.unlink(missing_ok=True)
    _run(argv, cwd=staging)
    return argv


def normalize(source: str | Path, output_root: str | Path, fps: Fraction | str = "25/1",
              video_stream: int = 0, ffmpeg: str = "ffmpeg", ffprobe: str = "ffprobe", *, repair_cache: bool = False) -> Path:
    source = Path(source).resolve(strict=True)
    if not source.is_file():
        raise NormalizationError("Source must be a regular local file")
    fps = _fraction(fps, "normalization frame rate")
    if fps <= 0 or fps > 240 or fps.numerator > 2**31 - 1 or fps.denominator > 2**31 - 1:
        raise NormalizationError("Normalization frame rate must be positive, at most 240, and fit 32-bit components")
    if video_stream < 0:
        raise NormalizationError("Video stream ordinal must be non-negative")
    # The HDR LUT is addressed relative to the private job directory.
    if os.path.dirname(ffmpeg):
        ffmpeg = str(Path(ffmpeg).resolve())
    version = _run([ffmpeg, "-version"]).decode("utf-8", errors="replace")
    probe_version = _run([ffprobe, "-version"]).decode("utf-8", errors="replace")
    source_hash = _sha256(source)
    backend = os.environ.get("REAMIER_HWACCEL", "auto").lower()
    if os.environ.get("REAMIER_RENDERER") in ("cpu", "software"):
        backend = "none"
    if backend not in {"auto", "none", "d3d11va", "cuda", "vaapi", "vulkan", "videotoolbox", "qsv"}:
        raise NormalizationError("Unknown REAMIER_HWACCEL decoder")
    key_data = {
        "hardware_decode": backend,
        "pipeline": PIPELINE_VERSION, "source_sha256": source_hash,
        "video_stream_ordinal": video_stream, "fps": _ratio(fps),
        "ffmpeg_build_sha256": hashlib.sha256(version.encode("utf-8")).hexdigest(),
        "ffprobe_build_sha256": hashlib.sha256(probe_version.encode("utf-8")).hexdigest(),
        "normalizer_sha256": _sha256(Path(__file__).resolve()),
    }
    key = hashlib.sha256(_json_bytes(key_data)).hexdigest()
    output_root = Path(output_root).resolve()
    output_root.mkdir(parents=True, exist_ok=True)
    final = output_root / key
    if final.exists():
        try:
            _read_ready(final, key)
            return final / "manifest.json"
        except NormalizationError:
            if not repair_cache or not final.is_dir() or final.is_symlink() or final in source.parents:
                raise
            # Only quarantine this recipe. Keep the original and the previous
            # cache for diagnosis, even if the new conversion later fails.
            try:
                final.rename(output_root / f".{key}.damaged-{uuid.uuid4().hex}")
            except FileNotFoundError:
                pass  # Another preparer already moved it.
    staging = Path(tempfile.mkdtemp(prefix=f".{key}.incomplete-", dir=output_root))
    _atomic_json(staging / "job.json", {"status": "running", "cache_key": key, "source": str(source)})
    try:
        metadata = probe_source(source, ffprobe, video_stream)
        stream = metadata["stream"]
        timing = metadata["original_timing"]
        is_still_image = metadata["is_still_image"]
        duration = Fraction(timing["logical_duration_seconds"])
        expected_frames = 1 if is_still_image else math.ceil(duration * fps)
        grid = metadata["cfr_grid"]
        matching_cfr = not is_still_image and grid["verified"] and Fraction(grid["nominal_rate"]) == fps
        rounding = "near" if matching_cfr else "up"
        output = staging / "media.mkv"
        # copyts retains the original timestamp differences; setpts changes only
        # the origin. The fps filter duplicates/drops by PTS, never reinterprets
        # input fps. round=up implements preceding-frame hold on the CFR grid.
        # At an independently verified identical CFR rate, round=near preserves
        # frame indices despite representable timestamp quantization noise.
        filters = _picture_filters(metadata, staging)
        # On FFmpeg 6 alphamerge can lose the final frame duration. Sample
        # before splitting alpha so even a one-frame clip has a valid end PTS.
        split = next((i for i, f in enumerate(filters) if f.startswith("split=")), len(filters))
        filters[split:split] = ["setpts=PTS-STARTPTS", f"fps=fps={_ratio(fps)}:start_time=0:round={rounding}:eof_action=pass"]
        argv = [
            ffmpeg, "-nostdin", "-v", "error", "-n", "-copyts",
            "-i", str(source), "-map", f"0:V:{video_stream}", "-an", "-sn", "-dn",
            "-map_metadata", "-1", "-filter_threads", "1",
            "-vf", ",".join(filters),
            "-fps_mode", "passthrough", "-sws_flags", "accurate_rnd+bitexact",
            "-c:v", "ffv1", "-level", "3", "-threads", "1", "-pix_fmt", "bgra",
            "-color_range", "pc", "-colorspace", "rgb", "-fflags", "+bitexact", "-flags:v", "+bitexact",
        ]
        for field, option in (("color_primaries", "-color_primaries"), ("color_transfer", "-color_trc")):
            if "setparams=color_primaries=bt709:color_trc=bt709" in filters:
                argv += [option, "bt709"]
            elif stream.get(field, "unknown") != "unknown":
                argv += [option, stream[field]]
        if is_still_image:
            argv += ["-frames:v", "1"]
        argv.append(str(output))
        argv = _transcode(argv, output, staging, backend, stream.get("codec_name"))
        (staging / "hdr.cube").unlink(missing_ok=True)
        check = json.loads(_run([
            ffprobe, "-v", "error", "-count_frames", "-show_streams", "-show_packets",
            "-show_entries", "packet=pts,duration", "-of", "json", str(output),
        ]))
        output_streams = check.get("streams", [])
        if len(output_streams) != 1 or output_streams[0].get("codec_type") != "video":
            raise NormalizationError("Prepared derivative must contain exactly one video stream and no audio")
        prepared = output_streams[0]
        if prepared.get("sample_aspect_ratio", "1:1") not in ("1:1", "0:1", "N/A") or any(
                abs(float(side.get("rotation", 0))) > 1e-5 for side in prepared.get("side_data_list", [])):
            raise NormalizationError("Prepared video retained a display transform")
        if prepared.get("color_transfer") in ("smpte2084", "arib-std-b67"):
            raise NormalizationError("Prepared SDR video retained an HDR transfer tag")
        if int(prepared.get("nb_read_frames", -1)) != expected_frames:
            raise NormalizationError("CFR frame count disagrees with the logical input duration")
        if _fraction(prepared.get("avg_frame_rate"), "prepared frame rate") != fps:
            raise NormalizationError("Prepared video does not report the requested CFR rate")
        time_base = _fraction(prepared.get("time_base"), "prepared time base")
        packets = check.get("packets", [])
        if len(packets) != expected_frames:
            raise NormalizationError("Prepared video packet count is inconsistent")
        # Matroska quantizes timestamps (often to milliseconds). Accept one
        # output time-base tick, but never drift of a whole frame.
        for index, packet in enumerate(packets):
            if abs(int(packet["pts"]) * time_base - Fraction(index, 1) / fps) > time_base:
                raise NormalizationError("Prepared timestamps do not follow the requested CFR grid")
        if _sha256(source) != source_hash:
            raise NormalizationError("Source changed during preparation; derivative was not published")
        output_hash = _sha256(output)
        manifest = {
            "schema_version": 1, "status": "ready", "cache_key": key, **key_data,
            "source_path_at_preparation": str(source), "original_stream_index": stream["index"],
            "source_format": metadata["source_format"], "is_still_image": is_still_image,
            "hold_first_frame_before_start": Fraction(timing["normalization_start_seconds"]) > 0,
            "hold_last_frame_until_seconds": timing["source_end_seconds"]
                if not is_still_image and Fraction(timing["source_end_seconds"]) > Fraction(timing["logical_original_end_seconds"])
                else None,
            "original_timing": timing,
            "cfr_grid_verification": grid,
            "sampling_policy": "static_frame_hold" if is_still_image else (
                "nearest_for_verified_identical_cfr" if matching_cfr else "preceding_frame_pts_hold"),
            "original_color": {field: stream.get(field) for field in (
                "pix_fmt", "color_range", "color_space", "color_transfer", "color_primaries")},
            "color_policy": "8-bit SDR RGB; untagged SDR assumed", "picture_filters": filters[:-2],
            "alpha_mode": "straight", "pixel_format": "bgra", "width": int(prepared["width"]),
            "height": int(prepared["height"]), "sample_aspect_ratio": "1/1",
            "normalized_first_time_seconds": "0/1", "normalized_stream_index": 0,
            "normalized_frame_count": expected_frames,
            "stored_duration_seconds": _ratio(Fraction(expected_frames, 1) / fps),
            "output_file": "media.mkv", "output_sha256": output_hash,
            "ffmpeg_version": version.splitlines()[0], "ffprobe_version": probe_version.splitlines()[0], "command": argv,
        }
        _atomic_json(staging / "manifest.json", manifest)
        _atomic_json(staging / "job.json", {"status": "ready", "cache_key": key,
                                           "manifest_sha256": _sha256(staging / "manifest.json")})
        try:
            os.rename(staging, final)
        except OSError as exc:
            if exc.errno not in (errno.EEXIST, errno.ENOTEMPTY, errno.EACCES) or not final.is_dir():
                raise
            _read_ready(final, key)
            shutil.rmtree(staging)
        return final / "manifest.json"
    except NoVideoStream:
        shutil.rmtree(staging)
        raise
    except BaseException as exc:
        if staging.exists():
            _atomic_json(staging / "job.json", {"status": "failed", "cache_key": key, "error": str(exc)})
        raise


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output_root", type=Path)
    parser.add_argument("--fps", default="25/1", help="CFR preparation rate as an exact rational")
    parser.add_argument("--video-stream", type=int, default=0, help="Input video stream ordinal (v:N)")
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--ffprobe", default="ffprobe")
    parser.add_argument("--repair-cache", action="store_true", help="Quarantine damaged cache entries and rebuild")
    parser.add_argument("--json", action="store_true", help="Print a machine-readable manifest path")
    args = parser.parse_args()
    try:
        manifest = normalize(args.source, args.output_root, args.fps, args.video_stream, args.ffmpeg, args.ffprobe, repair_cache=args.repair_cache)
        print(json.dumps({"manifest_path": str(manifest)}) if args.json else manifest)
        return 0
    except NoVideoStream as exc:
        if args.json:
            print(json.dumps({"status": "audio_only"}))
            return 0
        print(str(exc), file=sys.stderr)
        return 3
    except (NormalizationError, OSError, ValueError) as exc:
        print(f"Normalization failed: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
