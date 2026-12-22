#!/usr/bin/env python3
"""Phase 12a diagnostic only: bit-exact Viewer-precision compression and owned I/O."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from array import array
import concurrent.futures
import ctypes as C
import ctypes.util
from dataclasses import dataclass
import math
import os
from pathlib import Path
import random
import statistics
import struct
import sys
import tempfile
import threading
import time
import zlib
import json

MIB = 1 << 20
MAX_FRAME = 32 * MIB  # #88 viewer_ram_policy.hpp, before compression.
HEADER = struct.Struct("<8sBBHIIQQQQ32sI")
CRC = struct.Struct("<I")
MAGIC = b"RM12LAB\x00"
CLOCK = time.monotonic_ns


class Codecs:
    def __init__(self, lz4, zstd):
        self.lz4 = C.CDLL(lz4 or ctypes.util.find_library("lz4") or "liblz4.so.1")
        self.zstd = C.CDLL(zstd or ctypes.util.find_library("zstd") or "libzstd.so.1")

        def bind(dll, name, result, *args):
            f = getattr(dll, name)
            f.restype, f.argtypes = result, args
            return f

        integer, size, ptr = C.c_int, C.c_size_t, C.c_void_p
        self.lb = bind(self.lz4, "LZ4_compressBound", integer, integer)
        self.lc = bind(self.lz4, "LZ4_compress_default", integer, ptr, ptr, integer, integer)
        self.ld = bind(self.lz4, "LZ4_decompress_safe", integer, ptr, ptr, integer, integer)
        self.zb = bind(self.zstd, "ZSTD_compressBound", size, size)
        self.zc = bind(self.zstd, "ZSTD_compress", size, ptr, size, ptr, size, integer)
        self.zd = bind(self.zstd, "ZSTD_decompress", size, ptr, size, ptr, size)
        self.ze = bind(self.zstd, "ZSTD_isError", C.c_uint, size)
        self.version = {
            "lz4": bind(self.lz4, "LZ4_versionString", C.c_char_p)().decode(),
            "zstd": bind(self.zstd, "ZSTD_versionString", C.c_char_p)().decode(),
            "lz4_library": self.lz4._name,
            "zstd_library": self.zstd._name,
        }

    def compress(self, codec, data):
        if codec == 0:
            return data
        n = len(data)
        capacity = self.lb(n) if codec == 1 else self.zb(n)
        out = C.create_string_buffer(capacity)
        if codec == 1:
            amount = self.lc(data, out, n, capacity)
            if amount <= 0:
                raise ValueError("LZ4 compression failure")
        else:
            amount = self.zc(out, capacity, data, n, codec - 1)
            if self.ze(amount):
                raise ValueError("Zstd compression failure")
        return out[:amount]

    def decompress(self, codec, encoded, n):
        if codec == 0:
            if len(encoded) != n:
                raise ValueError("raw length mismatch")
            return encoded
        out = C.create_string_buffer(n)
        if codec == 1:
            result = self.ld(encoded, out, len(encoded), n)
        else:
            result = self.zd(out, n, encoded, len(encoded))
        if result != n:
            raise ValueError("decompressed length mismatch")
        return out.raw


@dataclass(frozen=True)
class Key:
    epoch: int
    frame: int
    scene: bytes

    def __post_init__(self):
        if len(self.scene) != 32:
            raise ValueError("scene identity must be exactly 32 bytes")


def frame_length(width, height, raw_max=MAX_FRAME):
    size = width * height * 16
    if min(width, height) <= 0 or not 0 < size <= raw_max:
        raise ValueError("frame exceeds uncompressed admission")
    return size


def pack(codecs, codec, key, width, height, raw):
    n = frame_length(width, height)
    if len(raw) != n or codec not in (0, 1, 2, 4):
        raise ValueError("bad input geometry or codec")
    encoded = codecs.compress(codec, raw)
    # No frame can occupy more bytes than its raw form plus the small header.
    used = codec
    if len(encoded) >= n:
        used, encoded = 0, raw
    head = HEADER.pack(MAGIC, 1, used, 0, width, height, n, len(encoded),
                       key.epoch, key.frame, key.scene, zlib.crc32(raw))
    checksum = CRC.pack(zlib.crc32(encoded, zlib.crc32(head)))
    return b"".join((head, checksum, encoded))


def unpack(codecs, blob, key, width, height):
    offset = HEADER.size + CRC.size
    if not offset <= len(blob) <= offset + MAX_FRAME:
        raise ValueError("unexpected envelope length")
    magic, v, codec, reserved, w, h, n, stored, epoch, frame, scene, raw_crc = HEADER.unpack_from(blob)
    if ((magic, v, reserved) != (MAGIC, 1, 0) or codec not in (0, 1, 2, 4)
            or (w, h) != (width, height) or (epoch, frame, scene) != (key.epoch, key.frame, key.scene)
            or n != frame_length(w, h) or not 0 < stored <= n or len(blob) != offset + stored):
        raise ValueError("format, identity, or length mismatch")
    payload = bytes(blob[offset:])
    actual = zlib.crc32(payload, zlib.crc32(blob[:HEADER.size]))
    if actual != CRC.unpack_from(blob, HEADER.size)[0]:
        raise ValueError("envelope checksum mismatch")
    raw = codecs.decompress(codec, payload, n)
    if zlib.crc32(raw) != raw_crc:
        raise ValueError("decoded checksum mismatch")
    return raw


def synthetic(kind, width, height):
    if kind == "constant":
        return struct.pack("<4f", 0.18, 0.38, 0.85, 1.0) * (width * height)
    if kind == "gradient-over-grain":
        # Distinct rows, smooth fields, alpha edges and repeatable low-amplitude grain.
        rng = random.Random(5417)
        result = array("f")
        noise = [rng.random() * .02 for _ in range(313)]
        xs = [x / width for x in range(width)]
        for row in range(height):
            y = row / height
            for col, x in enumerate(xs):
                i = noise[(row * 7 + col * 11) % len(noise)]
                result.extend((x + i, y + i, (x + y) * .5 - i, 1.0 if col >= width // 8 else x))
    elif kind == "independent-noise":
        rng = random.Random(649)
        result = array("f", (rng.random() for _ in range(width * height * 4)))
    else:
        raise ValueError(kind)
    if result.itemsize != 4:
        raise ValueError("requires binary32")
    if sys.byteorder != "little":
        result.byteswap()
    return result.tobytes()


def mutate(blob, offset):
    bad = bytearray(blob)
    bad[offset] ^= 1
    return bytes(bad)


def must_miss(action):
    try:
        action()
    except (OSError, ValueError):
        return
    raise AssertionError("bad data was accepted")


def tests(codecs):
    width, height = 4, 3
    key = Key(7, 99, b"x" * 32)
    # Preserve signed zero, NaN payloads, subnormal, +inf and out-of-display-range bits.
    raw = struct.pack("<8I", 0, 0x80000000, 0x7FC12345, 0xFFFFFFFF, 1, 0x7F800000, 0x3F800000, 0xC0000000) * 6
    for codec in (0, 1, 2, 4):
        blob = pack(codecs, codec, key, width, height, raw)
        assert unpack(codecs, blob, key, width, height) == raw
        for malformed in (blob[:1], blob[:-1], blob + b"x", mutate(blob, 1),
                          mutate(blob, HEADER.size + CRC.size), mutate(blob, HEADER.size),
                          mutate(blob, 22)):
            must_miss(lambda: unpack(codecs, malformed, key, width, height))
        # Valid wire checksum but wrong decoded checksum is a separate gate.
        forged = bytearray(blob)
        forged[HEADER.size - 1] ^= 1
        payload = forged[HEADER.size + CRC.size:]
        CRC.pack_into(forged, HEADER.size, zlib.crc32(payload, zlib.crc32(forged[:HEADER.size])))
        must_miss(lambda: unpack(codecs, forged, key, width, height))
        for wrong in (Key(8, 99, key.scene), Key(7, 100, key.scene), Key(7, 99, b"y" * 32)):
            must_miss(lambda: unpack(codecs, blob, wrong, width, height))
        must_miss(lambda: unpack(codecs, blob, key, 3, 4))
    must_miss(lambda: frame_length(3840, 2160))
    for size in (0, -1):
        must_miss(lambda: frame_length(size, 720))
    return {"format_corruption_stale_wrong_id_and_oversize": "pass",
            "preserved_special_float_bytes": True}


@dataclass(frozen=True)
class Ticket:
    key: Key
    born: int
    reserved: int
    cancel: threading.Event


def eligible(ticket, key, now, ttl):
    return (ticket.key == key and not ticket.cancel.is_set()
            and 0 <= now - ticket.born < ttl)


class SingleStage:
    """Lab one in flight. Production must also isolate the completion-side memory releases."""
    def __init__(self, quota, ttl_ns, clock=CLOCK):
        self.quota, self.ttl_ns, self.clock = quota, ttl_ns, clock
        self.pool = concurrent.futures.ThreadPoolExecutor(max_workers=1, thread_name_prefix="rm12-lab")
        self.job = self.ticket = None

    def offer(self, key, reservation, action):
        if self.job is not None or not 0 < reservation <= self.quota or self.ttl_ns <= 0:
            return False
        ticket = Ticket(key, self.clock(), reservation, threading.Event())
        self.ticket = ticket
        self.job = self.pool.submit(action, ticket)
        return True

    def cancel(self):
        if self.ticket is not None:
            self.ticket.cancel.set()

    def poll(self, key):
        if self.job is None or not self.job.done():
            return None
        job, self.job = self.job, None
        ticket, self.ticket = self.ticket, None
        if not eligible(ticket, key, self.clock(), self.ttl_ns):
            return None
        try:
            return job.result()  # completed above, not waiting for I/O
        except (OSError, ValueError):
            return None

    def close(self):
        # Explicit teardown of this disposable benchmark, NEVER a foreground/transport hook.
        self.cancel()
        self.pool.shutdown(wait=True, cancel_futures=True)


def test_stage():
    started, unblock = threading.Event(), threading.Event()
    key = Key(7, 99, b"x" * 32)
    now = [12]
    stage = SingleStage(4, 10, lambda: now[0])
    def blocked(ticket):
        assert ticket.reserved == 4
        started.set()
        if not unblock.wait(5):
            raise AssertionError("lab simulated I/O timed out")
        return "finished bytes"
    try:
        assert not stage.offer(key, 5, blocked)
        assert stage.offer(key, 4, blocked)
        assert started.wait(5)
        assert stage.poll(key) is None and not unblock.is_set()
        stage.cancel()
        assert stage.poll(key) is None and not stage.offer(key, 1, blocked)
        unblock.set()
        stage.job.result(timeout=5)
        assert stage.poll(key) is None
        for current, finish, expected in ((key, 21, "done"),
                                          (Key(8, 99, key.scene), 21, None),
                                          (key, 22, None)):
            now[0] = 12
            assert stage.offer(key, 4, lambda _ticket: "done")
            stage.job.result(timeout=5)
            now[0] = finish
            assert stage.poll(current) == expected
        now[0] = 12
        def bad(_ticket):
            raise OSError("synthetic short/read denied")
        assert stage.offer(key, 1, bad)
        try:
            stage.job.result(timeout=5)
        except OSError:
            pass
        assert stage.poll(key) is None
    finally:
        unblock.set()
        stage.close()
    return {"pending_busy_cancel_old_epoch_exact_ttl_io_error_miss": "pass",
            "blocking_operation_continues_after_logical_cancel": True}


def test_disk_files(codecs, root):
    """Opt-in only. Check reads against actually truncated/corrupt owned files."""
    key = Key(1, 1, b"d" * 32)
    raw = synthetic("constant", 16, 16)
    record = pack(codecs, 1, key, 16, 16, raw)
    with tempfile.TemporaryDirectory(dir=root, prefix="reamier-12a-selftest-") as owned:
        for kind, data in (("valid", record), ("truncated", record[:-5]),
                           ("corrupt", mutate(record, len(record) - 1))):
            path = Path(owned) / (kind + ".bin")
            with path.open("xb") as f:
                if f.write(data) != len(data):
                    raise OSError("short test write")

            def read():
                with path.open("rb") as f:
                    return unpack(codecs, f.read(len(record) + 1), key, 16, 16)

            if kind == "valid":
                assert read() == raw
            else:
                must_miss(read)
        must_miss(lambda: (Path(owned) / "not-present.bin").open("rb"))
    return "pass"


def disk_roundtrip(codecs, root, width, height, raw, codec, key, quota, age_ms, flush):
    # One fresh private child directory for each trial. Never use a pre-existing cache path.
    stage = SingleStage(quota, int(age_ms * 1_000_000))
    def action(ticket):
        blob = pack(codecs, codec, key, width, height, raw)
        if len(blob) > ticket.reserved or not eligible(ticket, key, CLOCK(), stage.ttl_ns):
            return None
        with tempfile.TemporaryDirectory(dir=root, prefix="reamier-12a-") as temp:
            file = Path(temp) / "witness.bin"
            begin = CLOCK()
            with file.open("xb") as f:
                if f.write(blob) != len(blob):
                    raise OSError("short write")
                f.flush()
                if flush:
                    os.fsync(f.fileno())
            wrote = CLOCK()
            if not eligible(ticket, key, CLOCK(), stage.ttl_ns):
                return None
            with file.open("rb") as f:
                copy = f.read(ticket.reserved + 1)
            read = CLOCK()
            restored = unpack(codecs, copy, key, width, height)
            if restored != raw:
                raise AssertionError("on-disk frame differs")
            return {"status": "match", "write_ms": (wrote-begin)/1e6, "read_ms": (read-wrote)/1e6,
                    "record_bytes": len(blob)}
    try:
        reserved = len(raw) + HEADER.size + CRC.size
        if not stage.offer(key, reserved, action):
            return {"status": "not-admitted", "conservative_reserved_bytes": reserved}
        # A harness driver (not playback) waits so the OS result and failure are visible.
        try:
            stage.job.result(timeout=max(0.1, age_ms/1000))
        except (concurrent.futures.TimeoutError, OSError, ValueError) as err:
            return {"status": "miss", "error": f"{type(err).__name__}: {err}"}
        return stage.poll(key) or {"status": "miss", "error": "expired or canceled"}
    finally:
        stage.close()


def points(values):
    return {"median_ms": round(statistics.median(values), 3),
            "p95_ms": round(sorted(values)[math.ceil(.95 * len(values)) - 1], 3)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lz4", help="optional path/name of tested LZ4 shared library")
    parser.add_argument("--zstd", help="optional path/name of tested Zstd shared library")
    parser.add_argument("--resolution", choices=["720p", "1080p", "both"], default="720p")
    parser.add_argument("--repeat", type=int, default=7)
    parser.add_argument("--render-ms", type=float, help="measured comparable render wall-time budget, if any")
    parser.add_argument("--scratch-dir", type=Path, help="parent for an owned, disposable benchmark directory")
    parser.add_argument("--disk-mib", type=int, default=0, help="bounded write size; default zero disables disk")
    parser.add_argument("--age-ms", type=float, default=2000)
    parser.add_argument("--fsync", action="store_true", help="include explicit OS flush; does not control caches")
    opts = parser.parse_args()
    if (not 3 <= opts.repeat <= 100 or not math.isfinite(opts.age_ms) or opts.age_ms <= 0
            or not 0 <= opts.disk_mib <= 128 or bool(opts.disk_mib) != bool(opts.scratch_dir)
            or opts.render_ms is not None and (not math.isfinite(opts.render_ms) or opts.render_ms <= 0)):
        parser.error("invalid count/age/render budget or disk quota; disk requires BOTH owned scratch and nonzero quota")
    if not __debug__:
        parser.error("do not disable laboratory assertions with -O")
    codecs = Codecs(opts.lz4, opts.zstd)
    report = {"codecs": codecs.version, "self_tests": {**tests(codecs), **test_stage()},
              "max_uncompressed_frame_bytes": MAX_FRAME,
              "uhd_bytes_without_pitch": 3840*2160*16, "uhd": "not-admitted",
              "render_budget_ms_if_measured": opts.render_ms, "cases": []}
    disk_failed = False
    if opts.scratch_dir:
        try:
            file_tests = test_disk_files(codecs, opts.scratch_dir)
        except OSError as err:
            report["disk"] = {"status": "not-tested", "error": f"{type(err).__name__}: {err}"}
            opts.scratch_dir = None
            disk_failed = True
        else:
            report["disk"] = {"status": "requested", "includes_write_flush": opts.fsync,
                              "read_may_be_os_page_cache": True, "quota_MiB": opts.disk_mib,
                              "actual_file_corruption_truncation_missing_tests": file_tests}
    else:
        report["disk"] = {"status": "off", "quota_MiB": 0}
    key = Key(17, 840, b"synthetic display scene".ljust(32, b"\x00"))
    modes = [(0, "raw"), (1, "lz4"), (2, "zstd1"), (4, "zstd3")]
    for label, width, height in (("720p", 1280, 720), ("1080p", 1920, 1080)):
        if opts.resolution not in (label, "both"):
            continue
        for kind in ("constant", "gradient-over-grain", "independent-noise"):
            src = synthetic(kind, width, height)
            order = []
            cases = {codec: {"store": [], "restore": []} for codec, _ in modes}
            for rep in range(opts.repeat + 1):
                # First iteration warms the allocator; interleave all measured routes deterministically.
                order = modes[:]
                random.Random(592 + rep).shuffle(order)
                for codec, _name in order:
                    started = CLOCK()
                    blob = pack(codecs, codec, key, width, height, src)
                    middle = CLOCK()
                    restored = unpack(codecs, blob, key, width, height)
                    finished = CLOCK()
                    if restored != src:
                        raise AssertionError("full byte comparison failed")
                    if rep:
                        cases[codec]["store"].append((middle-started)/1e6)
                        cases[codec]["restore"].append((finished-middle)/1e6)
                        cases[codec]["stored_bytes"] = len(blob)
                        cases[codec]["effective"] = blob[9]
                    del restored, blob
            for codec, name in modes:
                sample = cases[codec]
                restore = points(sample["restore"])
                row = {"resolution": label, "synthetic": kind, "codec": name,
                       "effective_codec_id": sample["effective"], "raw_bytes": len(src),
                       "stored_bytes": sample["stored_bytes"],
                       "stored_over_raw": round(sample["stored_bytes"]/len(src), 6),
                       "pack": points(sample["store"]), "unpack": restore,
                       "bit_exact": True}
                if opts.render_ms is not None:
                    row["unpack_p95_alone_less_than_render_budget"] = restore["p95_ms"] < opts.render_ms
                if opts.scratch_dir:
                    row["owned_disk_io"] = disk_roundtrip(codecs, opts.scratch_dir, width, height, src,
                                                         codec, key, opts.disk_mib*MIB,
                                                         opts.age_ms, opts.fsync)
                    disk_failed |= row["owned_disk_io"]["status"] != "match"
                report["cases"].append(row)
    print(json.dumps(report, indent=2))
    return 2 if disk_failed else 0


if __name__ == "__main__":
    sys.exit(main())
