# Milestones 1–7: real webcam validation — 2026-12-10

## Scope and environment

The user requested real-webcam testing of the existing M1–7 features, explicitly excluded M8, confirmed stable scene/illumination and performed USB unplug/replug on request. Changes were reviewed on `codex/real-webcam-validation`; the user passed review and approved merging/publishing the fixes and validation records to main on 2026-12-10. Private capture artifacts remain local.

Windows camera: GENERAL WEBCAM, USB VID_1B3F/PID_2247, Microsoft usbvideo/usbvideo.inf 10.0.26100.10248. Capture is OpenCV 4.12 CAP_DSHOW, 640×480. A device path was recorded locally; it is not a calibrated identity or permanent serial. The existing WSL Ubuntu environment has no `/dev/video*`; `usbipd` was not found on PATH. No USB forwarding, system privacy/security, driver configuration or sensor behavior was changed.

Camera access inside the agent sandbox initially failed. The same executable outside the sandbox captured successfully; that initial failure is not a claim that the webcam/driver was broken or that users must run the app as administrator. Build escalation also permits existing SDK registry discovery.

## Result matrix

| Milestone / function | Actual result | Evidence / qualification |
|---|---|---|
| M1 source selection, preview, Stop retaining image | Passed on Windows GUI | Selected Webcam/DirectShow index 0, saw live 640×480 preview (~22.5 capture fps), stopped at frame 134 retaining the image. |
| M1 PNG/metadata export | Passed with explicit writable directory | Default relative `captures` resolved under the GUI helper's launch directory and returned access denied. An absolute project directory succeeded. No default-directory behavior change was made. |
| M2 repeated lifecycle | Passed, finite check | Five 1.5-second observation cycles joined; observed 24/25/26/24/25 frames, queue peak one, no processing drops/failures. Stop/join approximately 267–290ms. |
| M2 real unplug / reopen | Passed for returned failure + fresh sessions | User physically unplugged USB; native diagnostic reported `Webcam returned no frame. Check connection and restart capture.`, joined workers, exited 1. User replugged; three fresh 3-second cycles passed. Not an automatic reconnect or same-session GUI restart test. |
| M2/M5 real soak | Passed, 30 seconds | 665 observed/captured/processed, zero processing drops/failures, queue peak one, max observed gap 50.5473ms, elapsed 30291.3627ms, stop/join 273.5151ms. No real-camera memory/handle sampling or indefinite-stability claim. |
| M3 histogram, brightness/clipping/sharpness, ROI | Passed on actual images | GUI drag ROI [188,121,304,220]; worker harness full frame and centered 320×240 ROI (76800 pixels). Metrics exported with no analysis errors. Algorithms separately retain deterministic tests. |
| M3 reference / immutable source / PNG roundtrip | Passed | GUI before/after rendered; harness retained a reference across newer frames and compared original pixels; exported PNG reopened pixel-exact. |
| M3 controlled temporal noise | Skipped on this hardware path | 32 newer frames were analyzed, but controlled noise was not requested because manual exposure could not be confirmed. Report samples=0/complete=false is unavailable, **not zero noise**. |
| M4 control discovery | Passed after COM fix | Exposure -13..-1, step 1, default/readback -4, auto=true. Gain/physical WB/focus GetRange unavailable/invalid through this adapter; not proof the physical camera lacks every such capability. |
| M4 physical manual exposure | Not confirmed | Set(-4,manual) and Set(-6,manual) accepted, but readback remained -4/auto=true. Original Set(-4,auto) accepted with matching mode/value. Do not infer shutter response. |
| M4 AE / focus sweep | Skipped | AE manual-readback prerequisite failed. Focus control unavailable through adapter. Existing simulated tests passed; these are not real-camera passes. |
| M4 software WB | Passed | GUI gains/derived image metrics and exported software_wb.png; harness gains B/G/R about 0.9672/1.0110/1.0236 on full frame. Raw pixels remain immutable. Not physical WB or ISP tuning. |
| M5 supervision / faults | Real nominal + disconnect observed | Supervisor retained config, stdout/stderr, active checkpoint, images and final report. Deliberate disconnect exit 1 is the correct diagnostic finding. Synthetic faults are only covered by labeled automated tests, never represented as real-camera faults. No actual frozen-stream/hung-driver experiment. |
| M6 SQLite / baseline / comparison / report | Passed with real evidence | Two analysis and two diagnostic runs archived. Observed comparison plus explicit lower-is-better mean policies: tolerance 1 DN => pass; tolerance 0 => regression. These intentionally chosen policies test reporting, not genuine camera degradation or tuning improvement. |
| M6 offline evidence integrity | Passed structurally | Three JSON/HTML/ZIP exports; ZIP CRC and every manifest SHA-256 matched, each had 10 hashed entries. HTML exists with embedded previews; visual browser rendering was not checked. |
| M7 Linux hardware / embedded | Blocked by environment; not executed | No WSL video node. Linux headless software build/tests passed; no Linux real-camera capture/control, GUI, ARM/CSI or USB forwarding validation. |

## Hardware-exposed bug and intervention

Initial successful capture had unknown identity/disabled controls with `Cannot initialize control COM apartment.` Inspection of pinned OpenCV `modules/videoio/src/cap_dshow.cpp` showed `VideoCapture_DShow` calls `CoInitialize(0)` (STA); the older MTA-oriented videoInput code nearby is commented out. The auxiliary adapter requested MTA and treated RPC_E_CHANGED_MODE as failure.

`ComApartment` now retries STA only after that mismatch, acquires one successful reference, and balances S_OK/S_FALSE with CoUninitialize. Interface members die before the guard; the capture worker retains ownership. Dedicated cold/MTA/pre-existing STA regression cases verify preservation and reference balance. A separate small correction quantizes accepted near-integer DirectShow requests before casting to long; a regression checks -5.99999999 maps to -6 rather than -5. Tests use `expect_near` because Windows headers define the `near` macro.

Post-fix discovery identified the actual camera and exposure range. Driver Set success still did not establish manual mode: repeated request/readback observations remained -4/auto=true. This could involve driver behavior or auxiliary-filter semantics; neither root cause was established. No undocumented control workaround or sensor change was attempted. Baseline decoded mean was 98.3471777344 DN; after the -6 request it was 98.4639453125 DN. Auto exposure and possible motion/internal ISP confound attribution. `physical_behavior_verified` remains false throughout.

The opt-in manual tool reuses existing capture/analysis/report APIs and preserves/restores exposure on success and ordinary exception paths. Two early attempts stopped at manual-mode mismatch and confirmed exception-path restoration. The final attempt records the mismatch, skips noise/AE, completes image checks and confirms original auto mode. Twelve newer observed frames are only a settling heuristic. A backend hang/external kill can prevent restoration. The helper is scoped to ASCII Windows output paths; arbitrary Unicode-path handling is not verified.

## Executed verification

- Windows Release build succeeded. CTest **7/7**, 21.55s, including actual compiled COM and near-grid regressions. `build/Testing/Temporary/LastTest.log` retains test output. An earlier test against an old binary after a failed build is not counted.
- Existing Linux-native headless build succeeded. CTest **9/9**, 19.74s. `/home/trung_le/.cache/camera-workbench-m7-01a18e05/Testing/Temporary/LastTest.log` retains output. The encompassing PowerShell command returned 1 because the final `Get-Command usbipd` found nothing; CMake and all CTest cases succeeded.
- Interactive Windows GUI actions and actual webcam observations are recorded above. GUI was closed before rebuild; real-camera sessions ran serially.
- Independent static review checked COM ownership, quantization, validation cleanup/skip guards and evidence claims. No remaining actionable correctness or evidence-classification finding was reported. The reviewer did not execute hardware tests.
- No new third-party dependencies. No user changes were overwritten. Private evidence stays under ignored captures; no upload/publication performed.

## Local evidence index

All paths below are repository-relative, under ignored `captures/real-webcam/`. File numeric timestamps are artifact identifiers produced by the host; the session date here follows the user's client date.

| Path | Contents |
|---|---|
| `baseline/session-q6qjn7zd` | Sandbox open failure; not a hardware verdict. |
| `baseline-unsandboxed/session-kulqrb_5` | First successful capture, 55 observed frames; pre-fix controls disabled. |
| `lifecycle/session-7y7issdy` | Five actual start/stop cycles. |
| `controls-discovery/session-r6gol8mb` | Post-COM-fix known identity and exposure capabilities. |
| `gui/capture-1796961554950968-0` | Actual GUI-exported raw/reference/software-WB PNG, metadata/analysis JSON. |
| `analysis-controls/attempt-1`, `attempt-2` | Early manual-mode mismatch failures and restoration logs. |
| `analysis-controls/attempt-3` | Final baseline/ROI/reference/WB/darker/restored exports and validation.txt. |
| `analysis-controls/stdout-3.txt` | Explicit exposure request/acceptance/value/mode evidence. |
| `soak/session-ygkrgwbh` | 30-second real-camera supervisor/native report. |
| `disconnect/session-7eqotr_v` | User USB unplug, expected diagnostic error/cleanup, no injected fault. |
| `reconnect/session-fblmjngq` | Three successful fresh sessions after user USB replug. |
| `history.sqlite3` | Retained image and diagnostic evidence, findings/baselines/comparisons. |
| `reports/report-_72yi7o2` | Observed real-data comparison, report.html/report.json/manifest.json/investigation.zip. |
| `reports/report-9pbx6mqb`, `reports/report-xhd4iqzg` | Explicit policy comparison exports; see their JSON for status. |
| `history-validation.json`, `policy-validation.json`, `summary-numbers.json` | Machine-readable import/comparison/hash/stat summaries. |

## Reproduction (manual hardware, not unattended CTest)

From the repository root in PowerShell, with camera 0 available, stable scene/illumination acknowledged, and an existing `captures/real-webcam` parent:

```powershell
cmake -S . -B build -DWORKBENCH_BUILD_HARDWARE_VALIDATION=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\webcam_validation.exe --fixed-scene-confirmed 0 captures/real-webcam/new-validation
```

Use a new ASCII output directory each run. The tool writes exposure and attempts restoration; keep its console/logs and use an external bounded subprocess when supervising. Never run it concurrently with another camera consumer. `PASS: workflow completed` describes execution, not unsupported/skipped hardware functions. The original auto-mode restoration was confirmed in this session; physical exposure remains unverified. Normal app launches should use a writable output directory, preferably an absolute path if the launcher working directory is unknown.

Further checks require actual manual-capable control behavior, Linux device availability and suitable embedded hardware. Milestone 8 remains unapproved and outside this validation.
