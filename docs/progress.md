# Progress — 2026-12-10

## Current state

The user accepted Camera Controls and Basic 3A merge and authorized Automated Diagnostics (Milestone 5). Milestone 4 was committed as 968ff9172aea8971e6bddf1e7ca1f370e7379bbe, fast-forward merged to main, pushed and verified against GitHub remote main at https://github.com/aladinle/CameraDiagnosticLab.git. Git's default TLS backend could not resolve the local CA; the command-scoped Windows schannel certificate backend succeeded without disabling TLS verification.

The user passed review and requested merging all completed milestones on 2026-12-10. Milestone 5 was committed as 753816bbdd705f972fc7f0519a7878fadcd0976c, fast-forward merged into main, pushed and verified against GitHub remote main. Milestones 1–5 are accepted and published. The diagnostics development branch is retained; the publication checkout is main. Tuning and Reporting (Milestone 6) remains unapproved and was not started.

## Automated Diagnostics delivered

- Separate C++ headless executable reusing CaptureSession and its worker/immutable-frame/bounded-queue lifecycle; no UI or graphics-context dependency.
- Typed Python standard-library JSON/config interface and subprocess watchdog, unique sessions, reproducible command/settings, stdout/stderr logs, exit statuses and structured reports.
- Configurable observation/cycle/startup/gap/frozen thresholds and finite duration limits. Missing/delayed processed-frame observations and capture exceptions; skipped application IDs are not claimed as transport loss.
- Static-scene-aware frozen suspicion gated by caller expectation of motion. Synthetic-only deterministic open/read/empty/delay/freeze injection with explicit per-run labels.
- Repeated start/stop, optional clean restart after failure, configurable soak. A successful recovery does not erase the original failure.
- Source/threshold/fault settings, wall/monotonic timestamps, bounded summary events, joined pipeline accounting and selected PNGs. Active incomplete checkpoints retain first/finding/pre-join evidence for watchdog failures; completed cycles release all frame ownership after persistence.
- README, diagnostics guide, architecture, roadmap, learning sessions 14–17, dependency notices and investigation updated. No new package; Python 3.8+ is an external automation/test runtime (verified 3.11.4).

## Verification actually performed

- Pre-publication recheck on 2026-12-10: CTest 6/6 passed in 18.72s; source/docs/scripts/config UTF-8 and whitespace checks passed. The following build, GUI and soak evidence was recorded at Milestone 5 delivery on 2026-12-09; those checks were not repeated for this publication-only update.

- Final Release build/CMake regeneration succeeded with existing VS 2026/vcpkg environment. MSBuild again required outside-sandbox Windows SDK registry access; no application admin requirement.
- Final full CTest: 6/6 passed in 18.19s: core 2.15s, pipeline 1.21s, pipeline_soak 5.52s, analysis 0.55s, controls 3.02s, diagnostics 5.74s.
- End-to-end diagnostic tests execute the native program: three lifecycle cycles, static/frozen distinction, deterministic frozen PNG equality, open/read/empty failures and clean recovery, delayed/startup missing observations, strict JSON/PNG/timestamps/accounting, bad input, Unicode path, launch failure and subprocess timeout with surviving incomplete image/timestamp evidence.
- Final controls GUI smoke passed: simulated AE, nine-position focus/readback restore, software WB, JSON/PNG and clean shutdown. No full manual GUI pass or hardware test was performed for Milestone 5; the UI code is unchanged.
- Final 30-second six-cycle synthetic soak passed (30.219s supervisor elapsed): 150 observed and 151 captured frames/cycle (900/906 total), queue peak one, maximum observed read-completion gap 50.7453 ms, stop/join samples 0.1593..0.3907 ms. Artifact: captures/diagnostics/session-t82r60xr/supervisor.json. The separate existing five-second pipeline resource test also passed. No physical camera/resource-stability claim follows.
- Independent review identified terminal.latest retaining completed-cycle pixels; fixed by releasing it after report persistence. Follow-up also prompted active checkpoint evidence before potentially blocked stop/join. Follow-up confirmed the fixes, accurate unjoined checkpoint fields/counts and documentation; no remaining actionable issue was reported. Review was static, while build/test/soak execution was performed by the primary agent. Persistent failure/recovery evidence: captures/diagnostics/session-f7b_t9e9; watchdog evidence: captures/diagnostics/session-k6hgpo3_ (two observed frames and first PNG/timestamp retained).

## Remaining limits

- Physical webcam/transport/lens behavior and disconnect/driver recovery remain unverified. Native observation deadlines cannot interrupt a blocked backend; Python timeout kills/reaps the native child, not a hardware-driver reset.
- Process creation/OS termination/filesystem blocking are not universally bounded. Checkpoint/final files are not crash-atomic; termination may leave partial evidence. Before first frame, no image exists to retain.
- Missing/delayed/frozen findings describe processed-frame observations, application scheduling and caller motion expectation. They do not prove physical loss or root cause. Noise/compression/static scenes can affect detection.
- Synthetic attempted-read schedules and settings are reproducible; exact OS wall-clock timings are not deterministic. Recovery disables injection and recreates the source; it is not unplug/replug.
- Existing M1–M4 metric, auxiliary-filter/control, timestamp, queue/drop and save limitations remain. Logs are file-backed; arbitrary backend log volume is not capped.
- No Milestone 6 database/HTML/tuning comparisons, multi-camera, Linux backend or sensor-driver work was added.

## Exact next task

Wait for explicit authorization before implementing Tuning and Reporting (Milestone 6). Milestones 1–5 have been accepted and published; use a development branch for any requested fixes. No further milestone work is scheduled or started.

Investigation: docs/investigations/005-automated-diagnostics.md. Final source/docs whitespace, UTF-8 and strict evidence checks are recorded there.

## Historical controls evidence

The following records Milestone 4 delivery; current state above takes precedence. Milestone 4 has since been accepted and published.

### Milestone 4 delivery record (historical)

- Capture-worker-owned control discovery and requests for exposure, gain, white balance and focus. Separate support/range/step/units/mode, requested value, setter acceptance, backend readback and physical-verification evidence.
- Windows DirectShow auxiliary control filter with DevicePath identity checks and RAII COM lifetime. Unsupported or ambiguous discovery is surfaced. This is a separate filter from OpenCV's stream, so readback cannot establish physical stream response.
- Eight-entry pending-command queue, 120-entry history with eviction count, immutable per-frame control snapshots and explicit later session snapshots.
- Clearly simulated manual actuator model and static focus chart; bounded manual exposure feedback, history/convergence plots, and up-to-nine-position focus scoring with initial-setting restore attempts.
- Independent software gray-world WB: ROI-derived bounded gains, new corrected image/RGB/metrics, raw image preserved, raw/corrected comparison and PNG/JSON export. No ISP-tuning claim.
- Temporal-noise collection cancels on control revision/readback/mode changes and retains the original measurement control evidence. Reports separately identify frame, reference, measurement-start and later session control state.
- Roadmap, architecture, metrics, controls guide, learning sessions 10–13, investigation and dependency notices updated. No new package dependency; Windows SDK DirectShow libraries added.

### Milestone 4 verification (historical)

- CMake regeneration and final Release build succeeded with existing VS 2026/OpenCV/vcpkg configuration. MSBuild required execution outside the sandbox for Windows SDK registry access; the application does not require administrator privileges.
- Final CTest: 5/5 passed: core 2.05s, pipeline 1.23s, pipeline_soak 5.52s, analysis 0.61s, controls 2.91s (individual durations from LastTest.log).
- Controls real-window smoke passed: simulated AE convergence, nine-position focus sweep/readback restore, software WB, JSON/PNG export and clean shutdown. Legacy analyzer smoke passed: 65 renders, 32 distinct frames, ROI/reference/32-sample temporal collection/export and clean shutdown.
- Strict JSON and PNG checks on final smoke bundles verified finite numbers, simulated/physical-verification labels, AE terminal feedback/error, focus nine positions/best model position 5/restore evidence, focus AE-only fields null, restored frame/session revision agreement, software-WB artifact/stage, and analyzer histogram/reference/32-sample evidence.
- Deterministic tests cover validation/units, raw-preserving WB, AE convergence and terminal observation, focus scoring/cancel/timeout/restore failures, worker affinity, eight-command bound/Stop discard, 120-entry history and control-sensitive temporal cancellation.
- Interactive native GUI inspection on an earlier equivalent build confirmed synthetic live preview, control evidence, Apply of the existing exposure value, and raw/corrected software-WB display; close returned exit 0. Clipboard-based numeric entry was blocked by the automation environment and was not verified. Subsequent ROI-metric, atomic publication and caption corrections were built, statically reviewed and smoke-tested; a complete final manual interaction pass is not claimed.
- Independent review and follow-up found no remaining actionable correctness issue after fixing terminal AE feedback retention, control-sensitive noise cancellation/provenance, raw/corrected ROI metric selection, transactional WB result publication and reporting details. Final documentation wording was corrected to distinguish discovery failure from later write rejection, and RGB/feedback timing from analyzer timing.
- Investigation: docs/investigations/004-camera-controls-basic-3a.md.

### Milestone 4 limitations at delivery (historical)

- No physical webcam stream/control/lens behavior was verified. Auxiliary DirectShow setter acceptance and readback do not prove an effect on OpenCV's active stream; physical verification remains false.
- AE is a decoded-image manual-exposure experiment; focus is scene-dependent scoring. Two observed settling frames do not prove sensor/lens settling. Synthetic models are explicitly labeled and do not model sensor physics.
- AE retains the final manual setting/mode. Focus attempts initial setting/mode restoration, with acceptance and matching readback reported separately; a failed restore is surfaced.
- Driver open/read/control calls may block; observation timeouts cannot cancel a hung driver. Filesystem operations can also delay shutdown. No indefinite or hardware stability claim.
- Existing metric calibration, capture/drop/timestamp, save atomicity and backend limitations remain. Software WB is post-capture processing, not ISP tuning.
- No Automated Diagnostics product CLI, SQLite/history database, multi-camera capture, Linux backend or sensor-driver work was added.


## Historical analyzer evidence

The following records Milestone 3 delivery; current state above takes precedence.

### Milestone 3 delivery record (historical)

- Pure tested BGR8/ROI functions: 256-bin gray histogram, mean/min/max/population spatial standard deviation, inclusive <=5/>=250 clipping indicators, ksize=1 Laplacian variance with ROI-isolated reflect101 border.
- Separate analyzer worker, at most one pending request, immutable current/reference/result ownership, analysis errors independent of capture, and stopped-frame ROI recalculation.
- Numeric/drag ROI selection, cyan computed versus orange pending ROI, frozen before-reference, aspect-correct before/after display, matching-geometry mean/sharpness deltas.
- Static gray plus deterministic seeded Gaussian noise (sigma 0..32 DN), explicitly synthetic, without dynamic in-image overlay.
- Controlled 32-unique-observed-frame temporal variation via per-pixel Welford sample variance; bounded accumulator memory, user acknowledgment, cancellation on geometry/run changes, and clear limitations.
- Async export of current/reference original PNGs, capture metadata and analysis.json with all histogram bins, metrics, ROI, identity/settings, comparison geometry/deltas, temporal sample span/errors, acknowledgment and definitions. Webcam synthetic settings and unused moving-bars noise settings are null.
- Updated README, architecture, roadmap, metrics definitions, learning journal, investigation evidence and dependency notices. No new dependency; same pinned versions/licenses.

### Milestone 3 verification (historical)

- Release build succeeded with the existing VS 2026/OpenCV/vcpkg configuration. MSBuild needed execution outside the sandbox for Windows SDK registry reads, as before.
- Final full CTest: 4/4 passed in 9.58s: core 2.22s, pipeline 1.26s, pipeline_soak 5.49s, analysis 0.60s. A subsequent small UI reference-pointer release change was built and GUI-smoke tested; test/core binaries did not change.
- Final real-window analyzer smoke: 63 renders, 32 distinct frames; ROI/reference/32-sample temporal measurement/PNG/JSON and clean shutdown, exit 0.
- Strict Python JSON validation passed for final smoke export: ROI [32,32,128,128], histogram total 16384, complete 32 samples, temporal RMS 8.00187135544 DN versus simulated sigma 8. PNG dimensions/current-reference artifact existence were also checked on the equivalent preceding product build.
- Interactive computer-use checks: live histogram/metrics, Stop, drag ROI on stopped frame 219 to [94,121,119,119], recalculation, Keep as before, Before/after tab, export, and clean close. Parsed artifact confirms 14161 ROI pixels and both identities/deltas. No webcam capture was attempted.
- Independent review checked formulas, thread safety, bounds, ownership, error/report handling, tests, and documentation. Fixed ROI overlay/result mismatch, initial preview regression, unused synthetic settings, NaN-test false positive, and cached reference ownership; architecture diagram corrected. Reviewer found no additional metrics/report issue after follow-up.
- Investigation: docs/investigations/003-image-quality-analyzer.md. Final whitespace/encoding checks cover tracked and newly created source/docs, with original third-party license texts preserved.

### Milestone 3 limitations at delivery (historical)

- Physical webcam success, controls, unplug/reconnect, and hung-driver cancellation are still unverified; previous DirectShow/filesystem limitations remain.
- Gray metrics operate on decoded code values, not linear luminance, raw sensor data, or calibrated saturation thresholds. Sharpness is texture/noise/scale dependent; temporal variation is not isolated sensor noise.
- Static-scene confirmation is user acknowledgment, not automatic scene verification. Sampling uses unique analyzed/observed frames and may skip IDs. Pending-analysis replacements are application/configuration events, not camera/transport losses.
- Before/after geometry matching does not prove matching scene, illumination or camera settings. Reports retain both source identities and limitations.
- No automatic camera controls/3A, product diagnostic CLI, history/SQLite, video-file input, multi-camera support, Linux/embedded or driver work was added.
- Source/worker/graphics resource evidence is bounded; no claim of indefinite or hardware stability. Exports are unique bundles but not crash-atomic.


## Historical foundation evidence

The following records earlier milestone delivery; current state and next task above take precedence.

### Milestone 2 delivery record (historical)

- Separate capture/source, queued processing, UI/display, and snapshot/reporting responsibilities. Capture worker owns source open/read/destruction and joins its processing worker before terminal state.
- Three-frame FIFO with oldest-waiting eviction; latest processed-frame mailbox with explicit UI pickup/submission. Immutable BGR ownership and worker RGB conversion retained.
- Per-run/frame IDs; monotonic read/enqueue/processing timestamps; queue depth/peak, processing/display application skips, stop/error discards, processing and CPU display-submission timing.
- Explicit manual restart after returned capture/processing errors; new run resets status/counters. Unsupported automatic reconnect and driver cancellation are documented.
- Deterministic queue/order/counter/stop/failure/recovery tests; 50 tracked source cycles; old-frame release; warmed five/30-second Windows memory/handle sampling.
- Executables set cv::setNumThreads(1) before workers, avoiding OpenCV's nested Concurrency processing pool. Core embedding callers own this global policy.
- Updated instructions, roadmap, architecture, learning, dependency notices (no new packages), and evidence investigation.

### Milestone 2 verification (historical)

- Installed CMake/CTest 4.3.0, VS 2026/MSVC and existing pinned vcpkg dependencies inspected; reused the previous build/dependency installation. MSBuild required elevated execution for Windows SDK registry reads, as in M1.
- CMake regenerated successfully; final Release compilation succeeded.
- Final CTest: 3/3 passed, 13.84 seconds total (core 5.22s, pipeline 3.08s, five-second soak 5.52s).
- Final 30-second synthetic soak passed: 117 start/stop runs, 933 admitted frames; maximum observed queue depth one. Windows private bytes baseline/peak/final 5812224/6807552/5705728; handles 208/210/208; every joined sample at most 208. Controlled tests separately exercised depth three and exact oldest-frame eviction.
- Final real-window smoke passed: 31 rendered frames, 14 distinct captured frames, PNG saved, display diagnostic submissions present, clean shutdown, exit 0. Earlier M2 smoke passes also succeeded before final OpenCV policy refinement.
- Smoke PNG/JSON independently checked at 640x480 with synthetic=true, no injected faults, run_id>0, and ordered read/enqueue/processing timestamps. Core tests independently reopen PNG and compare pixels.
- Native visual check confirmed Milestone 2 diagnostics layout. Further interactive checks were interrupted by user input/window closure; no full manual M2 interaction pass or successful webcam preview claimed.
- git diff --check ran without errors; because files are still untracked, this command alone does not check their complete contents. Source and documentation were separately inspected.

### Milestone 2 review (historical)

Independent static review and follow-up checked thread ownership, cleanup, error/lifecycle paths, accounting, UI semantics, and tests. Fixed scheduler-dependent exact queue tests, separated queue timestamp from capture-copy cost, and included algorithm directly. Reviewer verified corrections and the final startup threading policy, and found no further actionable code issue. Owner review checked final code/docs and runtime resource findings.

The first two 30-second resource attempts failed assumptions about default OpenCV runtime handle counts even though final counts returned near baseline. Build logs showed Concurrency backend. Selected serial OpenCV operations within the existing application workers; final CTest and 30-second checks pass. The resource check samples handles after every joined cycle and reports active peaks separately. Full observations, hypotheses, interventions, results, and limitations are recorded in investigations/002-pipeline-reliability.md.

### Milestone 2 limitations at delivery (historical)

- Physical webcam success, unplug/reconnect, backend-specific recovery and hung-driver shutdown remain unverified. DirectShow open/read cannot be portably cancelled with a guaranteed deadline; Start recovery requires the old operation to return first.
- Application skips cannot establish camera/transport losses. Display latency ends at CPU rendering submission and excludes swap/compositor/scanout; timestamps do not mark exposure. No automatic reconnect or device discovery.
- Resource evidence covers bounded synthetic tests, not long-duration hardware/GPU soak or proof of leak freedom. External consumers must not retain unbounded shared frames.
- Startup DPI only; cross-monitor scaling deferred. Saves are not crash-atomic; blocked filesystem I/O may delay close.
- No Milestone 3 image-quality metrics, 3A, diagnostic product CLI/fault controls, SQLite/history, or Linux/embedded implementation added.


## Previous milestone evidence

The following describes the historical Milestone 1 delivery; current state and next task above take precedence.

### Milestone 1 verification (historical, 2026-10-30)

- Installed development tools inspected: CMake/CTest 4.3.0, MSVC 19.44 and 19.51, Git, Python 3.11, vcpkg and existing OpenCV. Selected VS 2026/MSVC 19.51.36248.0 and Windows SDK 10.0.26100.0 for this build.
- Pinned manifest install succeeded (OpenCV core/png/dshow/msmf, GLFW and ImGui backends). Initial pkg-config path issue resolved using standard no-space vcpkg download cache. See investigations/001-dependency-setup.md.
- CMake configuration and Release compilation succeeded. Agent sandbox registry restrictions required elevated execution for MSBuild SDK discovery; no application-specific admin requirement.
- CTest: 1/1 passed, 14.26 seconds. Covers deterministic sequence/motion/reopen, odd-width strided BGR-to-RGB conversion, 20 capture cycles and retained immutable frames, double-start/repeated-stop, reused backend buffer, injected open failure and empty reads, negative webcam index, 20 immediate startup/destructor cycles, PNG pixel-exact roundtrip/dimensions, metadata, unique saves, invalid directory, empty image.
- Real-window GUI smoke passed: 31 UI-rendered frames, 15 distinct captured frames with increasing monotonic timestamps, PNG written, exit code 0. Repeated after DPI change with same successful counts. Final layout adjustment compiled successfully, passed the same smoke test (31 rendered / 15 distinct frames), and was tested interactively.
- Interactive native GUI verification using computer-use skill: final DPI-scaled layout, source selection/control availability, synthetic Start and approximately 30 fps preview, correct visible bar colors and 4:3 image, Stop retaining last frame (earlier build with same capture logic), Save button success on final build, close while synthetic capture active exit code 0.
- Final GUI-saved captures/capture-1793384754742447-0/frame.png inspected with image viewer; PNG header and JSON independently checked at 640x480 with synthetic=true. Core CTest separately decodes PNG and compares every pixel via OpenCV.
- A DirectShow open failure was observed during visual checks; error state remained usable. No successful physical camera preview was established. No changes to OS camera/privacy settings.

### Milestone 1 review (historical)

Independent static review agent checked correctness, thread safety, cleanup, responsiveness, and errors. Fixed all actionable findings: scheduler-dependent frame-zero test, metadata stream left open before Windows test directory deletion, smoke test accepting repeated renders of only one frame. Addressed Windows GL header portability for edge-clamp constant. Reviewer found no additional data race/cleanup-order defect. Separate owner review checked documentation versus implementation, source/frame labels, bounded saves/mailbox, exception cleanup, graphics context lifetime, DPI layout, and driver blocking caveat. Visual inspection found and fixed undersized DPI controls and a clipped Save button.
