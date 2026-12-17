#!/usr/bin/env python3
# This is free and unencumbered software released into the public domain.

from fractions import Fraction
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest import mock

MODULE_PATH = Path(__file__).resolve().parents[2] / "tools" / "normalize_media.py"
SPEC = importlib.util.spec_from_file_location("normalize_media", MODULE_PATH)
normalizer = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(normalizer)

COLORS = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0), (255, 0, 255), (0, 255, 255)]


def run(*argv, cwd=None):
    return subprocess.run(argv, cwd=cwd, check=True, capture_output=True, timeout=60).stdout


def decode(path):
    return run("ffmpeg", "-v", "error", "-i", str(path), "-fps_mode", "passthrough",
               "-f", "rawvideo", "-pix_fmt", "rgba", "-")


@unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "FFmpeg and ffprobe required")
class NormalizationTests(unittest.TestCase):
    def test_hardware_decode_fallback(self):
        with tempfile.TemporaryDirectory() as folder:
            dst = Path(folder) / "prepared.mkv"
            cmd = ["ffmpeg", "-i", "video", str(dst)]
            with mock.patch.object(normalizer, "_run", side_effect=[normalizer.NormalizationError("busy"), b""]) as call:
                actual = normalizer._transcode(cmd, dst, Path(folder), "auto", "h264")
                self.assertEqual(call.call_args_list[0].args[0][1:3], ["-hwaccel", "auto"])
                self.assertEqual(call.call_count, 2)
                self.assertEqual(actual, cmd)
            with mock.patch.object(normalizer, "_run") as call:
                self.assertEqual(normalizer._transcode(cmd, dst, Path(folder), "auto", "ffv1"), cmd)
                self.assertEqual(call.call_count, 1)
                self.assertEqual(normalizer._transcode(cmd, dst, Path(folder), "none", "hevc"), cmd)
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="reamier-normalize-")
        self.root = Path(self.temp.name)
        self.cache = self.root / "prepared"

    def tearDown(self):
        self.temp.cleanup()

    def vfr_fixture(self):
        durations = ["0.04", "0.28", "0.08", "0.36", "0.20", "0.04"]
        lines = ["ffconcat version 1.0"]
        for index, (color, duration) in enumerate(zip(COLORS, durations)):
            (self.root / f"{index}.ppm").write_bytes(b"P6\n16 16\n255\n" + bytes(color) * 256)
            lines += [f"file '{index}.ppm'", f"duration {duration}"]
        (self.root / "input.ffconcat").write_text("\n".join(lines) + "\n", encoding="ascii")
        source = self.root / "source ; spaces.mov"
        run("ffmpeg", "-v", "error", "-f", "concat", "-i", "input.ffconcat",
            "-fps_mode", "vfr", "-c:v", "png", "-pix_fmt", "rgb24", str(source), cwd=self.root)
        return source

    def rgba_fixture(self, rate="4", name="alpha.mkv"):
        pixels = bytes(channel for i in range(256) for channel in (200, 80, 20, i))
        raw = self.root / "alpha.rgba"
        raw.write_bytes(pixels)
        source = self.root / name
        run("ffmpeg", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgba",
            "-video_size", "16x16", "-framerate", rate, "-i", str(raw),
            "-c:v", "ffv1", "-pix_fmt", "bgra", str(source))
        return source, pixels

    def test_vfr_hold_and_atomic_idempotent_output(self):
        source = self.vfr_fixture()
        before = hashlib.sha256(source.read_bytes()).hexdigest()
        path = normalizer.normalize(source, self.cache, "25/1")
        manifest = json.loads(path.read_text(encoding="utf-8"))
        frames = decode(path.parent / manifest["output_file"])
        expected = [0] + [1] * 7 + [2] * 2 + [3] * 9 + [4] * 5 + [5]
        self.assertEqual(len(frames), 25 * 16 * 16 * 4)
        self.assertEqual(frames, b"".join(bytes((*COLORS[i], 255)) * 256 for i in expected))
        self.assertEqual(manifest["status"], "ready")
        self.assertEqual(manifest["original_timing"]["logical_duration_seconds"], "1/1")
        self.assertEqual(manifest["normalized_frame_count"], 25)
        self.assertEqual(manifest["original_timing"]["input_frame_count"], 6)
        self.assertEqual(normalizer.normalize(source, self.cache, "25"), path)
        self.assertEqual(before, hashlib.sha256(source.read_bytes()).hexdigest())
        self.assertFalse(list(self.cache.glob(".*.incomplete-*")))

    def test_alpha_is_preserved_and_padding_is_not_logical_duration(self):
        source, pixels = self.rgba_fixture()
        path = normalizer.normalize(source, self.cache, "25")
        manifest = json.loads(path.read_text(encoding="utf-8"))
        self.assertEqual(decode(path.parent / "media.mkv"), pixels * 7)
        self.assertEqual(manifest["original_timing"]["logical_duration_seconds"], "1/4")
        self.assertFalse(manifest["hold_first_frame_before_start"])
        self.assertIsNone(manifest["hold_last_frame_until_seconds"])
        self.assertEqual(manifest["stored_duration_seconds"], "7/25")
        self.assertEqual(manifest["alpha_mode"], "straight")

    def test_video_pts_offset_relative_to_original_audio_epoch(self):
        raw = self.root / "six.rgba"
        raw.write_bytes(b"".join(bytes((*color, 255)) * 256 for color in COLORS))
        silence = self.root / "silence.s16le"
        silence.write_bytes(bytes(48000 * 2))
        source = self.root / "offset.mkv"
        # Align PCM packets to Matroska's 1ms time base. FFmpeg 6's default
        # 1024-sample packets end at 981+18 ticks, while FFmpeg 7's defaults
        # end at 939+61; both contain 48000 samples. Explicit 480-sample
        # packets make this fixture's exact presentation end 990+10 ticks.
        run("ffmpeg", "-v", "error", "-itsoffset", "0.32", "-f", "rawvideo",
            "-pixel_format", "rgba", "-video_size", "16x16", "-framerate", "25", "-i", str(raw),
            "-f", "s16le", "-ar", "48000", "-ac", "1", "-i", str(silence), "-map", "0:v", "-map", "1:a",
            "-t", "1", "-c:v", "ffv1", "-pix_fmt", "bgra", "-c:a", "pcm_s16le",
            "-af", "asetnsamples=n=480:p=0", str(source))
        original = source.read_bytes()
        path = normalizer.normalize(source, self.cache, "25")
        manifest = json.loads(path.read_text(encoding="utf-8"))
        timing = manifest["original_timing"]
        self.assertEqual(Fraction(timing["container_epoch_seconds"]), 0)
        self.assertEqual(Fraction(timing["normalization_start_seconds"]), Fraction(8, 25))
        self.assertTrue(manifest["hold_first_frame_before_start"])
        self.assertEqual(Fraction(timing["logical_duration_seconds"]), Fraction(6, 25))
        self.assertEqual(Fraction(timing["logical_original_end_seconds"]), Fraction(14, 25))
        self.assertEqual(Fraction(timing["source_end_seconds"]), 1)
        self.assertEqual(Fraction(manifest["hold_last_frame_until_seconds"]), 1)
        self.assertEqual(manifest["normalized_frame_count"], 6)
        self.assertEqual(timing["source_end_method"], "max_selected_video_end_and_audio_packet_ends_minus_container_epoch")
        self.assertEqual(decode(path.parent / "media.mkv"), raw.read_bytes())
        self.assertEqual(source.read_bytes(), original)
        # This shifted Matroska reports format.duration=3 even though its
        # original source coordinates still span one second (PTS 2 through 3).
        # The derivation must use packet timestamps and subtract epoch once.
        shifted = self.root / "offset-epoch-two.mkv"
        run("ffmpeg", "-v", "error", "-copyts", "-itsoffset", "2", "-i", str(source),
            "-map", "0", "-c", "copy", "-avoid_negative_ts", "disabled", str(shifted))
        shifted_path = normalizer.normalize(shifted, self.cache, "25")
        shifted_manifest = json.loads(shifted_path.read_text(encoding="utf-8"))
        shifted_timing = shifted_manifest["original_timing"]
        self.assertEqual(Fraction(shifted_timing["container_epoch_seconds"]), 2)
        self.assertEqual(Fraction(shifted_timing["format_duration_reported_seconds"]), 3)
        self.assertEqual(Fraction(shifted_timing["normalization_start_seconds"]), Fraction(8, 25))
        self.assertEqual(Fraction(shifted_timing["logical_original_end_seconds"]), Fraction(14, 25))
        self.assertEqual(Fraction(shifted_timing["source_end_seconds"]), 1)
        self.assertEqual(Fraction(shifted_manifest["hold_last_frame_until_seconds"]), 1)
        audio_end = shifted_timing["audio_presentation_ends"][0]
        self.assertEqual((audio_end["final_packet_pts"] + audio_end["final_packet_duration"])
                         * Fraction(audio_end["time_base"]), 3)
        self.assertEqual(Fraction(audio_end["end_presentation_seconds"]), 3)
        self.assertEqual(audio_end["method"], "final_audio_packet_pts_plus_duration")
        self.assertEqual(shifted_manifest["normalized_frame_count"], 6)
        self.assertEqual(decode(shifted_path.parent / "media.mkv"), raw.read_bytes())

    def test_audio_packet_end_retains_exact_quantized_ticks(self):
        # Observed with FFmpeg 6's default PCM packetization. A format-level
        # duration of one second must not round this packet extent up to one.
        probe = {"streams": [{"index": 1, "time_base": "1/1000"}],
                 "packets": [{"stream_index": 1, "pts": 981, "duration": 18}],
                 "format": {"start_time": "0.000000", "duration": "1.000000"}}
        with mock.patch.object(normalizer, "_run", return_value=json.dumps(probe).encode()):
            audio_end = normalizer.probe_audio_ends(self.root / "quantized.mkv", "ffprobe")[0]
        self.assertEqual(Fraction(audio_end["end_presentation_seconds"]), Fraction(999, 1000))
        self.assertEqual(audio_end["final_packet_pts"], 981)
        self.assertEqual(audio_end["final_packet_duration"], 18)

    def test_exact_audio_extent_fallback_ignores_empty_stream(self):
        probe = {"streams": [{"index": 1, "time_base": "1/48000", "start_pts": 480, "duration_ts": 960},
                             {"index": 2, "time_base": "1/48000"}],
                 "packets": [{"stream_index": 1, "pts": 480}]}
        with mock.patch.object(normalizer, "_run", return_value=json.dumps(probe).encode()):
            ends = normalizer.probe_audio_ends(self.root / "audio.mkv", "ffprobe")
            self.assertEqual(len(ends), 1)
            self.assertEqual(Fraction(ends[0]["end_presentation_seconds"]), Fraction(3, 100))

    def test_unknown_final_audio_duration_is_rejected(self):
        probe = {"streams": [{"index": 1, "time_base": "1/48000"}],
                 "packets": [{"stream_index": 1, "pts": 0}]}
        with mock.patch.object(normalizer, "_run", return_value=json.dumps(probe).encode()):
            with self.assertRaisesRegex(normalizer.NormalizationError, "positive final packet duration"):
                normalizer.probe_audio_ends(self.root / "unknown-end.mkv", "ffprobe")

    def test_high_depth_hdr_and_sd_color_are_converted_to_sdr(self):
        source, _ = self.rgba_fixture()
        for trc, primaries, matrix in (("bt709", "bt709", "bt709"),
                                       ("smpte170m", "smpte170m", "smpte170m"),
                                       ("smpte2084", "bt2020", "bt2020nc"),
                                       ("arib-std-b67", "bt2020", "bt2020nc")):
            with self.subTest(trc=trc):
                video = self.root / f"{trc}.mkv"
                run("ffmpeg", "-v", "error", "-i", str(source), "-pix_fmt", "yuv444p10le",
                    "-vf", f"setparams=color_primaries={primaries}:color_trc={trc}:colorspace={matrix}",
                    "-c:v", "ffv1", str(video))
                original = video.read_bytes()
                path = normalizer.normalize(video, self.cache)
                pixels = decode(path.parent / "media.mkv")
                self.assertEqual(len(pixels), 7 * 16 * 16 * 4)
                self.assertGreater(pixels[0], pixels[1])
                self.assertEqual(pixels[3], 255)
                self.assertEqual(video.read_bytes(), original)
                self.assertEqual(json.loads(path.read_text())["original_color"]["color_transfer"], trc)
                info = json.loads(run("ffprobe", "-v", "error", "-show_streams", "-of", "json",
                                      str(path.parent / "media.mkv")))["streams"][0]
                self.assertEqual((info["pix_fmt"], info["color_transfer"]), ("bgra", "bt709"))

    def test_color_conversion_preserves_alpha(self):
        original, rgba = self.rgba_fixture()
        for trc, primaries in (("smpte170m", "smpte170m"), ("smpte2084", "bt2020")):
            with self.subTest(trc=trc):
                source = self.root / f"透過 {trc}.mkv"
                run("ffmpeg", "-v", "error", "-i", str(original), "-vf",
                    f"setparams=color_primaries={primaries}:color_trc={trc}:colorspace=smpte170m",
                    "-c:v", "ffv1", "-pix_fmt", "yuva444p10le", str(source))
                path = normalizer.normalize(source, self.cache)
                alpha = decode(path.parent / "media.mkv")[3::4]
                self.assertEqual(len(alpha), 7 * 256)
                self.assertLessEqual(max(abs(a-b) for a,b in zip(alpha, rgba[3::4]*7)), 2)

    def test_deinterlace_and_square_pixels(self):
        source = self.vfr_fixture()
        video = self.root / "fields.mkv"
        run("ffmpeg", "-v", "error", "-i", str(source), "-vf", "fps=25,setsar=3/2,setfield=tff",
            "-field_order", "tt", "-c:v", "ffv1", str(video))
        path = normalizer.normalize(video, self.cache)
        manifest = json.loads(path.read_text())
        self.assertEqual((manifest["width"], manifest["height"]), (24, 16))
        self.assertTrue(any("bwdif" in f for f in manifest["picture_filters"]))
        self.assertEqual(len(decode(path.parent / "media.mkv")), 24 * 16 * 4 * manifest["normalized_frame_count"])

    def test_rotation_changes_pixels_and_manifest_dimensions(self):
        raw = self.root / "sides.rgb"
        red, blue = bytes((255, 0, 0)), bytes((0, 0, 255))
        raw.write_bytes((red * 16 + blue * 16) * 16)
        plain, rotated = self.root / "plain.mov", self.root / "rotated.mov"
        run("ffmpeg", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "32x16",
            "-i", str(raw), "-c:v", "png", str(plain))
        run("ffmpeg", "-v", "error", "-display_rotation", "90", "-i", str(plain), "-c", "copy", str(rotated))
        path = normalizer.normalize(rotated, self.cache)
        manifest = json.loads(path.read_text())
        self.assertEqual((manifest["width"], manifest["height"]), (16, 32))
        pixels = decode(path.parent / "media.mkv")
        self.assertEqual((pixels[:3], pixels[-4:-1]), (blue, red))

    def test_corrupt_input_leaves_failed_job_without_ready_asset(self):
        broken = self.root / "broken.mkv"
        broken.write_bytes(b"not media")
        with self.assertRaises(normalizer.NormalizationError):
            normalizer.normalize(broken, self.cache)
        jobs = list(self.cache.glob(".*.incomplete-*/job.json"))
        self.assertEqual(len(jobs), 1)
        self.assertEqual(json.loads(jobs[0].read_text())["status"], "failed")
        self.assertEqual(list(self.cache.glob("*/manifest.json")), [])

    def test_cache_corruption_is_reported_without_replacing_source(self):
        source, _ = self.rgba_fixture()
        path = normalizer.normalize(source, self.cache)
        with (path.parent / "media.mkv").open("ab") as stream:
            stream.write(b"unexpected modification")
        with self.assertRaisesRegex(normalizer.NormalizationError, "integrity"):
            normalizer.normalize(source, self.cache)

    def test_repair_recovers_missing_video_and_invalid_manifest(self):
        source, pixels = self.rgba_fixture()
        initial = source.read_bytes()
        path = normalizer.normalize(source, self.cache)
        (path.parent / "media.mkv").unlink()
        self.assertEqual(normalizer.normalize(source, self.cache, repair_cache=True), path)
        path.write_text("[]", encoding="utf-8")
        self.assertEqual(normalizer.normalize(source, self.cache, repair_cache=True), path)
        self.assertEqual(decode(path.parent / "media.mkv"), pixels * 7)
        self.assertEqual(source.read_bytes(), initial)
        self.assertEqual(len(list(self.cache.glob(".*.damaged-*"))), 2)

    def test_ntsc_cfr_quantization_preserves_every_original_frame(self):
        for count, expected_count in ((6, 6), (8, 9)):
            with self.subTest(source_frames=count):
                raw = self.root / f"ntsc-{count}.rgba"
                selected = [COLORS[index % len(COLORS)] for index in range(count)]
                raw.write_bytes(b"".join(bytes((*color, 255)) * 256 for color in selected))
                source = self.root / f"ntsc-{count}.mkv"
                run("ffmpeg", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgba",
                    "-video_size", "16x16", "-framerate", "30000/1001", "-i", str(raw),
                    "-c:v", "ffv1", "-pix_fmt", "bgra", str(source))
                path = normalizer.normalize(source, self.cache, "30000/1001")
                manifest = json.loads(path.read_text(encoding="utf-8"))
                self.assertEqual(manifest["sampling_policy"], "nearest_for_verified_identical_cfr")
                self.assertTrue(manifest["cfr_grid_verification"]["verified"])
                # Eight-frame Matroska's logical end is 267ms, just after its
                # eighth nominal frame boundary. The terminal holding sample
                # is required until that original end; it is not a dropped frame.
                expected = selected + [selected[-1]] * (expected_count - count)
                self.assertEqual(decode(path.parent / "media.mkv"),
                                 b"".join(bytes((*color, 255)) * 256 for color in expected))
                self.assertEqual(manifest["normalized_frame_count"], expected_count)

    def test_verified_still_images_are_distinct_from_one_frame_video(self):
        video, pixels = self.rgba_fixture()
        png = self.root / "still.png"
        jpeg = self.root / "still.jpg"
        run("ffmpeg", "-v", "error", "-i", str(video), "-frames:v", "1",
            "-c:v", "png", "-pix_fmt", "rgba", str(png))
        run("ffmpeg", "-v", "error", "-i", str(video), "-frames:v", "1",
            "-c:v", "mjpeg", "-pix_fmt", "yuvj444p", str(jpeg))
        for source in (png, jpeg):
            before = source.read_bytes()
            # The image demuxer's nominal 1/25 second packet must not produce
            # three stored frames when the chosen derivative rate is 60fps.
            path = normalizer.normalize(source, self.cache, "60/1")
            manifest = json.loads(path.read_text(encoding="utf-8"))
            self.assertTrue(manifest["is_still_image"])
            self.assertIsNone(manifest["hold_last_frame_until_seconds"])
            self.assertEqual(manifest["sampling_policy"], "static_frame_hold")
            self.assertEqual(manifest["normalized_frame_count"], 1)
            self.assertEqual(manifest["original_timing"]["input_frame_count"], 1)
            self.assertEqual(manifest["original_timing"]["duration_semantics"], "image_demuxer_placeholder")
            self.assertEqual(manifest["stored_duration_seconds"], "1/60")
            self.assertEqual(source.read_bytes(), before)
            if source == png:
                self.assertEqual(decode(path.parent / "media.mkv"), pixels)
        ordinary = json.loads(normalizer.normalize(video, self.cache, "25").read_text(encoding="utf-8"))
        self.assertEqual(ordinary["original_timing"]["input_frame_count"], 1)
        self.assertFalse(ordinary["is_still_image"])
        self.assertEqual(ordinary["original_timing"]["duration_semantics"], "video_presentation_extent")
        self.assertEqual(ordinary["original_timing"]["logical_duration_seconds"], "1/4")


if __name__ == "__main__":
    unittest.main()
