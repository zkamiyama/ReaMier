# SPDX-License-Identifier: GPL-3.0-or-later
"""Summarize playback handoffs in a native Viewer trace.

Direct API success and CPU paint requests measure host work. Physical
visibility requires a separate screen measurement. Queue timings describe
entry to the presentation API and its return. Sequence gaps count
unobserved clock slots between handoffs within one generation. A capture
may start or end mid-playback, so both edges are excluded.
"""
import argparse
import csv
import json
from collections import defaultdict


def millis(values):
    if not values:
        return None
    values.sort()
    n = len(values)
    # Nearest rank, including the maximum for small p99 samples.
    return {"n": n, **{f"p{p}": values[(p * n - 1) // 100] / 1e6 for p in (50, 95, 99)}}


def intervals(groups):
    """UI observation can be out of order. Do not span seeks or captures."""
    result = []
    for group in groups.values():
        group.sort()
        result.extend(b - a for a, b in zip(group, group[1:]))
    return millis(result)


def presentation_timing(handoffs):
    """Zero means unavailable. Slot errors are signed and never wrap at a refresh."""
    entries, targets = defaultdict(list), defaultdict(list)
    prep, transfer, planned, waited = [], [], [], []
    returned, error, refresh = [], [], []
    late = 0
    for row in handoffs:
        if row["direct_api_ok"] != "1":
            continue
        scope = row["capture_id"], row["generation"]
        worker = int(row.get("worker_begin_ns") or 0)
        start = int(row.get("present_begin_ns") or 0)
        ready = int(row.get("transfer_ready_ns") or 0)
        slot = int(row.get("slot_ns") or 0)
        queue = int(row.get("queue_begin_ns") or 0)
        end = int(row.get("present_end_ns") or 0)
        period = int(row.get("refresh_ns") or 0)
        if 0 < worker <= ready:
            prep.append(ready - worker)
        if 0 < start <= ready:
            transfer.append(ready - start)
        if queue:
            entries[scope].append(queue)
            if end >= queue:
                returned.append(end - queue)
        if not slot:
            continue
        targets[scope].append(slot)
        if period:
            refresh.append(period)
        if ready:
            late += ready > slot
            planned.append(max(0, slot - ready))
        if queue:
            error.append(queue - slot)
            if 0 < ready <= queue:
                # Includes timer wake-up and admission checks after the planned hold.
                waited.append(queue - ready)
    return dict(worker_to_ready_ms=millis(prep), transfer_ms=millis(transfer),
                planned_wait_ms=millis(planned), ready_to_queue_ms=millis(waited),
                late_transfers=late if planned else None, timed_transfers=len(planned) or None,
                queue_interval_ms=intervals(entries), slot_interval_ms=intervals(targets),
                queue_phase_error_ms=millis(error), refresh_ms=millis(refresh),
                queue_absolute_error_ms=millis([abs(v) for v in error]),
                queue_over_1ms=sum(abs(v) > 1_000_000 for v in error) if error else None,
                queue_early=sum(v < 0 for v in error) if error else None,
                queue_to_return_ms=millis(returned))


def summarize(stream):
    reader = csv.DictReader(stream)
    columns = set(reader.fieldnames or ())
    required = {"capture_id", "event", "generation", "playing", "direct_api_ok", "frame_to_paint"}
    if not required <= columns:
        raise ValueError("Missing Viewer trace columns " + ", ".join(sorted(required - columns)))
    handoffs = []
    durations = []
    times = defaultdict(list)
    slots = defaultdict(set)
    accepted = 0
    for row in reader:
        if row["playing"] != "1":
            continue
        accepted += row["event"] == "accepted"
        direct = row["direct_api_ok"] == "1"
        sent = direct or row["frame_to_paint"] == "1"
        if "presented" in row and row["presented"] != str(int(sent)):
            raise ValueError(f"Inconsistent handoff at row {reader.line_num}")
        if not sent:
            continue
        # Multiple clocked outputs can share the same UI request ID.
        handoffs.append(row)
        scope = row["capture_id"], row["generation"]
        if row.get("clocked") == "1":
            slots[scope].add(int(row["sequence"]))
        if direct and row.get("present_begin_ns") and row.get("present_end_ns"):
            start, end = int(row["present_begin_ns"]), int(row["present_end_ns"])
            if start and end >= start:
                durations.append(end - start)
                times[scope].append(end)

    def total(field):
        if field in columns:
            return sum(int(row[field]) for row in handoffs)
        return None

    gaps = [max(group) - min(group) + 1 - len(group) for group in slots.values() if len(group) > 1]
    return dict(ui_accepted=accepted, handoffs=len(handoffs),
                stale_handoffs=sum(row["event"] == "stale" for row in handoffs),
                direct_api_ok=total("direct_api_ok"), frame_to_paint=total("frame_to_paint"),
                resident_handoffs=total("resident_viewer_hit"), clocked_handoffs=total("clocked"),
                clocked_sequence_gaps=sum(gaps) if gaps else None,
                handoff_decodes=total("decodes"), handoff_composes=total("composes"),
                direct_duration_ms=millis(durations), direct_interval_ms=intervals(times),
                **presentation_timing(handoffs))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=argparse.FileType("r", encoding="utf-8-sig"))
    args = parser.parse_args()
    try:
        print(json.dumps(summarize(args.trace), indent=2))
    except (KeyError, TypeError, ValueError) as exc:
        parser.error(str(exc))
