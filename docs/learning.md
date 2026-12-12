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


## Session 7 (~2 hours): Image Quality Analyzer — known-image measurements

Feature: histogram, brightness, clipping and a documented sharpness indicator. Convert BGR8 to gray code values, count bins and fixed inclusive clipping thresholds, then compute mean/population standard deviation and variance of a four-neighbor Laplacian. ROI gray pixels are copied before filtering so boundaries use only ROI content. No heavy calculation runs on the UI.

The 0..255 ramp has one count in every histogram bin, mean 127.5, and population variance 65535/12. Both clipping indicators count six bins at the fixed thresholds, or 2.34375%. A 2x2 alternating black/white checker has Laplacian values +/-1020 under reflect101 boundaries, hence variance 1040400. Uniform images have zero Laplacian variance. Tests also cover one-pixel/strided ROIs, isolated borders, BGR red-to-gray conversion and invalid inputs.

Exercise: compare a flat gray synthetic scene at sigma 0 and sigma 16. Observe sharpness and spatial standard deviation without changing the scene's geometry. Questions: Why can adding noise increase a sharpness score? Why is a mean code value not physical luminance? Can grayscale clipping detect every saturated red channel?

## Session 8 (~2 hours): asynchronous ROI and before/after evidence

Feature: drag/numeric ROI selection, frozen reference, matching results and exported metrics. A separate analyzer worker accepts one pending request and replaces stale pending work. A shared immutable frame stays alive while analysis/export reads it. The result owns the exact frame, ROI and reference that produced its numbers. Preview waits for that result; it never pairs new pixels with old measurements. Cyan outlines computed ROI; orange selection is pending. Changing ROI on a stopped frame schedules new analysis without restarting capture.

Keep as before retains one immutable reference. Both metric sets are evaluated using the same requested ROI; numeric deltas require matching geometry. Matching geometry still cannot establish matching illumination or camera settings. Tests compare known gray levels 100 and 102 (mean delta +2), verify worker recovery from invalid ROI, retained pixels, and reference PNG/JSON output. Reports use a classic numeric locale, escaped strings, explicit source settings and unique capture bundles; failed bundle creation is cleaned up. Review caught and corrected an initial ROI/result overlay mismatch, possible first-preview ID regression, and unapplied synthetic metadata on webcam/moving-bars inputs.

Exercise: Stop a frame, select a bright ROI, Keep as before, then move the ROI and inspect both computed metric sets and exported ROI coordinates. Questions: Why must results own frame identity and ROI together? Why is an analysis-request replacement not necessarily a lost camera frame? Why does a before/after delta require experimental controls beyond matching dimensions?

## Session 9 (~2 hours): controlled temporal variation

Feature: seeded static synthetic noise and a 32-observed-frame experiment. Per-pixel Welford accumulation removes constant spatial scene texture from temporal variance. The result is sqrt(mean pixel sample variance), not the spatial standard deviation of one frame. Two ROI-sized float64 arrays bound accumulation memory regardless of sample count; no history of 32 full images is retained. Only unique increasing frame IDs count. ROI/run/resolution changes or withdrawn user confirmation cancel the experiment.

Static textured frames repeat unchanged and must yield temporal RMS zero even though spatial standard deviation is positive. Alternating levels 100 and 102 over 32 samples yield RMS sqrt(32/31). The controlled synthetic sequence at nominal sigma 8 yields approximately 8 DN; quantization/clipping and finite sampling matter. The noise-free sigma-0 source is an important control. Temporal change in a real webcam also includes motion, flicker, auto controls, compression and ISP processing. The checkbox records a user assertion; the application does not verify physical scene stability or isolate sensor noise.

Exercise: run Static gray + simulated noise at sigma 0, then 8, keeping the same ROI; collect/export 32 frames for each. Predict both temporal RMS and brightness before inspecting results. Questions: Why does repeating the same frame ID not provide another noise sample? What camera/scene variables must be fixed before interpreting temporal variation? What evidence would distinguish ISP temporal denoising from lower raw sensor noise?

Detailed formulas and limitations are in docs/metrics.md. At that session's delivery, Image Quality Analyzer awaited review and Camera Controls and Basic 3A was unapproved; both have since been accepted and published.


## Session 10 (~2 hours): camera controls as evidence, not assumptions

Feature: exposure/gain/WB-temperature/focus discovery, mode/range validation and capture-thread writes. An OpenCV numeric get result alone cannot reliably establish support. The Windows adapter queries documented DirectShow GetRange/Get and matches the unique DevicePath before/after open and before writes. It uses an auxiliary control filter, so accepted Set and matching Get are backend observations, not proof that OpenCV's active stream or optics changed. Unknown support or unavailable controls stay disabled with a reason. Ambiguous current mode blocks automatic experiments, while known manual capability can still allow manual Apply. COM apartment/interfaces belong to the capture thread and are released with RAII.

Requested value, setter acceptance, reported value/mode, and physical verification are separate fields. The fake backend test deliberately accepts -6 and reports -5.75; the app must preserve both and leave physical verification false. A source/command queue gate verifies eight pending commands, rejection of the ninth, and discarding queued writes on Stop. A 131-write test retains exactly 120 history entries and counts 11 evictions. Worker-affinity tests check open/read/set/destruction on the same capture thread.

Exercise: inspect the synthetic Exposure row and identify each evidence field; compare its simulated log2 scale with documented DirectShow log2(seconds). Questions: Why can setter success fail to establish a camera image change? Why are arbitrary gain units not automatically dB? What would you record to verify an exposure change physically?

## Session 11 (~2 hours): bounded exposure feedback

Feature: a brightness-target feedback experiment that requests manual exposure rather than modifying captured brightness. RGB processing computes raw-image feedback away from the UI. The capture worker ignores stale control revisions/values and duplicate feedback frames. After two observed settling frames, the correction is log2(target/observed), limited to one exposure unit and quantized to discovered range/step. Tolerance, 24-update limit and a 10-second observation limit prevent an endless feedback loop. These checks cannot interrupt a blocked camera driver.

The simple synthetic multiplier is not shutter integration or shot noise, but provides a deterministic control experiment. Tests start at -7 with brightness 16 and target 128; three updates reach -4. The live synthetic source test reaches target and retains terminal feedback/frame identity, including the converged observation that does not issue another write. Last manual exposure/mode is deliberately retained; it is not automatically restored to backend auto.

Exercise: use the static synthetic chart, lower simulated exposure, choose target 128 and start AE; inspect requested exposure and observed brightness histories. Questions: Why use logarithms for a log2 exposure actuator? What happens when the step grid cannot reach the tolerance? Why is decoded-mean convergence weaker evidence than a verified physical exposure response?

## Session 12 (~2 hours): white balance stages

Feature: physical/backend WB-temperature requests remain separate from software gray-world WB. Software WB derives gains from ROI channel means, applies bounded channel scaling to a new image, and publishes corrected image/RGB/metrics together after success. It leaves raw captured pixels unchanged and does not feed AE/focus/raw temporal noise. Known BGR [50,100,150] becomes [100,100,100] under gains [2,1,2/3]; black stays black and original pixels are tested unchanged.

Gray-world assumes average neutrality. A colored scene can produce a wrong correction; missing or clipped channel information cannot be recovered. This is post-capture image processing, not ISP tuning or a camera control. The raw and corrected panels use their own matching ROI metrics, independent of mouse-selection enablement.

Exercise: enable Software WB, choose a neutral ROI and a colored ROI, then compare gains, clipping and corrected images. Questions: Which operation sends a request to the camera backend? Why can software WB change brightness/clipping? Why should a controlled raw temporal-noise measurement not silently switch to auto-corrected images?

## Session 13 (~2 hours): focus scoring and controlled state

Feature: bounded lens-position sweep with up to nine discovered positions, two observed settling frames and three scores per position. The score is the existing scene/noise-dependent Laplacian variance. The sweep records position/readback/score/timing, then requests initial position/mode back. Restore acceptance and matching readback are separate from actual lens-motion verification. Cancel, timeout, Stop and command replacement also attempt restoration; rejection is surfaced.

A static fine-detail synthetic chart and blur model have a known best model position 5. Tests recover that score peak, verify restore on completion/cancel/Stop, and retain an injected restore rejection. This verifies software control flow and scoring, not physical autofocus or optical distance calibration.

Control changes within a run also invalidate an active temporal-noise experiment. Tests change revision or reported mode and require cancellation while retaining the measurement-start control snapshot. Completed noise results keep their own original control provenance, rather than being relabeled with later settings. Reports distinguish frame controls, reference controls and later session/experiment state.

Exercise: run the simulated focus sweep, inspect all nine position scores, and compare restore setter acceptance with restore readback match. Questions: Why can a high noise level increase a focus score? Why are two application frames not proof a real lens settled? Why must measurement settings be stored with the measurement rather than read from the current UI later?

Camera Controls and Basic 3A was accepted and published; Automated Diagnostics was authorized on 2026-12-09.


## Session 14 (~2 hours): headless interface and process ownership

Feature: the C++ camera_diagnostics executable reuses CaptureSession without creating a window/context. Python supplies typed JSON configuration, argument-array subprocess launch and a unique evidence directory. The capture worker owns its source; the diagnostic owner observes immutable processed frames. Python owns the native child process, not its camera driver. No pip package or new C++ dependency is required.

Verification: end-to-end tests run the actual executable, parse strict JSON, inspect PNG dimensions/timestamps, exercise Unicode paths and reject invalid/unknown options before camera access. A deliberately delayed native read triggers the process watchdog; subprocess.run kills/reaps the child. The saved command/config and active incomplete checkpoint survive.

Exercise: run configs/diagnostics-healthy.json, locate supervisor.json and report.json, and match the invoked arguments to the exported effective settings. Questions: Why use an argument array instead of a shell command string? Which process/thread owns camera cleanup? Why does killing a process fail to prove a hung camera driver recovered?

## Session 15 (~2 hours): observations versus camera losses

Feature: missing/delayed checks use observed processed frames and application read-completion timestamps. Startup timeout detects no first frame; gap timeout detects no new observed frame. Consecutive observed capture timestamps can also expose a delay. The latest mailbox and bounded queue may skip IDs, so an ID gap cannot prove USB/sensor loss. Checkpoint PNG I/O and scheduler load can themselves delay observation.

Verification: delayed synthetic reads trigger gap/missing findings; a delayed first read triggers startup missing; empty/open/read errors retain structured evidence and stop/join counters. Deterministic attempted-read indices describe fault injection; OS scheduling still changes wall-clock timing.

Exercise: create a config with delay_every=3, delay_ms=220, gap_ms=100 and duration_ms=1000. Find the fault schedule, missing/delayed findings, capture timestamps and skipped IDs. Questions: Is an application frame ID a sensor sequence counter? Can a slow observer create a large observed gap even if capture continues? Which evidence would distinguish transport loss from processing/consumer overload?

## Session 16 (~2 hours): frozen suspicion and experimental controls

Feature: near-identical full BGR images increase a similarity streak using mean absolute channel difference. A static scene is allowed to repeat. Only caller acknowledgment expect_motion enables frozen_suspected; even then the finding is a suspicion, not a physical root cause. Noise/compression can hide freezing; slow motion or excessive epsilon can cause false positives.

Verification: static noiseless gray produces matching images without a frozen failure. The freeze_at=0 injection with expected motion produces identical first/last PNGs and a frozen suspicion. The report identifies simulation and thresholds rather than calling this a real camera fault.

Exercise: run the same frozen synthetic config once with expect_motion=false and once true. Compare near_identical_pairs with frozen_suspected. Questions: Why can't pixels alone distinguish a still scene from a stuck image? How can image noise change the detector outcome? What additional source metadata would strengthen a frozen-camera diagnosis?

## Session 17 (~2 hours): recovery, soak and failure evidence

Feature: configurable start/stop cycles and bounded-duration observation form a soak. After a failed run, recover restarts the same CaptureSession with synthetic injection disabled. The original failure remains in the aggregate result. Final reports cache metadata and release all frame references, including terminal.latest; active checkpoints preserve selected frames before potentially blocked join. At most 16 summary events and three selected frame references are retained per active run.

Verification: open/read/empty failures each recover to a clean frame-producing run, while aggregate exit remains 1. A six-cycle 30-second synthetic soak exercises source/worker lifetimes. Existing pipeline CTest separately samples Windows memory/handles; finite resource evidence does not prove indefinite hardware stability. A watchdog test confirms an incomplete active-frame PNG/timestamp survives process termination.

Exercise: run configs/diagnostics-recovery.json and explain why a passed recovery still gives exit 1; then run the soak with timeout 45. Questions: What is restored by a fresh synthetic source versus a physical camera reset? Why must complete and passed be checked separately for partial reports? Which references must be released so completed cycles do not retain image buffers?

Automated Diagnostics was accepted and published on 2026-12-10. Tuning and Reporting was later approved on 2026-12-10.


## Session 18 (~2 hours): transactional evidence history

Feature: GUI/native diagnostic exports cross into a Python-standard-library SQLite history. The database stores source/device identity, run/configuration, metrics and original selected PNG/report/log bytes. Foreign keys and one import transaction keep those records together. Deduplication prevents reinterpreting identical bytes under a new controlled context. Export uses byte copies, so moving the original folder does not invalidate archived evidence.

Verification: tests import/reopen/deduplicate, remove the original fixture, then recover identical PNG bytes from ZIP. A SQLite trigger injects a write failure; source/run/metric/artifact/finding tables all remain empty after rollback. Hash mismatch on modified stored evidence fails export and removes its uniquely reserved output.

Exercise: import a synthetic GUI export, list its ID, move a copy of the original bundle elsewhere, and export the archived run. Questions: Why must source/metrics/artifacts commit together? Does a SHA-256 hash prove the camera measurement is true? Why is a stored byte copy more durable than an absolute source path?

## Session 19 (~2 hours): repeatable comparison and explicit policy

Feature: controlled context identifies the scene/lighting/fixture; geometry/ROI/source/definitions/protocol gates prevent unsuitable baselines. Parameter changes distinguish tuning requests/readback from frame IDs and timestamps. A lower/higher/target rule evaluates only its named measurement with an absolute degradation tolerance. Default measurement output gives no quality verdict.

Verification: target error increasing by 20 DN regresses with tolerance 5 and passes at boundary 20. Missing policy metrics, ROI/context/acknowledgment mismatches and unknown webcam identity are blocked. Different frame IDs/timestamps with identical tuning values do not count as parameter changes. Sharpness is left unevaluated unless explicitly configured.

Exercise: compare two controlled static-chart exports using tuning-policy-image.json, then repeat without a policy. Questions: Why is greater Laplacian variance not always improvement? What does a target-direction tolerance measure? Why is a shared context label an acknowledgment rather than proof of stable illumination?

## Session 20 (~2 hours): evidence stages and incomplete results

Feature: temporal RMS retains measurement-start controls instead of current-frame values; source/run/ROI/sample provenance gates temporal-only rows. Native diagnostics may hold several cycles, so every selected webcam identity is checked. Abnormal supervisor exits or incomplete checkpoints remain evidence but cannot establish a baseline. Synthetic open failure still has a known nominal model and can produce a diagnostic regression against the healthy model.

Verification: tests use equal current controls with different measurement-start exposures and require the original exposure change to appear. Different temporal source or stale run makes the temporal row incomparable without suppressing valid raw comparisons. Mixed webcam identities, the exact native Unknown; controls disabled sentinel and abnormal supervisor exit are rejected for baseline/evaluation. Actual native read/open failures and watchdog output are imported with their original labels/checkpoints.

Exercise: inspect frame_controls and controls_at_measurement_start in an exported noise report; identify which supplies each comparison row. Questions: Can a completed noise result be relabeled using the current UI setting? Why can the same numeric webcam index refer to different devices after restart? Why is an incomplete report with a partial passed field unsuitable as a baseline?

## Session 21 (~2 hours): investigation reporting

Feature: offline HTML/JSON and ZIP share the saved comparison, explicit policy, parameter changes and original artifacts. A manifest hashes every other archive entry. Findings separate observations, hypotheses and user-recorded confirmations. A confirmation requires a retained artifact plus verification text; the report does not imply independent software verification or vendor collaboration.

Verification: tests check escaped hostile labels, PNG retention, all ZIP hashes, CRCs, consistent export and failure cleanup. Two actual desktop-generated static-chart bundles were archived and compared; four raw/corrected PNGs are embedded. The tool browser blocked file://, so structural HTML/embedded-image checks were performed without claiming visual layout verification.

Exercise: add one observation and one hypothesis to a run, export the package and find the two levels in JSON/HTML. Questions: What extra evidence would turn that hypothesis into a justified cause? Which files let another engineer reproduce the settings? Why should report hashes not be presented as proof of physical camera behavior?

Tuning and Reporting was accepted/published; Linux and Embedded Backend was authorized on 2026-12-10.


## Session 22 (~2 hours): selecting an actual Linux camera API

Feature: inspect the available platform before choosing a backend. This machine has Ubuntu 24.04.4 WSL2, GCC/CMake/Linux UAPI headers and no /dev/video nodes. CAP_V4L2 is selected explicitly for video-node-centric single-planar streaming devices. The opened node's device_caps overrides aggregate physical capabilities. Metadata/output/multi-planar-only/MC-centric devices are not represented as supported; CSI pipelines can need topology/libcamera/sub-device work.

Verification: native Linux headless build and CTest run against installed OpenCV 4.6 components; simulated capability tests exercise DEVICE_CAPS override and unsupported node types. Actual /dev/null QUERYCAP and missing-node failures produce explicit errors without needing camera hardware. No Windows camera privacy, forwarding, kernel module or device-permission changes were made.

Exercise: run v4l2_probe --device /dev/null and identify why a character device is not necessarily a video capture node. Questions: Why is a /dev/video name alone insufficient? Why can aggregate capabilities differ from device_caps? Why does USB video capture not count as sensor-driver development?

## Session 23 (~2 hours): units, mode and ioctl evidence

Feature: the C utility and C++ adapter share typed Linux UAPI helpers. QUERYCTRL/G_CTRL discover range/flags/readback, QUERYMENU checks legal menu entries, and S_CTRL writes only validated values. Exposure absolute is linear 100-microsecond units, so the existing log2 feedback experiment is disabled for it. Gain/focus remain driver-defined, not dB/distance calibration.

Mode/value writes are sequential. A successful mode switch followed by value rejection leaves a partial state that must be reported. Acceptance and actual readback may differ. Absence of a standard auto controller permits direct active-value writes but leaves reported mode unknown; it is not a manual-mode observation. Driver calls can block even with nonblocking-open flags; retrying EINTR has a finite attempt count rather than providing a cancellation guarantee.

Verification: explicitly simulated ioctl callbacks test flags, menu holes, int32 range arithmetic, near-integer rounding, mode-first writes, readback mismatch and partial failure. The mode-write errno is saved before readback can overwrite it. Production ownership/identity checks remain outside the pure test seam.

Exercise: convert exposure_absolute=100 to milliseconds, then explain why it cannot be passed to the old log2 AE loop unchanged. Questions: What is the difference between a setter returning success and a lens moving? Why can readback overwrite errno from the write you wanted to report? Why must missing mode evidence stay unknown even when direct value writes are allowed?

## Session 24 (~2 hours): cross-platform diagnostic evidence

Feature: selected backend and optional device path travel with diagnostic/source metadata. The Python supervisor can run the C probe's read-only form before capture and retain both outputs. Probe status and native outcome are separate, with one shared process budget. SQLite import finds contained reports/probe artifacts rather than following old absolute paths from another OS.

Verification: the actual WSL /dev/video0 ENOENT session was imported into Windows SQLite and exported with all six selected artifacts, including probe JSON/stderr. This is evidence the node was unavailable, not proof Windows lacks a camera or that a sensor/USB driver failed. Unknown identities stay ineligible for controlled baselines. Synthetic open failures remain comparable to the known nominal model.

Exercise: open the no-device session's v4l2-probe.json, supervisor.json and native report; match the selected path/backend/error without inventing a root cause. Questions: Why does missing /dev/video0 not prove a Windows webcam is missing? What distinguishes node-scoped identity from a permanent device serial? How can a native diagnostic result and preflight result differ without either proving physical response?

## Session 25 (~2 hours): deployment and honest verification

Feature: native C/C++ targets build on Linux with the same capture/processing ownership and immutable frames. Four distro OpenCV component libraries avoid the full GUI meta-package. The verified Linux deployment is headless; a Linux GUI needs the project's modern ImGui/GLFW/OpenGL dependencies and was not built/run here. ARM/CSI hardware needs separate evidence.

Builds on the Windows-mounted filesystem emitted clock-skew warnings. A user-cache directory on Linux's native filesystem built cleanly; an observed /tmp build did not persist between WSL invocations. No system clock was changed or filesystem root cause asserted. Windows keeps its pinned vcpkg dependencies; Ubuntu codec/transitive runtime packages differ and are documented.

Verification: Linux and Windows suites plus a Windows GUI smoke pass. A six-cycle synthetic Linux soak checks bounded queues/lifecycle/accounting; Linux memory/fd resource sampling is explicitly unavailable. Only the Windows resource test samples private bytes/handles. Neither establishes indefinite physical stability.

Exercise: compare Linux and Windows pipeline_soak logs and identify which resource statements have measurements. Questions: Why are unsupported zero counters not evidence of no memory growth? What additional evidence is needed before claiming ARM-board deployment works? What hardware/driver documentation and approved plan are needed before Milestone 8 sensor changes?

Linux and Embedded Backend was accepted and published on 2026-12-10. Sensor Driver Learning Extension (Milestone 8) is not approved and needs suitable hardware plus a separate plan before driver behavior changes.

## Session 26: real webcam evidence and COM model ownership

The real webcam revealed an integration failure synthetic sources did not exercise: capture initialized COM as STA, while auxiliary discovery tried MTA. RPC_E_CHANGED_MODE means the current apartment differs, not that COM is unavailable. The guard acquires a reference in the existing model, balances successful S_OK/S_FALSE calls, and releases interfaces before apartment teardown. Dedicated cold/MTA/STA tests protect ownership.

On this webcam GetRange advertises manual exposure, Set accepts it, but Get remains -4/auto=true. Do not treat an accepted request as manual mode, calibrated shutter movement or image improvement. The harness restores the original auto request, skips controlled noise and AE, and retains all observations. Software white balance operates on a derived decoded image; raw PNG/reference immutability is checked separately. Real USB unplug/replug establishes returned-error cleanup and fresh reopen on this device only. A diagnostic exit 1 is expected when deliberately removing the camera; it does not mean the disconnect detector failed.

Exercise: compare requested/accepted/reported/mode fields in the darker export and explain why brightness delta 0.117 DN cannot establish exposure response. Explain why stable user illumination does not guarantee fixed internal auto/ISP settings, why WSL without /dev/video* cannot validate V4L2 hardware, and why a 30-second soak does not prove indefinite stability.

## Session 27: camera names, indices and identity

MC1 adds metadata-only DirectShow discovery and a bounded identity-based selection model. Two identical friendly names can represent different devices. An index is only the current enumeration position, so a refresh must resolve the selected identity again. Missing/duplicate identities and duplicate indices cannot authorize a selection. Unknown metadata is an explicit unavailable state, not a fallback to index zero. Deterministic catalogs test two matching names, reorder, disappearance, duplicates and interrupted enumeration without claiming hardware behavior.

The GUI prepares a two-camera selection but opens one preview until MC2. One async metadata task preserves UI responsiveness; lazy startup avoids making Synthetic depend on camera enumeration. Existing backend calls can still block, including discovery during close. Independent review caught that dependency before delivery. Explicit UTF-16 length/validation prevents embedded NUL from silently shortening an opaque identity. Capture mapping observations before/after open reduce stale-index errors but cannot establish atomic binding or physical continuity through an ABA hotplug race.

Exercise: select synthetic identities A/B with the same name, swap indices 0/1, then remove B. Which selection remains? Why must both rows be disabled if A's identity appears twice? Why must the selected identity in export remain separate from a control filter's unknown identity? What further real-hardware evidence is required before claiming simultaneous capture or safe two-camera controls?

## Session 28: independent workers and shared backend state

MC2 composes two existing CaptureSessions instead of duplicating capture logic. Stop All requests every worker before joining any; a slow first source must not prevent the second from receiving cancellation. Fixed slot addresses preserve owner references. Prepared source identities cannot change while either stream is active. Synthetic gated/faulted sources verify peer progress, returned-error isolation, independent stop/restart, ownership/queue bounds and 15 two-slot lifecycle cycles.

Independent workers do not imply the library backend has no shared state. Review of pinned OpenCV DSHOW found a global videoInput singleton: setup writes fields read during retrieval, and enumeration writes static device names. Exclusive lifecycle/shared-read locking plus per-index reservations removes the identified Workbench races. A blocking driver call can still delay another camera's lifecycle. Synthetic tests cannot establish USB bandwidth or two-camera driver reliability.

Each session can produce run_id=1/frame_id=1, so those numbers alone cannot route a shared detail analyzer. MC2 uses a separate UI context generation, clears transient detail state and suppresses late results. Noise accumulation resets with context; it is not allowed to reuse another slot's completed measurement. Controls stay routed to the inspected CaptureSession, while persistent per-camera tools wait for MC4.

Exercise: explain why a Start All return count is not proof two streams are healthy; why a simulated queue skip is not USB transport loss; and why a webcam plus a synthetic peer is useful integration evidence but cannot qualify two physical cameras.

## Session 29: multi-camera display accounting

MC3 adds two bounded preview textures on the context thread; capture/processing remain in MC2 workers. A display mailbox is consumed once per visible slot, and actual image drawing is recorded against that slot, independently of the focused analyzer. Queue evictions, consumer replacements and CPU submissions describe application behavior, not camera/USB losses or exposure synchronization.

A stopped card retains its last immutable image. After restart or source reconfiguration, generation/run checks prevent an old texture from being attributed to a new source; mode transitions wait for a fresh grid acquisition. The focused Details panel retains its context fence. A missing timing sample is unavailable, not measured zero.

The first single-column smoke incorrectly required a card outside the viewport to have display submissions and timed out. The corrected test scrolls to each card; it tests visible rendering rather than weakening accounting. Separate smokes cover two synthetic sources, explicitly injected synthetic read failure/recovery and one physical webcam plus a synthetic peer. Only the latter accesses hardware, and it still does not prove two-camera USB/driver reliability.

Exercise: explain why an offscreen card can keep capturing while showing consumer skips; why another camera's frame must never increment the focused session's submission counter; and what additional evidence is required for exposure-synchronized or two-physical-camera claims.

## Session 30: camera-bound analysis and command routing

MC4 gives each prepared camera one bounded analyzer and its own ROI/reference/WB/noise settings. Inspect changes visibility, not analysis ownership. Separate ControlPanels keep unsent values/AE targets, while dispatch validates the target capture session and current owned run/frame. A reference from the peer is rejected rather than silently adopted. Native UI practice with two simulated sources retained a -5 draft for camera1 while camera2 stayed -4; applying it changed only camera1's backend readback.

A run/frame pair is not enough to identify an image: two capture objects can both have run1/frame1. CaptureSession now mints an immutable process-local session ID and publishes it with frames/status. Workspaces and display accounting reject peer IDs even with identical source configs. The ID is not a serial, persistent camera identity or baseline key. Existing selected/control identity remains separate.

Restarting the same source clears old noise/acknowledgment and filters old results but retains deliberate ROI/WB/reference state. Reassignment may reset it; it is not permanent settings storage. Two-synthetic and one-real-plus-synthetic GUI checks retain independent references and ROI/WB settings; the real-camera path does not write controls or claim controlled noise when manual mode is unconfirmed. All evidence stays local.

Exercise: explain why a matching source configuration still cannot authorize a peer frame; why reference preservation across a restart does not prove held exposure/illumination; and why one export future retaining an immutable result is safer than reading the currently inspected camera when the save finishes.
