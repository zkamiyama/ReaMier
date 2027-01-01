# SPDX-License-Identifier: GPL-3.0-or-later
"""Regression checks for ordinary playback trace analysis."""
from io import StringIO
from pathlib import Path
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from viewer_trace import summarize


# A direct call finished before a seek. The UI marked it stale afterwards.
# The next output shares its UI request ID and crosses the loop boundary.
report = summarize(StringIO("""capture_id,request_id,event,generation,playing,direct_api_ok,frame_to_paint,presented,clocked,sequence,present_begin_ns,present_end_ns,resident_viewer_hit,decodes,composes
1,3,submitted,5,1,0,0,0,0,0,0,0,0,0,0
1,3,stale,5,1,1,0,1,1,8,1000000,3000000,1,0,0
1,3,accepted,5,1,1,0,1,1,9,33000000,36000000,1,0,0
1,4,stale,5,1,0,0,0,1,10,0,0,0,0,0
1,5,accepted,5,1,1,0,1,1,11,95000000,102000000,0,3,1
1,6,accepted,6,1,1,0,1,1,1,900000000,908000000,1,0,0
1,7,accepted,7,1,0,1,1,0,0,0,0,0,1,1
1,8,accepted,8,0,1,0,1,0,0,0,0,0,0,0
"""))
assert report["ui_accepted"] == 4 and report["stale_handoffs"] == 1
assert report["handoffs"] == 5 and report["direct_api_ok"] == 4 and report["frame_to_paint"] == 1
assert report["resident_handoffs"] == 3 and report["clocked_sequence_gaps"] == 1
assert report["handoff_decodes"] == 4 and report["handoff_composes"] == 2
assert report["direct_interval_ms"] == dict(n=2, p50=33, p95=66, p99=66)
assert report["direct_duration_ms"] == dict(n=4, p50=3, p95=8, p99=8)

# Legacy CSV still records direct API outcomes. Missing instrumentation
# must not turn into a claim of zero decodes or zero frame losses.
legacy = summarize(StringIO("""capture_id,request_id,event,generation,playing,direct_api_ok,frame_to_paint,resident_viewer_hit
1,1,stale,1,1,1,0,1
1,2,accepted,2,1,0,0,0
"""))
assert legacy["handoffs"] == legacy["stale_handoffs"] == 1
assert legacy["handoff_decodes"] is None and legacy["clocked_sequence_gaps"] is None
assert legacy["direct_interval_ms"] is None

empty = summarize(StringIO("""capture_id,event,generation,playing,direct_api_ok,frame_to_paint
1,submitted,5,1,0,0
"""))
assert empty["direct_api_ok"] == empty["frame_to_paint"] == empty["handoffs"] == 0
# Times are relative to capture start. UI observation order can differ
# from queue order. A stale handoff is still an actual queue entry.
paced = summarize(StringIO("""capture_id,event,generation,playing,direct_api_ok,frame_to_paint,worker_begin_ns,present_begin_ns,transfer_ready_ns,slot_ns,queue_begin_ns,present_end_ns,refresh_ns
1,accepted,5,1,1,0,35000000,42000000,54000000,50000000,55000000,61000000,16000000
1,stale,5,1,1,0,3000000,10000000,12000000,18000000,19000000,20000000,16000000
1,accepted,5,1,1,0,66000000,70000000,82000000,82000000,82000000,84000000,16000000
1,stale,5,1,0,0,90000000,96000000,115000000,114000000,0,116000000,16000000
1,accepted,5,0,1,0,90000000,96000000,115000000,114000000,116000000,117000000,16000000
1,accepted,6,1,1,0,0,0,0,0,120000000,0,0
2,accepted,5,1,1,0,0,0,0,0,400000000,0,0
"""))
assert paced["worker_to_ready_ms"] == dict(n=3, p50=16, p95=19, p99=19)
assert paced["transfer_ms"] == dict(n=3, p50=12, p95=12, p99=12)
assert paced["planned_wait_ms"] == dict(n=3, p50=0, p95=6, p99=6)
assert paced["ready_to_queue_ms"] == dict(n=3, p50=1, p95=7, p99=7)
assert paced["late_transfers"] == 1 and paced["timed_transfers"] == 3
assert paced["queue_interval_ms"] == dict(n=2, p50=27, p95=36, p99=36)
assert paced["slot_interval_ms"] == dict(n=2, p50=32, p95=32, p99=32)
assert paced["queue_phase_error_ms"] == dict(n=3, p50=1, p95=5, p99=5)
assert paced["refresh_ms"] == dict(n=3, p50=16, p95=16, p99=16)
assert paced["queue_to_return_ms"] == dict(n=3, p50=2, p95=6, p99=6)

# Missing timestamps and zero sentinels are not observations. A transfer
# exactly on time counts in the denominator but is not late.
partial = summarize(StringIO("""capture_id,event,generation,playing,direct_api_ok,frame_to_paint,transfer_ready_ns,slot_ns
1,accepted,1,1,1,0,0,1
1,accepted,1,1,1,0,10,0
1,accepted,1,1,1,0,20,20
"""))
assert partial["late_transfers"] == 0 and partial["timed_transfers"] == 1
assert partial["queue_phase_error_ms"] is None and partial["ready_to_queue_ms"] is None
# A full refresh of delay must not wrap into a small signed phase error.
delayed = summarize(StringIO("""capture_id,event,generation,playing,direct_api_ok,frame_to_paint,queue_begin_ns,slot_ns,refresh_ns
1,accepted,1,1,1,0,46000000,29000000,16666667
"""))
assert delayed["queue_phase_error_ms"]["p99"] == 17
assert delayed["timed_transfers"] is None
early = summarize(StringIO("""capture_id,event,generation,playing,direct_api_ok,frame_to_paint,queue_begin_ns,slot_ns
1,accepted,1,1,1,0,19500000,20000000
1,accepted,1,1,1,0,30100000,30000000
1,accepted,1,1,1,0,41000000,40000000
1,accepted,1,1,1,0,51000001,50000000
"""))
assert early["queue_phase_error_ms"]["p50"] == .1
assert early["queue_absolute_error_ms"] == dict(n=4, p50=.5, p95=1.000001, p99=1.000001)
assert early["queue_over_1ms"] == 1 and early["queue_early"] == 1
assert partial["queue_absolute_error_ms"] is None and partial["queue_over_1ms"] is None

for older in (legacy, report, empty):
    assert older["late_transfers"] is None and older["timed_transfers"] is None
    assert older["queue_interval_ms"] is None and older["planned_wait_ms"] is None
print("Viewer trace handoffs, late observation, sequence gaps, pacing, CPU paint and legacy CSV passed")
