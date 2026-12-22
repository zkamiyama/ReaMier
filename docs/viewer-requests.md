# Viewer request acceptance

The interactive Viewer owns a single persistent renderer worker. At most one
request is active, one waiting request may be overwritten, and one result is
waiting for the host to consume. The timer exchanges bounded messages without
waiting for a render, decoder, or GPU. A worker may finish an obsolete job,
but its output and errors are not a second, independent publishing path.
Offline rendering, cache rules and REAPER's audio/transport clock are unchanged.

- A stopped cursor/scrub accepts only the most recent exact request from the
  currently selected rendering context. A pick or A/B capture follows accepted
  pixels, not the last requested or requested-but-cancelled frame.
- Playback admits in request order (not ascending source PTS) and within a
  bounded deadline of twelve frame durations, limited to 150–500 ms. Latest
  visible work replaces queued work, but ordinary playhead advance does not
  cancel a viable active frame. A stopped/playing change, changed context, or a
  transport seek larger than clock + frame jitter changes the epoch. REAPER's
  preview timer sees positions, not a seek serial; a seek indistinguishable
  from ordinary neighboring playhead progress is not separately classified.
  This is a latency bound at publication, not a promise of real-time 4K
  execution or a change to temporal dependency rendering.
- Snapshot revision, tab/project, viewing or renderer options, surface
  lifetime/resize, hide and close invalidate obsolete outcomes. Invalidated
  results cannot update the accepted UI frame, error, color chips or decode
  statistics. The prior accepted frame on the same target may stay visible
  until a new one is ready; it is not treated as the current pickable image.
  Audio and offline rendering are not attached to this cancellation lane.
- Trace timings stay on the originating request. `stale` denotes a discarded
  result, failure/cancellation or superseded waiting request. A waiting request
  that never began has no worker timings. `accepted` records host handoff, not
  compositor scan-out; `failed` is reserved for a still-current error.

## Native surface ordering

The Viewer rechecks the request at the Vulkan publication boundary, after the
potentially blocking acquire and image transfer submit and immediately before
`vkQueuePresentKHR`. The single atomic epoch admission is the linearization
point: invalidation that wins before this point prevents issuing a native
presentation. Invalidation *after* a valid admission cannot retract the
already admitted operation, and the atomic operation is not atomic with the
OS call or scan-out. On late rejection the worker drains the submitted transfer
and retires the swapchain without presenting its acquired image; the next
valid request can allocate a fresh swapchain. The valid path preserves the
existing queue waits, and no wait is added to the REAPER timer. Buffer and
device references borrowed from `VulkanPreview` are not retained past the
synchronous renderer callback. Fully decoupled native present ownership and
scan-out completion are outside this patch.

## Completed native lease and WSI rail

A windowed private renderer now returns its completed RGBA32F display buffer
as a move-only lease after its composition completion wait. An independent
bounded WSI worker consumes it. The existing buffer slot stays allocated and
charged to the renderer; reservation does not allocate another image/slot or
move the Vulkan device between threads. The renderer implementation and its
private device outlive the wrapper if an accepted lease is still in flight.
Renderer reuse reports busy until the lease returns, without holding the
renderer/frame lock or waiting on the host or render worker. Two simultaneous
GPU composites are not part of this one-slot design.

The WSI worker submits the copy with its own fence, waits for that buffer's
last use, and then rechecks generation immediately before native presentation.
No app-owned present semaphore is held by the platform; acquired images with
no valid presentation are retired safely. Queue-wide idle is reserved for
swapchain retirement, not each successful copy. The fence is not a display
scan-out event. A host close invalidates present admission immediately and
retires the two workers before destroying the window; normal UI ticks do not
join them. Request trace render timing and WSI copy/wait/admission remain
distinguishable.

A current WSI failure can still recomposite once using the existing FP32
working-space fallback, only after the source lease is returned. The display
buffer alone does not provide equivalent working-space pixels, A/B samples or
the existing color processor. Stale or expired WSI work does not request a
fallback. Media preparation, offline output, transfer/working color and cache
format are not changed.
