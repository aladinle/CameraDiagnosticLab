# Architecture — Camera Controls and Basic 3A

## Components and flow

`capture_sources.cpp` implements `CaptureSource::open/read`: deterministic synthetic input and optional OpenCV webcam capture (DirectShow on Windows). A source is opened, read, and destroyed on its capture worker. An injected source is transferred from the owner before first use. Linux now explicitly selects CAP_V4L2 after checking the selected node; other OS webcam paths report unsupported. Linux headless builds/tests are verified; Linux camera hardware and Linux GUI are not. Windows DirectShow webcam validation is recorded in investigations/008-real-webcam-validation.md.

`CaptureSession` coordinates capture and processing workers. `processing.cpp` prepares packed RGB8 without any OpenGL dependency. `main.cpp` owns the window/context, textures, and ImGui UI. `snapshot.cpp` writes original BGR PNG plus capture metadata; `report.cpp` packages image metrics and comparison evidence. `metrics.cpp` implements pure image calculations and bounded temporal accumulation; `AnalysisSession` in analysis.cpp owns its separate worker. The production camera_diagnostics CLI uses the capture pipeline; Python supervision, SQLite history and offline reports are provided by the M5–6 companion scripts.

```text
capture worker -> [3 waiting BGR frames] -> RGB worker -> [latest processed mailbox]
                    oldest-waiting eviction                         |
                                                              UI pickup
                                                                   |
                                               [1 pending analysis request]
                                                                   |
                                                       analyzer worker
                                                                   |
                                                       [latest result]
                                                                   |
                                                      texture / ImGui
                                                                   |
                                                      one async export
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

Recovery is explicit: reconnect/check the source, then press Start after Error. Reopening creates a new source and run ID. Device indices may change; automatic retry/hotplug discovery are not supported by this DirectShow wrapper. A returned read failure is not proof of a physical disconnect. Tests inject a labeled test disconnect and verify cleanup/restart. Real Windows webcam unplug returned a read error and joined workers during the 2026-12-10 validation; three fresh sessions after user replug passed. This is returned-error/reopen evidence, not automatic reconnect or wedged-driver cancellation.

OpenCV DirectShow open/read cannot be portably interrupted with a guaranteed deadline. A wedged driver may hold shutdown/recovery indefinitely. Similarly, processors must eventually return and a stuck filesystem may delay save completion. Synthetic pacing and queue waits are cancellable. Hardware limitations are not hidden by synthetic lifecycle passes.

## Graphics and reporting

All GLFW, ImGui and OpenGL calls stay on the main/context thread. RGB is packed on the processing worker; upload sets unpack alignment one and restores it. Texture storage changes only with dimensions, using subimage updates otherwise. Images fit available space at their original aspect ratio. Texture/ImGui cleanup precedes window/context destruction. Startup monitor DPI is applied; cross-monitor dynamic scaling remains deferred.

One async save retains an immutable frame and copied path; further saves are disabled while pending. Unique capture subdirectories contain original-resolution PNG plus source/fault labels, run/frame identity, read/enqueue/process monotonic timestamps, timestamp meaning, and save wall-clock time. Display timing is not included in a frame report because it belongs to a later UI event. All direct Frame fixtures should set timestamps when timing evidence is desired; default zero values mean unavailable. Failure removes only the bundle reserved by that call. Saves are not crash-atomic.


## Image Quality Analyzer extension

The M2 capture/RGB pipeline remains independent. The owner/UI acquires a frame and submits a shared immutable pointer to AnalysisSession along with requested ROI, optional reference, a noise-request token, and user static-scene acknowledgment. No grayscale, Laplacian, temporal accumulation or PNG encoding runs on the UI. The analysis queue is a single pending request; a new request replaces it and increments replaced_requests. Configuration-only replacements can count, so this counter is neither a captured-frame loss count nor hardware evidence.

The analyzer owns one in-flight request, one pending request, one latest result, a cached reference metric set, and one TemporalNoise accumulator. Results own the exact frame/reference pointers and parameters they describe. The UI renders those result images rather than mixing latest-capture pixels with older metrics. Until the first result arrives it shows a waiting message, preventing preview IDs from moving backward. Reference caching reuses metrics for the same reference pointer and ROI; all published pixels remain immutable. Recalculation of a stopped frame uses the same mechanism. Invalid ROI/image returns an analysis error while capture continues.

TemporalNoise stores two CV_64F ROI-sized matrices (per-pixel mean and M2), plus temporary calculation buffers; it never stores a 32-frame history. Welford updates accept only increasing unique frame IDs within one run/ROI/image size. Completion at 32 samples releases accumulation matrices and retains scalar evidence. Run/ROI/size changes or withdrawn confirmation cancel it. Sampled frames are UI-observed/analyzed frames and may be nonconsecutive; first/last IDs are exported. A new request token resets collection. Motion/stability is not automatically verified.

The UI holds one before reference; old references can remain briefly alive in the bounded in-flight/pending/latest result and pending export. Each export retains one immutable AnalysisResult, preserving its own current/reference images, metrics, ROI and noise sample evidence even if the user changes selection. The report uses a unique snapshot bundle and removes only that bundle on failure. It serializes explicit definitions and limitations, with escaped error strings and classic-locale finite output from calculated metrics. Unused synthetic settings are null; applied static-noise sigma is validated. These are artifact reports, not a persistence/history subsystem.

Main-thread texture upload/context cleanup is unchanged. An additional reference texture is reused until shutdown. Requested ROI is orange while pending; computed ROI is cyan and comes from the corresponding result. The display-submission timer now includes analysis waiting for the shown frame, while capture processing_ms describes RGB preparation plus optional control-feedback calculation. The analysis worker joins during shutdown before frame/graphics owners are destroyed. It has no hardware calls; shutdown waits for the current finite calculation. The existing camera-driver and filesystem blocking limitations remain.


## Controls / feedback extension

CaptureSource has optional controls/read/write/backend/identity methods; its default reports unsupported controls. SyntheticSource exposes a deterministic simulated actuator model. WebcamSource retains OpenCV capture and owns a native DirectShow auxiliary control filter, with COM objects/apartment RAII. Windows SDK ole32/oleaut32/strmiids are linked on Windows only; Linux uses a separately scoped V4L2 descriptor; unsupported OS backends report unavailable controls.

The owner enqueues at most eight ControlCommands. The capture worker drains them between reads, validates finite ranges/steps/modes, applies source controls, and appends bounded history (120, oldest evicted). Stop clears waiting writes. No mutex is held across source/COM calls. Experiment is a camera-independent decision state machine; all actual writes remain on the capture worker, including initial manual-mode requests and focus restoration. An executing driver call can still block.

When an experiment is active, captured frames ask the RGB processing worker for scalar brightness/sharpness feedback. This uses raw BGR, not software-WB pixels or the UI-selected ROI. The capture worker consumes only new feedback with matching control revision and reported actuator value, skips two observed frames after writes, and runs bounded AE/focus logic. This is application settling evidence, not sensor timing. The processing_ms diagnostic includes optional feedback calculation; analyzer work remains separate.

ControlState is mutable only inside the capture worker. Immutable shared snapshots carry discovered properties, requested/readback evidence, history, revision, device identity and experiment results. One snapshot is attached before a read to each Frame; status exposes the latest snapshot. Keeping earlier frames/references therefore preserves their original control evidence. Physical verification is never inferred from setter/readback success. Native identity uses DevicePath around open and before writes; accepted auxiliary-filter settings still need physical stream verification.

The analyzer independently performs optional gray-world WB on derived pixels, then builds corrected RGB and metrics before publishing any WB result fields. Each image view receives explicit matching ROI metrics independent of mouse selection. Its temporal accumulator retains the initial control snapshot and cancels collecting experiments when revision/readback/mode/identity changes. Completed measurement provenance stays separate from later frame/session settings.

Exports distinguish current-frame, reference-frame, session-at-analysis-request, and temporal-measurement-start controls. This avoids assigning later restore/convergence state to earlier pixels. AE terminal observations retain feedback/frame IDs even when no final write occurs. Focus results retain at most nine position/score samples and explicit restore setter/readback status. No unbounded parameter history or persistence service was added. See docs/controls.md for formulas, native units, limits and unverified hardware behavior.

## Automated Diagnostics (Milestone 5)

A separate camera_diagnostics executable links workbench_core, not GLFW/ImGui/OpenGL. Its owner runs bounded sequential diagnostic cycles against the existing CaptureSession; capture and RGB processing remain worker-owned. A diagnostic-only CaptureSource wrapper injects deterministic synthetic open/read/empty/delay/freeze faults. The normal make_source and desktop path do not inject faults. No camera control writes are issued by diagnostics.

Diagnostic observation polls the latest processed mailbox, counts unique IDs, compares raw BGR frames and records bounded summary events. Motion expectation gates frozen suspicion; missing/delayed observations are explicitly separate from unmeasured camera/transport losses. The owner performs PNG/report writes and can skip mailbox frames while doing so. Source exceptions/cleanup use the existing session lifecycle. Recovery restarts the same session without synthetic injection; the original finding is retained.

Selected frames are immutable shared references during one active run. Report persistence writes at most three final PNGs/run and caches metadata, then releases first/last/finding and terminal.latest so prior cycles retain no pixels. Active checkpoints copy shared ownership only while serializing, preserving first/finding/pre-join evidence without changing capture buffers. Checkpoints are incomplete and separate from final report paths. Final reports contain at most 200 runs and 16 summary events/run. Files are not crash-atomic.

scripts/run_diagnostics.py uses only Python standard-library JSON/path/tempfile/subprocess APIs. It validates typed option names, passes an argument array without a shell, reserves a unique session directory, writes command/settings before launch, and redirects output to log files. A subprocess timeout kills/reaps the native child and records the incomplete evidence paths. Native deadlines remain cooperative; an uninterruptible backend call cannot be detached safely. No process timeout is claimed to reset a camera or driver.

## Tuning and Reporting (Milestone 6)

The native export boundary remains unchanged. scripts/tuning_history.py ingests existing GUI analysis.json or native/supervised diagnostic reports, normalizes source/device identity, settings, measurements and controlled-context metadata, and archives selected evidence bytes in SQLite. The external Python sqlite3 runtime provides transactions/foreign keys; no C++ SQLite package is linked. The database schema has sources, runs, metrics, artifacts, findings, baselines and comparisons. A complete import commits as one transaction; failures roll it back. Source paths are bounded/resolved within the supplied root, while stored artifacts use hashes and byte copies rather than filesystem references.

scripts/tuning_reports.py is the CLI and offline presentation/export layer. It selects controlled baselines, preserves run IDs/policies in comparisons, and emits single-run or two-run JSON/HTML/ZIP packages. Export uses a read transaction for consistent metadata/notes/artifacts; file-backed ZIP writing does not load the entire history. A unique output directory is owned by one export and removed on failure. Each import is capped at 16 MiB/file, 128 MiB/1024 files; one report selects at most two runs. Persistent history deliberately grows with imports. CLI filesystem/database work is synchronous and runs outside the native UI/capture process, with no new asynchronous queue or graphics calls.

Compatibility gates use source identity, controlled context, geometry/ROI/definitions and diagnostic protocol. Synthetic identity is the nominal model even when an injected open error prevents frames. Webcam identity checks every selected cycle frame and rejects unknown/mixed evidence. Incomplete/abnormal supervisor outcomes are retained but ineligible. Temporal RMS uses measurement-start controls, its own ROI/sample scope and source/run provenance; it is not silently relabeled with the current frame's controls. Requested/readback values remain distinct in parameter changes.

Metric policies are explicit lower/higher/target rules with absolute tolerance. Unconfigured rows have no verdict; incompatible rows have no delta. Import outcomes are observations; user hypotheses and confirmations are appended with their declared level/origin. A recorded confirmation requires an artifact and verification text but is not independently established by the software. HTML escapes text, embeds selected PNGs and has no external assets/scripts; ZIP includes original selected evidence and a hash manifest. This is practice investigation reporting, not actual vendor collaboration. Schema version 1 is checked; unknown database versions are rejected rather than silently migrated.

## Linux / V4L2 boundary (Milestone 7)

CaptureSession/processing/UI ownership and bounded queues are unchanged. On Linux, WebcamSource resolves SourceConfig.device_path (or /dev/videoN), probes single-planar streaming/non-MC capabilities and a node-scoped identity, then opens OpenCV with CAP_V4L2 explicitly. It owns a NativeControls implementation backed by another close-on-exec/nonblocking fd. Source open/read/control calls/destruction stay on the capture worker; OpenCV capture releases before auxiliary controls. BGR publication still clones at the source boundary. Metadata records selected backend and optional path without claiming successful hardware open.

The C11 workbench_v4l2 library wraps QUERYCAP/QUERYCTRL/G_CTRL/S_CTRL/QUERYMENU validation. v4l2_probe shares it for read-only capability/control JSON or one explicit named write. The C++ mapper translates standard exposure/gain/WB/focus and mode evidence into existing ControlInfo/Reply types. Its ioctl callback seam is exercised with explicitly simulated responses; production invokes the kernel. Mode and value writes are sequential rather than atomic; a partial change is retained/reported. Linear exposure is not relabeled as log2, so the log2 AE capability remains false. Identity uses node/device-number/driver/card/bus and is not a permanent physical serial.

The optional Python read-only preflight stores C probe JSON/stderr before native diagnostics and shares the outer time budget. Native status and probe status remain separate. Supervised SQLite import archives those fixed-name artifacts and normalizes optional labels/null paths out of old protocol compatibility. Device-path identity ignores an overridden requested index. Native C probe errors, synthetic diagnostics and reports retain physical_behavior_verified=false.

CMake links the C layer/tool/tests only on Linux; Windows retains DirectShow and source guards. Linux can use four installed OpenCV component libraries without the full GUI meta-package. Verified deployment is headless with Linux-native build outputs; GUI requires the modern pinned ImGui/GLFW/OpenGL stack and was not built on Linux here. Linux CTest adds capability/control contracts and actual missing-node diagnostic/history integration. Linux pipeline soak explicitly reports resource sampling unavailable rather than presenting Windows-only zero counters as memory/fd measurements.

## Windows COM ownership and opt-in hardware validation

OpenCV 4.12 DSHOW calls CoInitialize(0) on the capture worker (STA). `ComApartment` first requests MTA and retries STA only on RPC_E_CHANGED_MODE, acquiring exactly one successful COM reference. Both S_OK and S_FALSE require a matching CoUninitialize. The guard is noncopyable and declared before auxiliary filter/interfaces so those interfaces are destroyed first. Capture release may balance OpenCV's reference while the guard keeps the apartment alive through control-filter destruction. Cold, pre-existing MTA and pre-existing STA lifetimes are tested on dedicated threads. DirectShow Set quantizes validated values to the discovered integer grid before conversion.

`WORKBENCH_BUILD_HARDWARE_VALIDATION` defaults OFF. Its manual `webcam_validation` executable reuses CaptureSession, AnalysisSession and save_analysis, runs outside CTest, and requires a fixed-scene argument plus camera index/new output directory. It records original exposure/mode, attempts manual/darker exposure, exports immutable raw/reference/derived images, and restores original mode on ordinary success/exception paths. Controlled temporal variation/AE are skipped when manual readback cannot be confirmed. Restoration cannot be guaranteed after a driver hang or external process kill. Unique-frame waits and worker queues are bounded; backend calls retain existing blocking limitations. No graphics calls or sensor-driver behavior were added.

## MC1 camera catalog and selection

camera_devices.hpp/.cpp separate a bounded CameraCatalog, identity-keyed CameraSelection and single-pending CameraDiscovery from UI/graphics. Up to 64 metadata entries and two selected identities are retained. A complete, error-free catalog must contain exactly one matching identity and one matching nonnegative numeric index for a row to be selectable. Refresh replaces the catalog, preserves valid selected identities, resolves their new indices and removes missing/ambiguous selections with a GUI notice. Friendly names do not authorize binding. The preview identity must be selected. The existing CaptureSession prevents reentry while active; MC1 never creates additional capture sessions.

Windows discovery reuses DirectShow category enumeration, property-bag access and balanced COM RAII. It reads FriendlyName and DevicePath without BindToObject or VideoCapture open. Properties are bounded at 4096 UTF-16 code units, reject embedded NUL/invalid UTF-16 and convert explicitly to UTF-8. Metadata discovery runs in one async operation; UI polls without waiting. Initial discovery is lazy on first Webcam selection; synthetic-only operation has no device-enumeration dependency. While a capture is active, refresh/selection are disabled. Pending enumeration is joined before normal GUI exit; blocked COM/platform calls can delay exit. No detached/unbounded tasks or portable cancellation guarantee are introduced.

For selected Windows capture, SourceConfig carries optional expected_device_identity. The capture worker checks both observed index identity and a fresh unique catalog mapping before/after OpenCV open; on mismatch it fails, releases the source and asks for Refresh. Legacy numeric CLI capture has no such selection guarantee. The checks are not atomic: an ABA hotplug/reorder during open may escape observations, and OpenCV does not expose the bound moniker here. DevicePath is scoped OS identity, not permanent serial or physical-continuity proof. Source selection metadata is exported as selected_device_identity separately from controls' device_identity; unknown control identity is never replaced with selection evidence.

CLI --list-cameras is standalone and returns a bounded catalog JSON (no images/controls); Linux reports structured unsupported status and retains manual V4L2 capture. Existing SQLite import accepts additive image metadata; no group schema, multi-capture manager, grid UI or group diagnostics/reporting is added in MC1.

## MC2 concurrent capture ownership

CaptureGroup has two fixed CaptureSession objects and a bounded prepared source vector. Each session independently owns its capture/processing workers, three-frame queue, latest-frame mailbox, control queue/history and run counter. No session object is replaced while main.cpp holds a reference. Configuration is transactional while all slots are terminal, checks capacity/duplicate identity or numeric endpoint and requires known identities for concurrent webcams. Changing configuration clears retained terminal data after join; unchanged configuration preserves run IDs/data. Empty configuration clears selection. Single numeric/path capture remains available. Start All skips active slots and attempts idle/error slots independently; it is not an atomic all-or-nothing startup. request_stop_all visits both slots before any joins, including destruction. Backend blocking limitations remain.

The UI configures sources only when every slot is inactive; configuration/discovery failures disable Start actions. Inspect changes a detail-generation context. The one AnalysisSession echoes AnalysisRequest.context_id; main suppresses results for old contexts, and the analysis worker resets temporal state on context changes even if noise tokens/run IDs collide. Main clears reference/ROI/WB/noise/control-panel inputs on focus/configuration change. This is minimum isolation for the existing detail panel, not per-camera persistent analysis. Only the inspected slot submits display/analysis; background display-mailbox replacement counters are consumer skips, not capture/USB loss. OpenGL stays on the context thread. Pending exports retain the original immutable result independently of subsequent focus changes.

Pinned OpenCV4.12 cap_dshow.cpp uses process-global VideoCapture_DShow::g_VI, static deviceNames and setup fields devicesFound/CAPTURE_MODE read by retrieval. Windows WebcamSource therefore takes an exclusive process-wide shared_mutex for open/setup/release and a shared lock across backend read. Different read calls may overlap; lifecycle cannot overlap reads or another lifecycle. Per-index reservations under the exclusive lock reject duplicate opens even through separate Workbench CaptureSessions. Failed opens retain their lease until worker cleanup; failed duplicate requests never erase the incumbent. Explicit release/control teardown precede reservation release. Auxiliary control reads/writes use separate COM filters and do not touch g_VI.

A blocked read/setup/close or writer starvation can delay peer lifecycle and shutdown. This is conservative backend synchronization, not process isolation; independent synthetic sources do not use that lock. Other embedding code that directly uses OpenCV DSHOW can bypass the guard. No stream/exposure synchronization, automatic reconnect, driver cancellation or vendor sensor behavior was added.

## MC3 grid rendering

The GUI defaults to Grid (existing analyzer/control smokes force Details). Fixed arrays of two textures/current frames/last-uploaded pointers bound raw preview ownership. Grid acquires each prepared slot once per visible UI loop; Details acquires only its focused slot. Grid uploads immutable worker-produced RGB only when the frame pointer changes. A source-generation change clears cached pointers; matching generation plus current slot run ID is required before drawing. A grid_acquired transition flag prevents an old cache flash when switching from Details. Pending first frames show a placeholder; terminal sources retain their latest frame with an explicit label.

Each card receives actual per-session status/errors and its own lifecycle/Inspect buttons. Columns respond to available width; minimum-height cards stack/scroll rather than distort images. Diagnostic lines wrap. CPU timings distinguish missing samples from measured zero. IsItemVisible and positive image extents gate submission bookkeeping; framebuffer dimensions and window-visible state gate final display accounting. Grid submissions go to the corresponding session, never the detail focus. Minimized/closing windows skip frame acquisition/grid uploads and submission accounting; minimized detail-analysis requests pause. One pending/in-flight analysis worker remains bounded. The grid is raw preview; histogram/noise/reference/WB and controls remain the existing focused workspace, with MC2 context fencing.

Source setup is editable only while every pipeline is terminal and is omitted while active to leave preview space. Details/Grid mode switches do not restart captures. Per-card errors and retained images do not stop a healthy peer. Nothing changes DSHOW synchronization, capture/control semantics, export schemas, per-camera persistence, Linux device discovery or process isolation. Grid timestamps are read completion/application timing, not synchronized exposures. Tests exercise actual window render submissions and explicitly label synthetic fault injection and one-real-plus-synthetic hardware checks.

## MC4 per-camera workspaces and application ownership

Two fixed CameraWorkspace instances each own a bounded AnalysisSession and owner-thread settings/reference/frame/request bookkeeping. The analysis workers remain idle when unbound; no thread is created per frame or command. Each session has at most one pending plus one in-flight analysis and one latest result. Published images/results remain immutable. The UI samples both visible-window sources and submits each workspace independently in Grid and Details; selecting another view does not cancel background noise or reset settings. Grid summaries label their completed analysis frame, which may lag the raw preview. Minimized observations/requests pause. Grid raw textures remain per slot, while the single Details texture/WB/reference caches are invalidated on focus changes to avoid showing another camera's pixels under retained settings.

Every CaptureSession receives a nonzero atomic process-local session ID on construction, immutable for that object's lifetime and retained through start/clear_retained. Frames/status carry it. Display submissions reject peer IDs before run/frame checks. CameraWorkspace also checks its bound SourceConfig/session ID for observations/references, checks current run/actual frame ownership before dispatching commands, and filters completed results by owner/context/run. This prevents collisions when two sessions both report run1/frame1, including identical synthetic configurations. This is application routing, not an unforgeable token or physical identity. Metadata adds capture_session_id (0 when unassigned) separately from selected_device_identity/control identity; SQLite identity rules are unchanged.

Inspect now preserves per-workspace ROI/reference/WB/static/noise settings and separate ControlPanel drafts/targets. A same-binding new run invalidates old analysis/noise context and clears fixed-scene acknowledgment, while retaining ROI/WB/reference for deliberate before/after use. ROI is clamped to the current geometry; existing core noise/reference validation still rejects/cancels incompatible measurement scope. Binding another source/deselecting clears state; an unchanged binding with a new configuration generation can preserve preferences/reference but invalidates current results/noise. Reorder/index/source changes can reset settings: no persistent identity-keyed migration is claimed. Cleared UI state filters old worker results; bounded internal snapshots can remain until replaced/destruction.

ControlPanel is instantiated per slot and uses a workspace-checked dispatcher. The capture worker still owns writes, bounded histories/experiments and restoration, with no lock held across UI code. Shared export capacity stays one global save, retaining its original result and origin slot/run across view changes. No per-camera filesystem/database schema, group diagnostics or hardware control workaround is added. DSHOW shared/exclusive backend synchronization, blocking/physical-verification limitations and source-boundary clone ownership remain unchanged.
