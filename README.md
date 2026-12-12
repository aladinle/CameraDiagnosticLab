# Camera Diagnostics and Image Tuning Workbench

A C++17 desktop camera learning lab. Milestones 1–4 provide deterministic 640x480 synthetic video, optional webcam preview, start/stop, a bounded three-frame processing queue, application drop/timing indicators, measured capture FPS, and PNG stills with source metadata, ROI image metrics, before/after comparison, controlled temporal variation measurements, discovered camera controls, and labeled basic 3A experiments. Milestone 5 adds a headless diagnostics executable and Python standard-library supervisor. Milestone 6 adds a SQLite history/baseline/reporting companion using Python's bundled sqlite3. Milestone 7 adds explicit Linux V4L2 capture/control support and a small C probe, verified headlessly in Ubuntu WSL2. No Qt, new hardware, pip packages or separate SQLite installation required.

## Windows prerequisites

Install Python 3.8+ with SQLite 3.24+ for CTest, diagnostic supervision and tuning history (verified here with 3.11), Visual Studio C++ desktop workload with Windows SDK, Git, CMake 4.3.0 for the VS 2026 commands below, and vcpkg (the project itself requires CMake >=3.24 with a compatible generator). This session found CMake 4.3.0, VS 2022/MSVC 19.44 and VS 2026/MSVC 19.51, Python 3.11; vcpkg selected VS 2026 for dependencies. The verified application build uses that same VS 2026 generator. Use a vcpkg path without spaces (here C:\vcpkg); see investigation below.

## Reproducible PowerShell commands

Run from the repository root. Dependency versions are pinned by vcpkg.json's baseline. First build downloads/compiles dependencies and can take several minutes. vcpkg uses its normal download/tool and binary caches; library/build outputs below stay in the project.

```powershell
Set-Location 'D:\Self Projects\C++ Apps\Camera Diagnostics and Image Tuning Workbench'
$env:VCPKG_ROOT = 'C:\vcpkg'
& "$env:VCPKG_ROOT\vcpkg.exe" install --triplet x64-windows --x-install-root="$PWD/vcpkg_installed" --x-buildtrees-root="$PWD/.deps/buildtrees" --x-packages-root="$PWD/.deps/packages"
if ($LASTEXITCODE -ne 0) { throw 'Dependency installation failed' }
cmake -S . -B build -G 'Visual Studio 18 2026' -A x64 "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" "-DVCPKG_INSTALLED_DIR=$PWD/vcpkg_installed" -DVCPKG_MANIFEST_INSTALL=OFF
if ($LASTEXITCODE -ne 0) { throw 'Configuration failed' }
cmake --build build --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
ctest --test-dir build -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
.\build\Release\camera_workbench.exe
```

For VS 2022 use a fresh build folder and generator `Visual Studio 17 2022`; that combination has not been verified here. Do not change generators inside an existing build folder. vcpkg manifest mode is still used for the explicit install; `VCPKG_MANIFEST_INSTALL=OFF` only prevents CMake repeating that step. On a new machine clone microsoft/vcpkg into C:\vcpkg and run its bootstrap-vcpkg.bat first. The baseline in the manifest must exist in that checkout.

Optional real-window analyzer smoke test (starts static synthetic noise, analyzes a 128x128 ROI, keeps a reference, collects 32 distinct observed frames, exports PNG/JSON, then closes):
```powershell
.\build\Release\camera_workbench.exe --smoke-test
```
Headless-only build: append `-DWORKBENCH_BUILD_GUI=OFF` to configure in a separate build directory. Core CTest needs no OpenGL context or camera. vcpkg copies runtime DLLs beside the executables during the build.

## Using the viewer and Image Quality Analyzer

Select Synthetic and a scene, then use Start All or the Start button for a slot. Moving color bars reset deterministically on restart. Static gray + simulated noise produces independent seeded Gaussian samples around code value 128, with sigma 0..32 DN and seed 12345. No changing text overlay is placed inside this measurement scene. Stop retains the last image, labeled as such. Source selection is disabled until capture stops. Windows webcam uses the MC1 DirectShow device list: choose Webcam, check up to two identified devices, then use Start All or the Start button for a slot. Selected devices capture independently; Grid shows both previews and Inspect details opens one analysis panel. Refresh follows device identity across index changes; unknown/ambiguous devices are disabled. Stop all streams before changing the selection. Discovery does not start in Synthetic mode. Linux uses explicit CAP_V4L2 with a numeric /dev/videoN index or a supplied /dev path (headless build verified). Its controls require successful native discovery; physical stream response is unverified. Camera resolution is backend-selected and shown from actual frames.

Enter a UTF-8 output directory (relative paths use the process working directory), then Export PNG + metrics JSON. The save runs asynchronously; one save may be pending. Each capture gets a unique subdirectory containing `frame.png`, `metadata.json`, `analysis.json`, and `reference.png` when a reference exists. PNG uses original-resolution BGR pixels, independent of preview scaling. Metadata identifies synthetic/webcam, no injected faults, frame ID, dimensions, run ID, monotonic read/enqueue/processing times, timestamp meaning, and save wall-clock time. Monotonic values are meaningful within a running system and are not calendar timestamps. Output directory is editable per run; no settings database yet.

## Image measurements

The left panel reports the analyzed run/frame and ROI, a 256-bin grayscale histogram, mean/min/max/population spatial standard deviation, inclusive shadow <=5 and highlight >=250 percentages, and Laplacian variance. These are 8-bit OpenCV grayscale code-value measurements, not linear luminance or per-color-channel saturation detection. High Laplacian variance can result from detail OR noise; it is not a universal quality score.

Enable Use ROI and enter x/y/width/height, or drag on the Current preview. Input boxes clamp to the frame; core functions strictly reject invalid rectangles. Cyan outlines the ROI actually measured; orange indicates a requested selection while the worker catches up. The displayed frame, metrics and exported report belong to the same completed analysis request. ROI changes also recalculate a stopped frame.

Keep as before retains one immutable reference. The Before / after tab shows reference/current images side by side; both metric sets use the same requested ROI. Mean/sharpness deltas appear when geometry matches. Matching geometry is not proof of identical scene or settings: hold illumination, viewpoint, camera controls, and ROI fixed when making comparisons. Clear before releases the selected reference after pending analysis/report work finishes.

To measure controlled temporal variation:
1. Choose Static gray + simulated noise and Start, or use a physically fixed webcam scene with stable settings.
2. Scroll the left panel to Controlled temporal variation. Confirm Scene and camera settings held fixed; this records your acknowledgment, not an automatic verification.
3. Measure 32 observed frames. The worker computes per-pixel temporal sample variance, then reports the square root of its spatial average. Duplicate frame IDs do not count again. ROI, resolution or run changes cancel the measurement. Collection requires distinct frames and pauses if no new analysis frames arrive.
4. Export after completion. For synthetic sigma 8 DN, expect approximately 8 DN temporal RMS (quantization/clipping can affect agreement). With sigma zero the scene is constant and temporal RMS is zero.

Scene motion, flicker, auto-exposure/white-balance changes, compression, and temporal denoising all affect this statistic. It is not an isolated sensor-noise characterization. Moving-bars synthetic input is disabled for the controlled noise button. Histograms are counts; display requests may be skipped while busy without changing the definition of the sampled frames.

`analysis.json` exports source/scene settings actually applied, run/frame identity, ROI, all histogram bins/metrics, reference metrics and geometry checks/deltas, temporal sample span/result/errors, user acknowledgment and limitations. Webcam synthetic settings are null; moving-bars noise sigma/seed are null because they are unused. The bundle contains the analyzed original-resolution pixels, not a screenshot. Analysis errors do not stop capture. See docs/metrics.md for exact formulas and assumptions.

## Camera controls and basic 3A

Start Synthetic, preferably Static focus chart, then expand Camera controls and basic 3A in the left panel. Scroll within that panel to reach all controls and experiments. Exposure/gain/WB/focus have separate requested values, backend readback/mode, setter acceptance, range/step, units, and availability reasons. The synthetic model is labeled SIMULATED; backend auto is disabled there. Physical behavior always remains NOT VERIFIED.

For webcam, discovery uses DirectShow GetRange/Get on an auxiliary control filter selected by unique DevicePath. Missing/changed identity or unsupported metadata disables controls. This is not the same filter instance as OpenCV's active capture graph: a successful write/readback does not prove the live stream or lens changed. Units and driver limitations are detailed in docs/controls.md. No webcam control or lens behavior has been verified in this environment.

Apply sends a request to the capture worker; it never calls a driver from the UI. Values must be finite, inside the discovered range and on its step grid. The command queue holds eight entries and rejects new requests when full. A bounded 120-entry history and plots show requests, observed brightness, focus scores and convergence evidence.

Confirm a fixed scene/settings before Start AE feedback experiment or Start focus scoring sweep. AE changes manual log2 exposure from decoded-image brightness feedback, with target tolerance, range/step, iteration and observation limits; it leaves the final manual value/mode. The focus sweep samples up to nine positions, reports scene-dependent scores and attempts to restore the initial setting/mode. Restore setter success and matching readback are separate from physical verification. Do not treat either experiment as validated camera tuning or physical autofocus.

Software WB / gray-world is a separate checkbox. It computes channel gains on the chosen ROI and creates a post-capture image; raw capture stays intact. Open the Software WB tab to compare raw/corrected images. Exports add software_wb.png, gains, corrected metrics, and separately timed control/reference/session evidence. This is not ISP tuning or a physical white-balance request. An active temporal-noise measurement cancels when control revision/readback changes.

Hardware-free real-window controls smoke (simulated AE, focus scoring/restore, software WB, export, then clean close):
```powershell
.\build\Release\camera_workbench.exe --controls-smoke-test
```

## Pipeline diagnostics and tests

Capture, RGB preparation, image analysis, and graphics use separate threads. The executables set OpenCV to one internal thread at startup, so image operations stay within the application workers rather than starting nested processing pools. The capture-to-processing FIFO holds three waiting frames and drops the oldest waiting frame on overflow. A latest-frame mailbox feeds the UI. Counters distinguish processing overflow, mailbox replacements before UI pickup, and stop/error discards. Hardware and transport losses are unknown. Per-run IDs and steady-clock timestamps reset/group frames when restarting.

Timing shows queue residence, RGB preparation plus optional control feedback, read-to-processed, and read-to-CPU-display-submission latency. The last includes copy/queue/processing/UI work but excludes swap, compositor, scanout, and exposure. Values are latest samples; see docs/architecture.md for exact definitions and accounting. On a returned capture error, check/reconnect the source and use that slot's Start to reopen it. DevicePath is recorded for control identity checks; Windows identity-checked selection is available; automatic reconnect is not implemented.

Windows CTest runs seven cases (Linux adds two V4L2/backend cases): core checks; deterministic pipeline overflow/stop/recovery/failure checks; a five-second warmed synthetic resource soak; exact image metrics, ROI, temporal controls, worker recovery, comparison and export tests; and control validation, software WB, AE, focus restoration, command/history bounds and worker-affinity tests; plus end-to-end diagnostic fault/recovery/evidence/Unicode/watchdog tests and transactional SQLite/baseline/HTML/ZIP/provenance tests. No camera or graphics context is needed by those tests. The soak samples Windows private bytes and process handles, asserts queue bounds and frame accounting, and cycles source/worker lifetimes. A bounded sample is not proof of indefinite hardware stability.

For a longer local test (test executable only; allowed duration 1–600 seconds):
```powershell
.\build\Release\pipeline_tests.exe --soak-seconds 30
```

## Troubleshooting and limits

- Cannot open webcam: check the index, connection, other camera applications, and Windows camera permissions yourself. No permission settings are changed by this app.
- OpenGL 3.3 required; remote/headless desktops may not support it. Initialization errors go to stderr.
- Stop is asynchronous; closing waits for the driver to return and a pending save to finish. OpenCV DirectShow open/read calls have no portable cancellation deadline. A wedged driver can delay shutdown; hardware shutdown/recovery is unverified. Never detach a worker accessing destroyed objects.
- PNG save errors appear in the viewer. Choose a writable directory; long paths and disk-full behavior depend on Windows/filesystem configuration.
- Full manifest dependency licenses are under vcpkg_installed/x64-windows/share. Do not redistribute only this README as license compliance.
- OpenCV pkg-config failure with a download path containing spaces: use vcpkg's standard C:\vcpkg\downloads cache. See docs/investigations/001-dependency-setup.md.

See docs/architecture.md, docs/learning.md, docs/roadmap.md, and docs/progress.md. Tuning and Reporting (Milestone 6) requires review approval; no background continuation is scheduled.

## Automated Diagnostics (headless)

Build also produces `camera_diagnostics.exe`, with no GLFW/ImGui/OpenGL dependency. It reuses the capture/processing pipeline and can run while the desktop app is closed. Python 3.8+ supplies a process watchdog, JSON configuration and reproducible stdout/stderr logs; no pip install is needed.

```powershell
# Three start/stop cycles; exits 0 if all checks pass.
python scripts/run_diagnostics.py --config configs/diagnostics-healthy.json --timeout 15
# Six 5-second cycles; configurable soak, 30 seconds of observation.
python scripts/run_diagnostics.py --config configs/diagnostics-soak.json --timeout 45
# Deliberate simulated read failure then clean restart: expected exit 1, even if recovery passes.
python scripts/run_diagnostics.py --config configs/diagnostics-recovery.json --timeout 10
# Native CLI help; use the Python wrapper when a hard process deadline is required.
.\build\Release\camera_diagnostics.exe --help
```

Results are under `captures/diagnostics/session-*/`: `supervisor.json`, `stdout.log`, `stderr.log`, and a unique native `diagnostic-*/report.json` with selected PNGs. Exit codes: 0 pass, 1 observed diagnostic finding, 2 invalid configuration/I/O/launch error, 3 supervisor timeout. A timeout kills/reaps the child process and preserves available evidence; this is not a hardware-driver reset or proof of graceful driver shutdown. A failed original run remains failed after a successful recovery.

Missing/delayed checks describe processed-frame observations/read-completion gaps, not measured sensor/transport losses. Frozen checks count near-identical BGR frames; they only raise a suspicion when `expect_motion` is explicitly true. A static scene can be correctly identical. All faults are synthetic-only, scheduled by zero-based read attempt, and labeled in reports. Fault injection is confined to the headless diagnostic path; the desktop app has no fault toggle.

See [diagnostics guide](docs/diagnostics.md) for all options, Python import usage, thresholds, limitations and failure evidence. Tuning and Reporting is implemented as the companion workflow below; Linux backend deployment is described below; Milestone 8 awaits approval and suitable hardware.

## Tuning history, baselines and reporting

The GUI's Export PNG + metrics JSON and the headless diagnostic bundles feed a Python/SQLite reporting companion. Native capture/graphics are unchanged; history is accessed through the CLI. No external database service or pip package is needed.

```powershell
python scripts/tuning_reports.py --help
# Replace these paths with two actual completed GUI exports; keep scene/lighting/ROI controlled.
python scripts/tuning_reports.py import 'captures/before/analysis.json' --label 'Baseline' --context 'chart-fixture-01' --controlled
python scripts/tuning_reports.py import 'captures/after/analysis.json' --label 'Candidate' --context 'chart-fixture-01' --controlled
python scripts/tuning_reports.py list
# Use the run IDs printed by import/list, replacing BASE_RUN_ID and CANDIDATE_RUN_ID.
python scripts/tuning_reports.py baseline chart-v1 BASE_RUN_ID
python scripts/tuning_reports.py compare chart-v1 CANDIDATE_RUN_ID --policy configs/tuning-policy-image.json
# Use the returned COMPARISON_ID; output contains report.json/report.html/manifest.json/investigation.zip.
python scripts/tuning_reports.py export --comparison COMPARISON_ID
```

Default database: captures/history.sqlite3. Evidence bytes are archived transactionally with hashes; moving the original bundle does not break stored history. Compare checks source/device/context/geometry/ROI/protocol and records parameter changes. Unknown/mixed webcam identities and incomplete evidence cannot be baselines. Temporal noise uses its original measurement-start controls. Regression policies are explicit, with no universal image-quality verdict. Compare exits 1 for regression, 3 for blocked evaluation; missing policy gives measurements only. Notes distinguish observations, hypotheses and user-recorded confirmations.

See [Tuning and Reporting guide](docs/tuning-and-reporting.md) for the complete PowerShell workflow, SQLite schema/limits, diagnostic imports, policy definitions and investigation annotations. HTML is offline with embedded images; visual rendering was not verified because the tool browser blocked file URLs. Structure, escaping, embedded PNGs and ZIP CRC/hashes were checked. Milestone 6 is accepted/published; Milestone 7 is accepted and published.

## Linux / embedded headless backend

Verified in the existing Ubuntu 24.04.4 WSL2 environment with GCC 13.3, OpenCV 4.6 component packages and no /dev/video* node. Linux tests use synthetic data and labeled simulated ioctl responses plus actual missing/non-video-node errors. Physical capture/control/lens behavior, Linux GUI rendering and ARM board operation remain unverified.

From Linux at the repository root:
```bash
sudo apt-get install --no-install-recommends gcc g++ make cmake python3 libopencv-core-dev libopencv-imgproc-dev libopencv-imgcodecs-dev libopencv-videoio-dev
build="$HOME/.cache/camera-workbench-build"
cmake -S . -B "$build" -DWORKBENCH_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --parallel 4
ctest --test-dir "$build" --output-on-failure
python3 scripts/run_diagnostics.py --exe "$build/camera_diagnostics" --config configs/diagnostics-healthy.json --timeout 15
"$build/v4l2_probe" --device /dev/video0
```

Probe is read-only unless explicitly given --set NAME INTEGER. Optional --v4l2-probe on the Python supervisor retains C probe output with the native diagnostic session; supervised history import archives those artifacts. configs/diagnostics-linux-webcam.json selects /dev/video0 and intentionally reports unavailable-device errors until an actual supported video node exists. The app does not configure WSL USB forwarding, permissions or kernel drivers.

Only video-node-centric single-planar VIDEO_CAPTURE + STREAMING is supported; metadata, multi-planar-only and MC-centric nodes need another pipeline. Linux exposure is linear 100-microsecond units, so the existing log2 AE experiment is disabled for that control. Requested/setter/readback/physical evidence remain separate. See [Linux deployment and control guide](docs/linux-backend.md) for exact WSL PowerShell commands, C utility units/flags, hardware requirements and troubleshooting. Linux soak checks lifecycle/accounting; it does not sample Linux memory/fd stability. Milestone 8 requires review approval, suitable hardware and a separate sensor-driver plan.

## Camera discovery and selection (MC1)

Windows metadata-only listing (no capture stream or control writes):
```powershell
.\build\Release\camera_diagnostics.exe --list-cameras
```
The standalone command prints UTF-8 JSON with a complete/error flag and each device's current index, friendly name, identity and selectability. A successful empty list is distinct from an enumeration failure. Do not combine this mode with capture arguments. Device identifiers are opaque local identifiers; avoid publishing them unnecessarily. Names may repeat; selection uses identity, not display name or a retained index. Up to two devices may be selected; MC2 Start All opens the prepared slots, and Inspect selects the detail view. A full refresh clears missing/ambiguous choices rather than silently selecting another camera.

Automatic listing in MC1 is Windows-only. Linux manual index/path capture is unchanged; its --list-cameras returns structured unsupported status/exit 2. Enumeration and capture backend calls may block; an external process watchdog is needed for a hard CLI deadline. The GUI remains responsive while listing and waits for pending discovery before exit; a wedged enumeration cannot be portably canceled. Capture pre/post mapping checks are not atomic stream binding or physical-continuity proof. See docs/investigations/009-camera-discovery-selection.md. MC1 identification is now used by MC2 concurrent capture. Milestone 8 remains excluded.

## Concurrent capture (MC2)

On Windows choose Webcam and select up to two known devices. Start All starts idle/error slots, preserving streams already running. Each slot has its own Start/Stop, state, FPS, captured count, errors, queues and run IDs. Stop All requests cancellation for every slot before waiting for cleanup. Source/selection changes require every stream to stop. A normal returned read/open error affects its slot; inspect the other slot's actual status independently. Start acceptance does not prove both cameras started successfully.

Inspect switches the detail view while capture and analysis continue independently for both visible-window sources. MC4 retains each camera's ROI/reference/software WB/noise and control drafts when switching Inspect. Session/context/run checks prevent stale or peer results even when local run/frame IDs match. MC3 Grid shows every prepared stream. Export still saves the completed focused analysis; an already-running save retains its original immutable frame/metadata. No broadcast camera controls are added.

For camera-free practice select Synthetic and enable Two synthetic streams (simulation). The GUI labels both as simulated. Linux retains manual single-camera selection; its headless group contracts are tested but two-camera Linux hardware and GUI are not verified.

The pinned OpenCV DirectShow backend shares process-global mutable setup state. Workbench serializes open/setup/release against shared frame reads; distinct reads can overlap. A blocked DSHOW call can delay another camera's open/close; lock fairness and hard shutdown deadlines are not guaranteed. The guard covers Workbench-owned sources, not external in-process OpenCV use that bypasses it. Actual two-physical-camera/USB throughput remains unverified on this one-webcam machine. See docs/investigations/010-concurrent-capture.md. MC3 adds the Grid viewer below; MC4 adds per-camera analysis below; MC5/group reports, MC6 hardware qualification and Milestone 8 remain deferred.

## Multi-camera viewer (MC3)

Grid is the normal default. Choose sources while stopped, then Start All or a card's Start. Each card owns its raw preview and displays per-source state, FPS, dimensions/frame ID, bounded queue stats, processing drops, consumer skips, CPU timings and errors. Stop retains and labels the last frame. Inspect details opens the existing analysis view for that slot; Grid returns to the overview. Controls and exports remain tied to completed detail analysis, not a mosaic screenshot. Source setup is hidden while captures run; Stop All makes it editable again.

Two cards are side by side when there is room and stack in one scrollable column at smaller widths. Images preserve source aspect ratio. A clipped/offscreen image does not count as submitted to the display. Display timing ends at CPU render submission; no scanout or synchronized-exposure claim is made. Missing timing samples are shown as unavailable rather than measured zero. Frame/texture caches are bounded by the two capture slots; all OpenGL work remains on the UI/context thread.

Optional actual-window checks (not CTest):
```powershell
.\build\Release\camera_workbench.exe --grid-smoke-test
.\build\Release\camera_workbench.exe --grid-narrow-smoke-test
.\build\Release\camera_workbench.exe --grid-error-smoke-test
```
These use labeled synthetic sources; the error smoke explicitly injects a synthetic read fault. The narrow smoke requests a smaller width/taller window and scrolls between stacked cards. Each checks actual per-slot image submissions, independent stop/restart or error recovery, correct Details context/export and clean shutdown. `--grid-webcam-smoke-test` is a separate opt-in Windows hardware check: one discovered real webcam plus one labeled synthetic peer, never two real cameras; no control writes. Use a bounded external process watchdog. All smoke artifacts stay in local captures/. See docs/investigations/011-multi-camera-viewer.md for executed results and limitations.

## Per-camera analysis and controls (MC4)

Each of the two prepared capture slots has its own analyzer, ROI/histogram/brightness/clipping/sharpness, frozen reference, software white balance, static-scene acknowledgment, temporal-noise collection and control input/history/experiment state. Inspect and Grid/Details changes preserve these settings. A noise collection continues while the other camera is inspected. Both analyzer queues are bounded to one pending request plus one in-flight operation; frame observations may skip IDs. Capture continues while minimized, but new analysis observations/requests pause until visible again.

Controls only go to the inspected camera through a session-owner check; unsupported properties remain disabled according to that camera's discovery. Unsent control drafts and AE targets are separate. Accepted setters/readback still do not establish physical response. No broadcast Apply or automatic simultaneous 3A is added; start an experiment separately on a supported camera. Synthetic controls/noise are labeled simulations.

A same-source restart preserves ROI, software WB and its immutable reference but clears old noise and fixed-scene acknowledgment. Reconfirm scene/settings and explicitly start a new measurement. Geometry changes clamp ROI to the current image; reference errors or mismatched geometry remain visible. Reassigned/deselected source bindings reset affected workspaces, including unsent control drafts. Preferences are in-memory for the current slot/source binding, not a device-identity migration system or settings database across app restarts/index/config changes.

Export still has one global pending save. It captures the chosen camera's completed immutable result and identifies originating slot/run in the message; switching Inspect during save cannot change that result. JSON adds capture_session_id for application ownership (0 for manually constructed/unassigned frames). It is only unique within a process, is not a physical device serial, and is not used as a SQLite baseline identity. Group reports/history remain MC5.

Optional actual-window validation:
```powershell
.\build\Release\camera_workbench.exe --per-camera-smoke-test
.\build\Release\camera_workbench.exe --per-camera-webcam-smoke-test
```
The first uses two synthetic cameras with distinct controls/ROIs/WB/reference and 32 samples each. The second uses one actual Windows webcam plus a synthetic peer; real control writes and controlled webcam noise are skipped because manual mode is unconfirmed on the available driver. Both test Inspect persistence, wrong-camera rejection, restart isolation, exports and cleanup. They do not qualify two physical cameras or calibrated controls. Use an external watchdog for backend hangs. See docs/investigations/012-per-camera-analysis-controls.md.
