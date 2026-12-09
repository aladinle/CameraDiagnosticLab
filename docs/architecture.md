# Architecture — Milestone 2

## Components and flow

`capture_sources.cpp` implements `CaptureSource::open/read`: deterministic synthetic input and optional OpenCV webcam capture (DirectShow on Windows). A source is opened, read, and destroyed on its capture worker. An injected source is transferred from the owner before first use. The non-Windows CAP_ANY branch is not a validated Linux backend.

`CaptureSession` coordinates capture and processing workers. `processing.cpp` prepares packed RGB8 without any OpenGL dependency. `main.cpp` owns the window/context, texture, and ImGui UI. `snapshot.cpp` writes original BGR PNG plus JSON evidence. Diagnostics currently live in headless tests; production diagnostic CLI and persistence belong to later milestones.

```text
Capture worker                    Processing worker                 Main/context thread
open/read -> BGR clone -> [3 waiting frames, FIFO] -> RGB conversion -> [latest mailbox] -> texture/ImGui
                         full: evict oldest waiting                  replace unacquired
                                                                                |
                                                                        one async PNG save
```

At executable startup, call cv::setNumThreads(1) before any workers to keep OpenCV operations serial inside the application workers. This avoids an additional OpenCV Concurrency runtime pool; it does not prevent graphics/drivers/OS services from using threads. The library itself does not mutate this global setting, so an embedding caller owns the startup policy.

Capture and processing run independently; slow conversion no longer blocks acquisition. Each worker has exactly one owner. One mutex protects queue/status/flags, and one condition variable wakes processing, synthetic pacing, and cancellation. No locks are held during camera calls, image conversion, graphics, or file I/O.

## Ownership and bounds

A Mat copy is shallow. Clone BGR after read to isolate a backend that reuses storage. The queue transfers a shared frame to the processor, which alone adds RGB and processing timestamps. Only then publish `shared_ptr<const Frame>`. No consumer may mutate published BGR/RGB, including through a shallow Mat alias. `const Mat` does not enforce deep immutability; clone before editing. The optional processor override is a testing seam; it must return owned packed RGB8 of input dimensions and eventually return.

The capture-to-processing queue holds at most three waiting frames. Overflow evicts the oldest waiting frame and increments processing_drops. It never overwrites in-flight processing storage. Queue capacity is a named constant, not a user-facing tuning control. The processed-to-UI mailbox holds one latest frame. Replacing a pending, unacquired frame increments display_drops. `acquire_display_frame()` clears that pending marker once; merely reading status does not consume a frame. The UI skips acquisition while minimized. A frame picked up but never drawn is an acquisition, not a submission.

Additional bounded owners: one producer frame, one in-flight processor frame, UI current frame, one pending save, and short-lived status snapshots. Backend buffers and allocator caches are outside the queue bound. External users of the core API could retain arbitrary shared frames; the shipped consumers deliberately retain only bounded snapshots. The bound prevents queue growth, not all possible memory allocation in a graphics/camera stack.

## Identity, timing, and counters

Each start increments a session-local run ID. Frame IDs restart at zero and count admitted valid frames. All frame timestamps use steady_clock. No timestamp is a sensor or transport timestamp. Capture timestamps are taken immediately after successful read; enqueue time follows the BGR clone.

| Indicator | Exact meaning |
|---|---|
| captured | Valid owned frames admitted to the queue; excludes an in-flight read/copy abandoned during stop |
| processed | Frames with valid completed RGB output, including a processor finishing during stop |
| processing_drops | Oldest waiting frames evicted when the three-frame queue is full |
| display_drops | Completed frames replaced in the latest mailbox before UI acquisition |
| shutdown_discards | Waiting frames released by stop or pipeline error; separate from overflow |
| processing_failures | In-flight frames whose processor throws or returns an invalid format |
| display_acquired | Unique mailbox frames picked up for UI use |
| display_submitted | Unique frames handed to the CPU graphics-render submission path; deduplicated by run/frame |
| queue depth / peak | Current waiting frames / highest depth this run; excludes in-flight processing |
| queue wait ms | Processing start minus enqueue time, excluding the capture BGR copy |
| processing ms | RGB processing completion minus processing start |
| read-to-processed ms | Processing completion minus read completion; includes copy, queue, scheduling, and processing |
| read-to-display submission ms | CPU submission time minus read completion for the last unique submitted frame |

Display submission is recorded after ImGui renderer calls and before swap. It excludes swap wait, compositor/display scanout, and sensor exposure; it is not photon-to-screen latency. The displayed value stays at the last submitted sample while stopped; it is not continuously increasing frame age. Initial values await a first sample. FPS is the average admitted acquisition rate since first read, not requested camera FPS or an instantaneous stall detector.

Under the same status lock, tests verify:
```
captured = processed + processing_drops + shutdown_discards + processing_failures + queue_depth + processing_busy
processed = display_drops + display_acquired + display_pending
```
The busy/pending flags contribute zero or one. Hardware/transport losses remain UNKNOWN; application counters cannot infer them.

## Lifecycle and recovery

Only the owner thread calls start/stop/display-consumer methods. Status can be read concurrently. Start rejects active states, joins a previous terminal capture worker, clears queue/latest/counters, and opens a fresh run. The capture worker starts and owns a local processing thread, releases the source, and joins processing before publishing Stopped/Error. Cancellation and its condition-variable predicate change under the mutex to avoid lost wakeups.

Stop requests cancellation without joining on the UI. Queued work is discarded immediately and counted separately; an in-flight processor may finish and publish a final frame. Error handling preserves the first returned error, cancels the other worker, and performs the same cleanup before terminal Error. Failures from a read that returns after intentional stop are suppressed. No thread is detached. Startup, processing exceptions, empty reads, and invalid processed format are covered without hardware.

Recovery is explicit: reconnect/check the source, then press Start after Error. Reopening creates a new source and run ID. Device indices may change; automatic retry/hotplug discovery are not supported by this DirectShow wrapper. A returned read failure is not proof of a physical disconnect. Tests inject a labeled test disconnect and verify cleanup/restart. Actual webcam unplug/replug remains unverified.

OpenCV DirectShow open/read cannot be portably interrupted with a guaranteed deadline. A wedged driver may hold shutdown/recovery indefinitely. Similarly, processors must eventually return and a stuck filesystem may delay save completion. Synthetic pacing and queue waits are cancellable. Hardware limitations are not hidden by synthetic lifecycle passes.

## Graphics and reporting

All GLFW, ImGui and OpenGL calls stay on the main/context thread. RGB is packed on the processing worker; upload sets unpack alignment one and restores it. Texture storage changes only with dimensions, using subimage updates otherwise. Images fit available space at their original aspect ratio. Texture/ImGui cleanup precedes window/context destruction. Startup monitor DPI is applied; cross-monitor dynamic scaling remains deferred.

One async save retains an immutable frame and copied path; further saves are disabled while pending. Unique capture subdirectories contain original-resolution PNG plus source/fault labels, run/frame identity, read/enqueue/process monotonic timestamps, timestamp meaning, and save wall-clock time. Display timing is not included in a frame report because it belongs to a later UI event. All direct Frame fixtures should set timestamps when timing evidence is desired; default zero values mean unavailable. Failure removes only the bundle reserved by that call. Saves are not crash-atomic.
