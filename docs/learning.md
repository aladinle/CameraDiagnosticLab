# Learning journal

## Session 1 (~2 hours): capture and ownership

A camera pipeline includes sensor exposure/readout, optional ISP work, transport, driver buffering, backend acquisition, application processing, and display. This workbench initially observes decoded BGR frames at the application boundary. Successful loading or preview does not establish sensor integration, ISP tuning, transport integrity, or driver development.

Feature: deterministic synthetic video and a common capture interface. The synthetic index determines color bars, overlay, and moving rectangle; reopening resets it. It has application pacing at roughly 30 Hz and no physical exposure, gain, lens, or noise model. Tests compare repeated generated images, verify motion and source reopen, and inject open/empty-frame failures through test sources. These test doubles are not exposed as product fault-injection controls yet.

Exercise: change the rectangle speed, run core tests, then explain why the same frame index must still produce the same pixels. Questions: Which pipeline stages does synthetic input bypass? What would a successful webcam preview fail to prove?

## Session 2 (~2 hours): threads and buffers

Feature: capture worker, bounded latest-frame publication, and start/stop. `cv::Mat a = b` usually shares pixels; `b.clone()` copies them. A source may reuse its buffer every read, so the worker clones before publishing. Shared ownership keeps a frame alive while the UI or saver reads it. The mutex makes the pointer/state handoff safe; the immutable-pixel convention makes reads outside the lock safe. Capacity one bounds backlog and favors freshness. It is not lossless recording. Tests retain an old frame while a fake backend mutates its own storage, reject double starts, repeat 20 cycles, and destroy sessions during startup.

Exercise: temporarily remove the clone, run the reused-buffer test, and restore it. Questions: Why is `shared_ptr<const Frame>` insufficient to enforce deep Mat immutability? Why must driver cleanup happen before publishing Stopped? What tradeoff does replacing the latest frame make?

## Session 3 (~2 hours): graphics and evidence

Feature: RGB texture preview with aspect-preserving fit, PNG stills, source metadata. OpenCV uses BGR here; OpenGL upload expects RGB. Conversion runs on the worker. Packed rows and unpack alignment one prevent padding artifacts, especially at odd widths. The context belongs to the main thread. Texture storage persists between frames and is reallocated only on dimension changes. ImGui draws a rectangle at the image's aspect ratio. Saving reads original BGR rather than a screenshot, so PNG dimensions do not depend on window size. A single future keeps disk work off the UI and bounds save backlog. Tests cover odd-width strided conversion, channel order, PNG pixel/dimension roundtrip, metadata, non-overwrite, invalid directories, and empty images.

Exercise: compare a saved 640x480 PNG with a resized viewer window; confirm the saved dimensions stay constant. Questions: What causes red/blue swaps? Why can a 7-pixel RGB row break default four-byte unpack alignment? Why must texture deletion precede window destruction?

## Evidence-based debugging

A read-completion timestamp is not exposure time. Measured FPS is successful application reads per elapsed monotonic time; it does not establish camera timing or transport drops. Separate observation (an API failed), hypothesis (privacy, device busy, disconnected), and confirmed cause (reproduced with controlled evidence). The dependency investigation follows this format. A deterministic lifecycle pass cannot establish shutdown behavior for a wedged physical driver.

Optional next-session warm-up: explain the data path from source to saved PNG without reading the code, then locate each ownership transition. Milestone 2 was approved on 2026-12-08.


## Session 4 (~2 hours): decoupling acquisition and processing

Feature: a three-frame FIFO between capture and RGB processing, each with its own worker. Acquisition copies backend pixels before the next read. Processing owns a dequeued frame until RGB/timestamps are complete; then immutable publication feeds the UI. When full, evict the oldest waiting frame so memory stays bounded and processing catches up toward recent input. Never evict or overwrite in-flight storage. Stop clears waiting work and counts it separately; workers finish/release before terminal state.

Tests hold frame 0 inside processing, admit eight frames, and require the surviving sequence 0,5,6,7 with four overflow drops. A source handshake ensures this remains deterministic even when the operating system schedules workers late. Tests also stop with a full queue and check that both workers and the source finish before terminal state. Existing reuse-buffer tests still verify that an older frame's pixels do not change.

Exercise: predict the surviving IDs for a queue capacity of two, then temporarily change the capacity and adapt the expected test sequence; restore the production constant afterward. Questions: Why can capture advance while conversion is blocked? Why must overflow evict only waiting frames? What would an unbounded queue do during sustained processing overload?

## Session 5 (~2 hours): measuring the application boundary

Feature: run/frame IDs, queue depth/peak, application drop counters, and per-stage steady-clock timings. A timestamp after read is an application observation; the sensor exposure happened earlier by an unknown amount. A separate enqueue timestamp excludes cloning from queue residence. Display timing ends after CPU rendering calls, before swap. Mailbox replacements before acquisition count as display skips; a UI-acquired frame might still not be submitted if the window has no drawable space. Neither count measures physical transport losses.

Tests check exact counter conservation, timestamp order, unique display submission, and rejection of an old run's display acknowledgement. PNG metadata preserves frame identity and processing timestamps; it labels synthetic input and no injected faults.

Exercise: run the viewer, minimize it briefly, and restore it. Observe which application counter increases, then explain why this is expected. Questions: Can a gap in displayed frame IDs prove a camera dropped a frame? Why is read-to-display submission shorter than photon-to-screen latency? What information would be needed to attribute losses to transport?

## Session 6 (~2 hours): recovery and bounded evidence

Feature: returned read/processing errors cancel pending work and preserve a useful error, then permit manual restart with a fresh source and run ID. Automated tests use an injected disconnect and processor exceptions; product fault-injection controls are deferred. This verifies application recovery after API errors, not physical unplug/replug. DirectShow calls that never return remain a known cancellation limitation.

The executables set cv::setNumThreads(1) before creating workers. This controls OpenCV-internal parallel operations; our capture and processing workers still run concurrently. Resource experiments with the default Concurrency backend showed transient handle variation even after joins; serial OpenCV operations make the chosen ownership/lifecycle model easier to measure. This supports a runtime-pool hypothesis, without identifying every native handle.

The Windows soak test warms allocator/thread caches, cycles synthetic acquisition and processing, checks counter/queue invariants, and samples private memory/handles. It permits a 32 MiB warmed private-memory increase, at most two extra handles after every joined cycle. Active handle peaks are reported without a fixed threshold because runtime worker resources may vary during work. These tolerances handle runtime caching and transient worker handles; they are explicit checks, not guarantees. Source destructor/thread-affinity assertions and weak references add direct cleanup evidence beyond memory snapshots.

Exercise: run pipeline_tests.exe --soak-seconds 30 and compare baseline/peak/final resources. Questions: Why warm up before sampling? Why can private memory stay above baseline without proving a leak? Why does a clean synthetic shutdown fail to establish shutdown safety for a hung camera driver?
