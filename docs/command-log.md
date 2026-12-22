# Command Log

In Video or Compositing, open **ReaMier → Panels → Show Command Log**. The
built-in workspace opens it automatically in a bottom docker. If REAPER has
no distinct bottom slot available, it may be a neighboring native docker tab
or float when no bottom docker exists. Drag/resize it normally. Custom window
sets and intentionally closed panels are respected. **Reset Workspace**
restores the built-in placement for that workspace.

Rows show an ascending session sequence, milliseconds since the plug-in loaded,
severity, subsystem and a short diagnostic. The panel follows new events until
you scroll or pause. Filter by topic or severity. Copy writes only the current
filtered retained text to the system clipboard. No background file is created.

For a black MP4, open the log, insert a clip on a marked Video track, place the
cursor inside it, and open the Viewer. Look for a **media** eligibility summary
and preparation events, then a decoded frame / Viewer delivery or specific
limiting state. A Sound track's items are not sent through this video model.
A completed output frame can still be empty (for example, at a gap);
the Viewer reports new decode work only for an accepted request on the
currently viewed scope. A cached frame can display without reporting new
decode, and an accepted request can involve multiple sources. Check existing **Status →
Media Sources** and **Rendering** for operator details. Neither a successful
package test nor this trace identifies the root cause on a different Windows
machine.

This is ReaMier diagnostic instrumentation, not a recording of every REAPER
action, input event or mouse coordinate. Hot paint and playback paths do not
block on the log; the ring keeps at most 384 entries and can omit contended
writes. Repeated frame states are coalesced. Project files, Undo history,
source names and absolute paths aren't copied into this log. Raw FFmpeg/Python
output and environment variable values are not collected. Existing Status
may contain paths and must be reviewed separately before sharing.
