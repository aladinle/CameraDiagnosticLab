# MC2 — Concurrent Capture — 2026-12-11

## Authorization and publication

The user passed MC1 review, approved its merge and authorized MC2 implementation on 2026-12-11. MC1 was committed as `03a729485097ac83ef63e9ebaae4ee7071680bd7`, fast-forward merged and pushed to GitHub main; remote HEAD was verified equal. No private captures/database were staged. The retained MC1 branch is `codex/camera-discovery-selection`.

MC2 is local on `codex/concurrent-camera-capture`; the user approved its publication and separately authorized MC3 on 2026-12-11. MC3 grid preview, MC4 persistent per-camera analysis, MC5 grouped diagnostics/reports, MC6 full hardware qualification and Milestone 8 sensor-driver changes are excluded.

## Delivered behavior

- CaptureGroup owns two fixed CaptureSession slots, reusing the existing per-source capture/processing workers, queue capacity three, immutable latest frame, stats, controls and run IDs. No new capture implementation or unbounded worker pool is introduced.
- Start/Stop per slot; Start All starts idle/error slots and preserves already-active streams. Stop All requests every slot before joining any. Group destruction also requests all cancellations before member destructors join. Start acceptance is asynchronous and is not a guarantee all cameras are healthy; each row reports its actual state/error.
- Source configuration changes require all slots terminal. Duplicate webcam identity/numeric endpoint and unidentified concurrent webcam requests are rejected. Empty selection clears prepared slots. Single numeric/path capture remains supported. Unchanged configuration preserves data/run counters; changed configuration clears retained data after terminal cleanup. Invalid new GUI configuration disables Start instead of silently launching old sources.
- Windows metadata selection remains MC1 identity-based. A second identified camera can be prepared in the second slot; no second physical camera was available for verification. Synthetic mode offers two clearly labeled simulation streams. Linux GUI retains manual single-source selection; Linux group contracts are headless-tested.
- GUI shows per-slot state/FPS/captured count/error and Inspect controls. Only one stream is analyzed/displayed at a time; other workers continue capturing. Background display-mailbox replacements are application consumer skips, not USB/transport loss. Grid preview and persistent per-camera analysis are deferred.
- Switching Inspect or changing prepared configuration clears detail ROI, frozen reference, software WB, noise token/scene acknowledgment and control-panel inputs. AnalysisRequest.context_id fences stale results and resets the worker's temporal state even when slot-local run/frame IDs collide. Controls continue to target the inspected CaptureSession only. A pending export retains its original immutable result; later focus changes do not relabel it.

## Backend race discovered during review

Pinned OpenCV4.12 `modules/videoio/src/cap_dshow.cpp` uses process-global `VideoCapture_DShow::g_VI` (near 3361). Open calls listDevices (near 3666), which writes static deviceNames; setup writes devicesFound and CAPTURE_MODE, while frame retrieval reads shared setup state. Independent application workers alone therefore did not make simultaneous DSHOW setup/read safe.

Windows WebcamSource now uses a process-wide C++17 shared_mutex: exclusive across OpenCV open/setup and explicit release/teardown; shared across read. Distinct camera reads can overlap, but lifecycle excludes all reads and other lifecycle calls. Per-index reservations under the exclusive lock reject duplicate Workbench opens, including requests through separate CaptureSessions. A failed duplicate does not erase the incumbent reservation; failed opens keep their reservation until worker cleanup. Explicit camera release/control teardown precede lease release. Existing source-worker COM ownership is retained. Auxiliary control interfaces do not use g_VI. No vendor code or dependency version was patched.

This is synchronization, not process fault isolation. A wedged read/setup/close can hold a lock and delay another camera's lifecycle/shutdown; shared_mutex fairness is not guaranteed. It only covers Workbench-owned DSHOW access, not other in-process OpenCV callers that bypass the guard. Synthetic sources do not use this lock. Returned errors and ordinary stop/restart are isolated at the session layer; indefinite driver calls, hard cancellation, automatic reconnect, USB bandwidth and synchronized exposure remain unproven.

## Executed verification

| Check | Observed result |
|---|---|
| Windows Release build | Passed for all targets after backend locking and opt-in mixed test additions. Later GUI-only invalid-configuration Start guard rebuilt successfully. |
| Windows full CTest | 9/9 passed, 22.63s: capture_group, camera_devices, core, pipeline, pipeline_soak, analysis, controls, diagnostics, tuning_reporting. |
| Linux headless build/full CTest | 11/11 passed, 20.35s, including prior V4L2 contracts/error integration. Windows backend locking is guarded out. Linux GUI/hardware were not executed. |
| Deterministic concurrent tests | Two labeled synthetic configurations; distinct identities/capacity/duplicate/unknown guards; one blocked read while peer advances and stops; open error and returned disconnect isolation; Stop/Restart one slot while peer advances; Start All leaves active run unchanged; immutable retained frame; per-slot queue bounds; 15 two-slot start/stop cycles. |
| Analysis context contract | Completed 32-frame noise in one context, then reused the same run/frame IDs/noise token in another context; result correctly restarted at one sample instead of reusing the old measurement. |
| Destructor follow-up | Added after the full suites: one slot blocks while destructor starts; peer releases before the gate is lifted, proving every stop is requested before joins. Windows focused capture_group CTest passed, 1.19s. Linux focused capture_group passed, 0.52s. |
| Actual webcam + simulated peer | Opt-in mode ran one GENERAL WEBCAM plus a static synthetic stream concurrently. Native duplicate webcam open was rejected. Synthetic peer was stopped/restarted while webcam advanced; both joined without errors. Final webcam run1 captured/processed 133; final simulated run2 captured/processed 151; queue peaks one, no processing drops. Counts for the restarted peer refer to its final run, not a total across restarts. |
| Native GUI: two simulated streams | Enabled simulation pair, Start All showed both Running near30fps. Kept slot1 reference; switched Inspect to slot2 while both advanced; Before/after correctly requested a new reference. Stopped slot2 while slot1 advanced; restarted slot2 without restarting slot1; Stop All stopped both. |
| Native GUI: real webcam | Changed stopped sources to Webcam, selected the one enumerated device, Start All produced real640x480 preview near22.5fps. Normal close while webcam active released the app; subsequent smoke launches completed. |
| Existing analyzer GUI smoke | Exit0: 64 renders,32 distinct frames, ROI/reference/32-frame noise/PNG/JSON and clean shutdown. |
| Existing controls GUI smoke | Exit0: simulated AE convergence, nine-position focus/readback restore, software WB/export and clean shutdown. This is not physical control verification. |
| Independent review | Found the DSHOW singleton race and reviewed the shared/exclusive locking/reservation correction. No remaining actionable code findings; final documentation/evidence follow-up complete with no remaining actionable code findings. Reviewer did not execute tests/UI/hardware. |

The later GUI-only guard disables starting a retained old configuration after a new invalid configuration and does not change tested core binaries. The added destructor case was run separately after the full suites. No blanket claim of two physical cameras, actual two-camera unplug/reorder, hardware synchronized capture, hardware soak/resource measurements, Linux camera success or indefinite stability is made.

## Evidence and reproduction

Private evidence remains ignored in `captures/mc2-validation/`:

- `mixed-pair-1/result.json`, `mixed.stdout.txt`, `mixed.stderr.txt`: real-webcam-plus-simulation workflow and explicit two_real_cameras_verified=false.
- `mixed-pair-1/real-webcam/capture-*/`: original real PNG/metadata.
- `mixed-pair-1/simulated-peer/capture-*/`: separately labeled synthetic PNG/metadata.
- `smoke-test.stdout.txt` / `.stderr.txt`, `controls-smoke-test.stdout.txt` / `.stderr.txt`: executed existing GUI smokes.
- `verification-summary.json`: primary-agent recorded suite/mixed/export summary; individual test logs live in build/Testing/Temporary and Linux native-cache Testing/Temporary. Later focused CTest overwrites the standard LastTest.log.

Routine deterministic checks do not touch a physical camera:

```powershell
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\camera_workbench.exe
```

Optional explicit Windows hardware check (ASCII output path; new directory under an existing parent; one webcam + one simulation; no control writes):

```powershell
.\build\Release\capture_group_tests.exe --webcam-and-synthetic captures/mc2-validation/new-mixed-pair
```

Use an external bounded subprocess timeout when supervising hardware; individual driver calls cannot be interrupted portably. CTest never supplies this flag. Failure can leave partial evidence; it must not be interpreted as a successful validation. The helper's bounded source/processing waits are for tests, not a guaranteed driver deadline.

For normal Windows use, select two distinct known cameras and Start All; check both actual states. Stop all before refreshing/changing selection. Inspect switches only the detail view. A physically different webcam/driver or USB arrangement requires new evidence. More cameras, process isolation and format/FPS/USB tuning are not introduced speculatively in MC2.
