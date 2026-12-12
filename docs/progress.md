# Progress — 2026-12-11

## MC4 — Per-Camera Analysis and Controls (current task)

The user passed MC3 review and approved its publication plus MC4 implementation on 2026-12-11. MC3 was committed as `33cd90b50e64ca2ed83d51db900873ff4468dc11`, fast-forward merged/pushed to main and remote-verified. The user approved merging/publishing MC4 on 2026-12-11 and authorized MC5 Group Diagnostics and Reporting. MC4 was developed on `codex/per-camera-analysis-controls`; MC6 and Milestone 8 remain outside current implementation scope.

Implemented two bounded CameraWorkspaces, each with an AnalysisSession, ROI, immutable reference, software WB, scene acknowledgment, noise token/result context and independently routed controls. Two ControlPanels preserve unsent requests/auto-mode/AE target per slot. Inspect now preserves each workspace; only shared detail texture caches and an active ROI drag are reset. Both visible-window sources feed their own analysis even while another Details view is open. Grid shows each camera's own summary. No broadcast writes or per-camera simultaneous export workers are added.

CaptureSession now has a nonzero process-local session_id, preserved through start/clear and copied to Frame/CaptureStatus. Workspace references, observations, commands/results and display submissions reject a peer session even when local run/frame IDs or source configurations match. Snapshot/analysis metadata adds capture_session_id, which is not physical identity, a permanent serial or a baseline key. A same-binding restart preserves ROI/WB/reference, clears that camera's noise/scene acknowledgment and stale result context, and does not reset the peer. Reassigned/deselected source bindings clear affected state; configuration/index changes can reset workspaces and are not permanent identity-migrated preferences.

Verification: Windows Release build and CTest 10/10 passed (23.43s); Linux headless build/CTest 12/12 passed (21.89s). Later test-only same-config/wrong-frame-owner/history assertions passed focused checks on Windows (1.31s) and Linux (1.32s). Eight GUI smokes passed: new two-synthetic per-camera ROI/reference/WB/32-frame noise and owned controls, new actual-webcam-plus-synthetic analysis (real control writes/controlled noise skipped), four prior grid variants, analyzer (66 renders/32 distinct), and simulated controls AE/focus/WB. New per-camera exports show ROIs [16,16,96,64]/[32,24,120,80], distinct session IDs, own references, WB enabled only in slot1, 32/32 noise on both simulated sources; real slot1 noise is samples0/completefalse (skipped, not zero noise). Native GUI verified draft -5 in simulated camera1, -4 in camera2, return-to-camera1 preservation, Apply affecting only camera1/backend -5 while camera2 stayed -4, and normal close with two streams active.

Hardware evidence covers one physical webcam plus one simulation, not two physical cameras. Linux GUI/hardware and calibrated physical controls remain unverified; inherited DSHOW lock/blocking and measurement limits remain. See [MC4 delivery](investigations/012-per-camera-analysis-controls.md). Private evidence remains ignored. Independent final code/documentation/evidence review found no remaining actionable finding. Verification-summary.json validates eight smoke logs, per-camera exports and their scoped results. A later GUI-only analysis-frame label was rebuilt and its per-camera synthetic smoke passed; the label identifies analysis lag separately from raw preview. Reviewer did not execute tests/UI/hardware.

## MC3 — Multi-Camera Viewer (published)

The user approved MC2 publication and MC3 implementation on 2026-12-11. MC2 was committed as `f7d09264d7f83e0c7acdc70d6bc22faf22ea2c31`, fast-forward merged/pushed to main and remote-verified. The user accepted MC3 review and approved its publication on 2026-12-11, then authorized MC4 Per-Camera Analysis and Controls. MC3 was developed on `codex/multi-camera-viewer`; MC5–6 and Milestone 8 remain outside current scope.

Implemented default Grid view with one bounded frame/texture cache per slot, raw aspect-preserving previews, automatic two-column/single-column layout and scrollable cards. Cards show source/simulation labels, current lifecycle, FPS, captured/processed frames, queue/processing drops/consumer skips, CPU processing/display timings, errors, last-frame retention and independent Start/Stop/Inspect. Source setup collapses while any stream runs, preserving space. Details reuses the existing analysis/control panel and MC2 context fence. No per-camera persistent analysis, synchronized exposures or group-report schema is added.

Each visible Grid slot is acquired once per UI loop and rendered with its own texture on the context thread; actual image submissions are recorded against the correct CaptureSession. Generation/run/transition checks suppress old caches after source changes/restart/mode changes. Minimized/closing windows do not acquire/upload grid frames or record display submissions; hidden analysis requests are paused. Backend DSHOW locking/blocking limits remain inherited from MC2.

Verification: Windows Release build and unchanged headless CTest 9/9 passed (22.43s). Existing analyzer GUI smoke passed (65 renders/32 distinct); controls smoke passed (simulated AE/focus/WB). Grid smokes passed for two synthetic sources (initial display submissions9/8), injected synthetic error/recovery (9/9), one actual webcam plus synthetic peer (8/24) and requested820x1000 single-column layout with scrolling (16/8). Each checks stop/restart isolation, context-routed Details export and clean shutdown. An initial narrow smoke timed out because it incorrectly expected an offscreen card to submit images; the corrected test scrolls to each card, preserving actual display accounting. Native visual checks confirmed two aspect-correct previews, diagnostics, retained stopped frame while peer advanced, Inspect routing and normal close with a running peer. Only one real webcam is available: two physical cameras and Linux GUI are not verified. MC3 changes only the GUI translation unit; Linux headless code is unchanged and was not rerun for this stage.

See [MC3 delivery](investigations/011-multi-camera-viewer.md). Private logs/evidence remain ignored under captures/mc3-validation. Independent code and final documentation review completed with no remaining actionable findings. Fault-label review correction rebuilt and passed its focused GUI smoke; verification-summary.json records the executed checks. Reviewer did not execute tests/UI/hardware.

## MC2 — Concurrent Capture (published)

The user accepted MC1 and authorized its merge plus MC2 implementation on 2026-12-11. MC1 was committed/published and remote-verified on main as `03a729485097ac83ef63e9ebaae4ee7071680bd7`. The user approved merging/publishing MC2 on 2026-12-11 and authorized MC3 Multi-Camera Viewer. MC2 was developed on `codex/concurrent-camera-capture`; publication is being performed under that approval. MC4–6 and Milestone 8 remain outside current implementation scope.

Implemented a fixed two-slot CaptureGroup reusing independent CaptureSession workers/queues/stats/control state. Start/Stop each slot and Start All/Stop All are available; Start All leaves already-active slots alone. All stop requests precede joining. Selection changes require all slots terminal, reject duplicate endpoints/identities and unknown concurrent webcam identities, and release retained prior-slot data only after cleanup. GUI still inspects one stream at a time; switching/resetting configuration clears its ROI/reference/WB/noise/detail controls and fences stale analysis by context ID. Per-camera persistent analysis/grid/group reports are deferred.

Independent review found a pinned OpenCV DSHOW singleton race. Windows source lifecycle now holds an exclusive backend shared_mutex; distinct frame reads take shared locks and can overlap. Numeric-index reservations reject duplicate Workbench source opens. This guards shared setup/read fields, but a wedged read/setup or lock contention can delay another camera's lifecycle. This is not process fault isolation, a hard shutdown deadline, exposure synchronization or proof of USB bandwidth. Linux manual single-camera selection is preserved; Linux hardware/GUI remain unverified.

Verification so far: Windows build and final headless CTest 9/9 passed (22.63s). Real webcam + labeled synthetic peer ran concurrently, duplicate webcam open was rejected, synthetic stop/restart did not stop webcam, and both joined; webcam captured/processed 133 frames, restarted simulated peer 151, queue peaks one, no processing drops. This is NOT two real cameras. Native GUI exercised two synthetic streams, Start All, Inspect switch with reference clearing, individual stop/restart while the peer advanced, Stop All, source reconfiguration to a real webcam, real preview and normal close while active. Existing GUI analyzer and simulated-controls smokes passed. Final Linux build/CTest 11/11 passed (20.35s). A later destructor regression passed focused checks on Windows (1.19s) and Linux (0.52s); final GUI-only invalid-configuration Start guard rebuilt. Independent final review found no remaining actionable code issue. Only one real camera is available.

See [MC2 delivery](investigations/010-concurrent-capture.md). Private images/evidence remain ignored under captures/mc2-validation.

## MC1 — Camera Discovery and Selection (published)

The user accepted MC1 review and approved merging/publishing MC1 to main on 2026-12-11, then authorized MC2 Concurrent Capture. MC1 was developed on `codex/camera-discovery-selection`. MC3–6 and Milestone 8 are outside the current implementation scope.

Implemented Windows DirectShow read-only metadata discovery, an explicit Refresh action and identity-based selection of up to two devices. The GUI previews one selected device using the existing pipeline; it does not capture both simultaneously. Unknown/duplicate identities, duplicate indices and incomplete/error catalogs cannot be selected. Refresh follows known identities across changed indices and removes missing/ambiguous choices with a visible notice. Capture workers recheck the requested identity and unique mapping before/after OpenCV open. These checks reduce stale-index mistakes but cannot atomically prove the stream identity through concurrent hotplug/reorder. Linux retains existing manual index/path capture; MC1 automatic listing is Windows-only.

One bounded asynchronous discovery runs only when Webcam is first selected or Refresh is requested. Synthetic-only launches do not enumerate camera devices. Refresh/selection are disabled while capture is active. COM references/interfaces stay on their owning worker; discovery does not open capture streams or write controls. Snapshot/analysis exports add selected_device_identity separately from backend control identity. The CLI standalone `camera_diagnostics --list-cameras` returns metadata JSON.

Verification: Windows Release build and final core CTest 8/8 passed (21.05s); Linux headless build and CTest 10/10 passed (20.17s). The later Windows UI-only lazy-discovery refinement was rebuilt and exercised interactively; it does not change headless tests or Linux behavior. Real CLI listing found one GENERAL WEBCAM. Real GUI verified initial no-selection Start guard, selection, Refresh retention, 640x480 preview, disabled selection/Refresh while active, Stop retention, raw export and deselection Start guard. Exported selected identity matched listing and controls; PNG geometry and histogram counts validated. Only one physical camera was available: two-device/same-name/reordering/duplicate/failure cases used explicitly synthetic deterministic catalogs. No claim of actual two-camera or hotplug-reorder testing is made.

Full details and limitations: [MC1 delivery](investigations/009-camera-discovery-selection.md). Private evidence is ignored under captures/mc1-validation. Independent review identified and fixed synthetic-path discovery isolation and strict metadata parsing; final read-only review completed with no remaining actionable findings. The reviewer checked retained summaries but did not execute tests/UI/hardware.

## Real webcam validation — 2026-12-10 (published)

User authorized Milestones 1–7 validation with the real webcam, explicitly excluded Milestone 8, confirmed stable scene/illumination, and performed USB unplug/replug when requested. The user accepted the independent review and approved merging/publishing these fixes and validation records to main on 2026-12-10. The fixes and validation records were committed as `b7b5d49be50f7602ce9ba2891db0bb1eda95e95c` and fast-forward merged into main. The development branch `codex/real-webcam-validation` is retained. This publication contains no private camera images or capture databases. Earlier publication records below remain historical.

Windows GENERAL WEBCAM (USB VID_1B3F/PID_2247, Microsoft usbvideo) captured 640×480 successfully. Native GUI preview/stop-retained image/drag ROI/reference comparison/software WB/export were exercised. Five start/stop cycles and a 30-second actual-camera soak passed (665 captured/processed/observed frames, queue peak one, zero processing drops/failures, maximum observed gap 50.5473ms). Real user USB unplug produced the expected returned-frame error, joined workers, and diagnostic exit 1; after replug, three fresh capture cycles passed. This does not prove bounded shutdown for a wedged driver or automatic reconnect.

Hardware testing exposed a COM apartment mismatch: OpenCV DSHOW initializes the capture worker as STA; auxiliary controls previously requested MTA only. The balanced COM guard now acquires the existing STA/MTA model. Cold/MTA/STA reference-lifetime regressions pass. DirectShow requests also quantize validated near-grid doubles before integer conversion. Exposure discovery now works, but actual manual Set requests (-4/-6) returned accepted while readback remained -4/auto=true. Original -4/auto=true request/readback was restored. Controlled temporal noise and AE are therefore skipped, not passed; gain/physical WB/focus are unavailable through this adapter. Software WB and raw immutable PNG roundtrip passed.

SQLite archived actual analysis and diagnostic evidence; real-data comparisons produced observed/pass/regression outcomes under explicitly chosen policies. These are reporting checks, not evidence of physical tuning improvement. JSON/HTML/ZIP generation and every exported artifact SHA-256 were checked; HTML visual rendering was not checked. Windows Release build and CTest 7/7 passed (21.55s); Linux headless rebuild and CTest 9/9 passed (19.74s). No Linux /dev/video* node or usbipd command was found; real V4L2/ARM/CSI and Linux GUI remain unverified. No forwarding, OS privacy/security, driver or Milestone 8 changes were made.

Full matrix, reproducing commands, failures, caveats and local evidence: [real-webcam validation](investigations/008-real-webcam-validation.md). Images/unique device identity and SQLite/ZIP evidence stay in ignored `captures/real-webcam/`, not GitHub. Independent read-only review completed with no remaining actionable correctness or evidence-classification finding. The reviewer did not execute hardware tests.

## Publication state (historical)

The user approved merging Milestone 7 on 2026-12-10. Linux and Embedded Backend was committed as ad71de112647ad0a487cce6bf478a4ba9c77e37a, fast-forward merged into main, pushed and remote-verified. Milestones 1–7 are accepted/published. The publication checkout is main; codex/linux-v4l2-backend is retained for requested fixes. Milestone 8 has not started or been approved; suitable hardware and a separately approved sensor-driver plan are required before driver behavior changes.

The user accepted Milestone 6 merge and authorized Milestone 7. Milestone 6 was committed, fast-forward merged/pushed and remote-verified as 5e6f5c775384601f1e8f5743f3087d5099c322fb. Milestones 1–6 are published to GitHub main. The later user request authorized Milestone 7 publication, which is recorded above.

## Linux backend delivered

- Explicit Linux OpenCV CAP_V4L2 selection with numeric /dev/videoN or explicit /dev character-device path. Capability gate uses opened-node device_caps when present and accepts video-node-centric single-planar VIDEO_CAPTURE + STREAMING only. Metadata/multi-planar-only/MC-centric nodes are rejected.
- Capture-worker-owned close-on-exec/nonblocking auxiliary control descriptor with node/bus-scoped identity checks. Standard exposure/gain/WB/focus and auto modes are discovered/validated. Linear 100-microsecond exposure does not advertise log2 AE. Requests, setter acceptance, readback and physical verification remain distinct; missing auto-controller mode remains unknown.
- C11 UAPI helpers and small v4l2_probe: read-only capability/known-control JSON by default, explicit one-property --set, range/flags/grid/menu checks, structured errno and UTF-8 path handling. No sensor registers, kernel modules or camera permissions are changed.
- Device path and selected-backend metadata in GUI/native exports/diagnostics; optional read-only Python preflight shares the process budget and retains fixed probe artifacts. SQLite/history accepts moved Linux sessions on Windows and normalizes metadata-only protocol additions/overridden indices.
- Minimal Linux OpenCV component-library CMake route and native headless build, Linux-specific C/adapter/error integration tests, deployment/WSL/embedded requirements, documentation and learning sessions 22–25. Windows dependency pins and DirectShow are preserved.

## Inspected environment and setup

Existing Ubuntu 24.04.4 LTS WSL2: x86_64, kernel 6.18.58.1-microsoft-standard-WSL2, GCC 13.3.0, CMake 3.28.3, Python 3.12.3. No /dev/video* nodes exist. Docker client exists but daemon is stopped and was not started. Inside-sandbox WSL listing returned E_ACCESSDENIED; outside-sandbox use of the existing distro succeeded.

Installed four Ubuntu OpenCV component-dev packages 4.6.0+dfsg-13.1ubuntu1 (core/imgproc/imgcodecs/videoio); no Qt meta-package or new vcpkg dependency. apt update also reported an unrelated pre-existing Hashicorp missing signing key; no key/security configuration was changed. Linux headers are linux-libc-dev 6.8.0-149.149. Distro videoio codec dependencies differ from Windows and are listed in notices.

Initial DrvFS/NTFS builds succeeded with GNU Make clock-skew warnings. A /tmp build did not persist between invocations here; no root cause is asserted. A native user-cache build at /home/trung_le/.cache/camera-workbench-m7-01a18e05 then completed cleanly, without changing system clocks.

## Verification actually performed

- Pre-publication recheck: Windows CTest 7/7 passed in 22.69s; Linux CTest 9/9 passed in 21.29s. UTF-8/whitespace checks passed and GitHub main was verified after push. The following build/GUI/soak records describe milestone delivery; they were not rerun for this publication-only update.

- Native Linux C/C++ headless configuration/build succeeded, including C probe and all test targets. Final Linux CTest 9/9 passed in 19.44s: core 1.74s, pipeline 0.55s, pipeline_soak 5.39s, analysis 0.16s, controls 2.63s, diagnostics 5.79s, tuning_reporting 2.94s, v4l2_contract <0.01s, linux_backend 0.22s. Log: captures/linux-validation/ctest-linux.txt.
- Windows Release build succeeded and CTest 7/7 passed in 22.31s: core 2.07s, pipeline 1.37s, pipeline_soak 5.54s, analysis 0.73s, controls 3.32s, diagnostics 6.06s, tuning_reporting 3.20s. A later Linux-only reported-mode clarification was verified by the final Linux suite; Windows-preprocessed behavior was unchanged.
- Windows controls real-window smoke passed: simulated AE, nine-position focus/readback restore, software WB, JSON/PNG and clean shutdown. No Linux GUI build/run or physical camera/ARM validation was performed.
- Simulated ioctl contracts verify DEVICE_CAPS override, metadata/MPLANE-only/MC rejection, disabled/read-only/write-only/inactive/grabbed flags, failed readback, range/step/menu holes, int32-safe arithmetic, near-integer rounding, mode-first/partial writes, setter/readback mismatch, saved errno and absence of invented mode evidence. Real /dev/null and missing/UTF-8 path errors are separately tested.
- Linux synthetic soak passed six 5-second observation cycles, supervisor 31.263s elapsed, 900 observed frames and 923 captured, queue peak one, maximum observed gap 39.638323ms. Extra captures occur during checkpoint/output work before stop, not measured transport loss. Linux memory/fd sampling is explicitly unavailable; this is lifecycle/accounting evidence only. Artifact: captures/linux-soak/session-6atoqaxp.
- Actual absent-device session captures/linux-camera-check/session-5xkzbkq7 records C probe /dev/video0 open/ENOENT, native V4L2 open failure, expected supervisor exit 1 and joined workers. It was imported on Windows into captures/linux-validation/history.sqlite3 and exported to captures/linux-validation/reports/report-j_7ktkaf with six original artifacts, including probe JSON/stderr. This is failure evidence, not successful capture or driver recovery.
- Independent static review/follow-up fixed helper name hiding, rounded integer writes, errno retention, UTF-8 JSON and Linux label layout; checked optional preflight/history budget/evidence and documentation. No remaining actionable code issue was reported. Final documentation clarifies focus's observed-mode guard and unverified Linux resources/GUI/hardware. Reviewer did not execute tests; primary agent did.

## Remaining limits

- No physical Linux camera node, capture/control response, lens settling, unplug/replug, wedged-driver cancellation or ARM/CSI hardware behavior was verified. Linux GUI source has a V4L2 selector/path field but was not built/run; verified Linux deployment is headless.
- Node/path/device-number/driver/card/bus identity is scoped and not a permanent serial or physical-continuity proof. Auxiliary readback and setter acceptance do not establish active stream/lens response. Mode/value requests are sequential and can partially change state.
- Individual driver open/read/ioctl/close calls may block; nonblocking open and bounded EINTR attempts do not guarantee cancellation. External watchdog termination is not a device reset. Existing application timestamp/drop/noise/metric limitations remain.
- MC-centric, multi-planar-only and vendor sensor pipelines need a separately configured supported API. Generic USB/V4L2 capture is not sensor-driver development. No driver/register/permission/forwarding changes, multi-camera support or Milestone 8 work was added.
- Linux soak samples no memory/fd resources, and finite synthetic tests do not establish indefinite hardware stability. Filesystem/checkpoint/report I/O is not crash-atomic and can extend elapsed time. Probe status and native diagnostic outcome stay separate.

## Exact next task

MC1 implementation, scoped verification and independent review are complete. The user approved MC1 publication and MC2 implementation on 2026-12-11. MC1 is published as 03a7294. MC2 verification and independent review are complete with the documented limits; the user approved MC2 publication and MC3 implementation on 2026-12-11. MC2 is published as f7d0926. MC3 implementation, scoped verification and independent review are complete. The user approved MC3 publication and MC4 implementation on 2026-12-11. MC3 is published as 33cd90b. MC4 implementation, scoped verification and independent review are complete. The user approved MC4 publication and MC5 implementation on 2026-12-11. Publish MC4, then develop/review MC5 on a separate branch. The prior real-webcam validation is published on main. Milestone 8 still requires explicit authorization, suitable hardware/driver documentation and a separately approved sensor-driver change/validation plan. Do not push or merge the validation fixes without user approval.

Guide: docs/linux-backend.md. Investigation: docs/investigations/007-linux-v4l2-backend.md.

## Historical Milestones 1–6 record

The following records prior delivery; current state above takes precedence.

# Progress — 2026-12-10

## Current state

Milestone 6 — Tuning and Reporting is implemented, built, tested and independently reviewed; awaiting user delivery review. Current branch: codex/tuning-and-reporting, created from published main 80cfd7b9d3a61dc31dff1a4204e773b2910364b6. Milestones 1–5 remain accepted/published. Milestone 6 changes are local and uncommitted, not merged/pushed. Do not begin Linux and Embedded Backend (Milestone 7) without approval.

The user approved implementation on 2026-12-10. The implementation uses a Python/SQLite reporting companion for existing GUI analysis and headless diagnostic exports, with no new native dependency or capture/UI ownership change. History is CLI-accessible; no native history panel is claimed.

## Tuning and Reporting delivered

- Transactional SQLite sources/device identity, runs, settings, metrics, findings, immutable selected artifact bytes/hashes, named baselines and saved comparisons. Deduplication, deterministic connection close, foreign keys, schema version checks and bounded imports.
- Controlled-context/source/geometry/ROI/definitions/protocol eligibility; unknown/mixed webcam identity and incomplete/abnormal supervisor evidence are retained but blocked for baselines/comparison. Synthetic open failure retains its nominal model identity.
- Requested/readback parameter changes separate from frame IDs/timestamps. Temporal rows use their original measurement-start controls, source/run/ROI/sample provenance; incompatible temporal rows do not suppress valid raw measurements.
- Explicit lower/higher/target policies with absolute baseline-relative degradation tolerance. Default output is measurements only; missing/incompatible policy metrics block evaluation. Passing a regression policy does not prove an absolute brightness target or universal image quality.
- Offline JSON/HTML/ZIP investigation packages with selected PNGs, original reports/logs/settings, hash manifest, controlled-condition limitations, and observation/hypothesis/user-recorded-confirmation levels. No actual vendor collaboration or automatic hardware cause confirmation.
- README, tuning guide, roadmap, architecture, learning sessions 18–21, metrics note, dependency notices and investigation updated. No pip/vcpkg/native SQLite package added. Verified external Python 3.11.4 supplies SQLite 3.42.0; minimum Python 3.8 / SQLite 3.24.

## Verification actually performed

- CMake regenerated and Release build succeeded with existing VS 2026/vcpkg/Windows SDK environment. MSBuild needed outside-sandbox SDK registry access as before. CMake adds the seventh headless CTest case; native behavior/code remains unchanged.
- Full CTest: 7/7 passed in 21.65s: core 2.11s, pipeline 1.34s, pipeline_soak 5.50s, analysis 0.68s, controls 3.29s, diagnostics 5.64s, tuning_reporting 3.08s. Subsequent numeric-validation/degradation-display refinements passed the targeted reporting case again (3.09s; 11 scenarios, including expanded malformed-shape/unknown-schema checks); native/core code did not change.
- Reporting scenarios cover transaction rollback via an injected SQLite write failure, byte retention after original fixture removal, reopen/dedup/context rejection, baseline-relative thresholds/boundary, no-policy observations, parameter-versus-frame identity, ROI/acknowledgment/source gates, exact unknown sentinel, mixed webcam identity, abnormal supervisor exit, temporal measurement-start/stale-run provenance, escaping, hash tampering/export cleanup, ZIP manifest, CLI, actual native diagnostic read/open failure and watchdog import.
- Imported two actual native desktop-generated static-chart analysis bundles from prior controls GUI smokes. Both raw mean 107.498544922 DN and Laplacian variance 3593.37979167 DN2 are equal; comparison passes the sample baseline-relative policy with zero degradation, not a claim of reaching target 128. Focus requested state changes from null to 5 while readback remains 5. Four raw/corrected PNGs are embedded.
- Sample SQLite: captures/tuning-demo/history.sqlite3; saved comparison 2; final report package: captures/tuning-demo/reports/report-h0_9d7fh. Programmatic HTML nesting/no-script/four embedded PNG checks passed; all 10 manifest-listed ZIP entries match SHA-256 and ZIP CRC check passes. Original native inputs are retained as BLOBs.
- Browser tool rejected file:// URLs by policy; no visual HTML rendering or final manual GUI interaction is claimed. No attempt to bypass that policy was made. Report structure, escaping and artifact integrity were checked programmatically.
- Independent review and follow-up fixed native unknown/mixed identity, temporal measurement-start/run provenance, abnormal supervisor outcome handling and clean invalid-input reporting. Reviewer found no remaining actionable code issue; documentation clarified analysis-PNG validation scope. Review was static; primary agent executed builds/tests/evidence checks.

## Remaining limits

- Scene/illumination control is caller acknowledgment, not automatic validation. Measurements remain decoded-image/application observations, not calibrated complete image quality or verified hardware behavior. Existing M1–M5 control/driver/timestamp/noise limitations remain.
- History requires explicit import; it runs as a synchronous Python companion outside the GUI process. Unknown-schema databases are rejected; no silent migration or background purge is installed. History grows with imports.
- Each file is capped at 16 MiB and selected import at 128 MiB/1024 files; output selects at most two runs. Pixel metrics are retained from native reports, not recomputed by Python. Diagnostic/reference PNGs are copied/hashed; only analysis raw/software-WB headers/geometry are checked by the importer.
- Confirmed-cause notes are user-recorded assertions requiring an artifact and verification text; the tool does not independently establish truth. Hashes check retained bytes, not authenticity. Files/export directories are not signed or crash-atomic; large/blocked filesystem work can be slow.
- Supervisor import requires a native report; a launch failure before native report creation remains in the original supervisor logs rather than SQLite history. Physical webcam tuning, hardware loss/frozen root causes and driver recovery remain unverified.
- No Linux/embedded/sensor-driver or multi-camera implementation was added. Milestone 7 is unapproved.

## Exact next task

Wait for user review of Tuning and Reporting. Apply requested fixes on codex/tuning-and-reporting. Merge/push Milestone 6 only after approval; do not start Milestone 7 without explicit authorization.

Investigation: docs/investigations/006-tuning-and-reporting.md.

## Historical Milestones 1–5 record

The following is the prior publication record; current state above takes precedence.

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
