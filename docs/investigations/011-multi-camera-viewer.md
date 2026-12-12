# MC3 — Multi-Camera Viewer — 2026-12-11

## Authorization and publication

The user approved MC2 publication and requested MC3 implementation. MC2 was committed as `f7d09264d7f83e0c7acdc70d6bc22faf22ea2c31`, fast-forward merged/pushed to GitHub main, and remote HEAD verified equal. Private captures were not staged. Its development branch is retained.

MC3 is local on `codex/multi-camera-viewer`; the user approved publication and separately authorized MC4 on 2026-12-11. This stage adds grid viewing and per-source operational diagnostics. MC4 persistent per-camera analysis, MC5 group evidence/reporting, MC6 full hardware qualification and Milestone 8 sensor-driver work remain excluded.

## Delivered behavior

- Grid is the normal default. One or two cards show immutable raw worker-produced RGB, aspect-preserving fit, source/simulation label, dimensions/frame ID, actual state/FPS/captured/processed counters, queue/processing drops/consumer skips, CPU timings and source errors. Missing timing samples are unavailable rather than measured zero. Stopped/error slots retain a labeled last image when one exists.
- Each card has Start/Stop and Inspect details. Grid/Details mode controls stay near global Start All/Stop All. Details reuses the existing focused analyzer/control workspace and MC2 context fence. Switching modes does not restart capture; switching detail focus still clears transient ROI/reference/WB/noise/control inputs.
- Source setup remains editable while all slots are terminal and is omitted while any stream runs, making preview space available. It reappears after Stop All. Configuration/discovery errors retain their existing Start guards.
- Cards use two columns when the available width permits and stack in one scrollable column otherwise. Diagnostic lines wrap; minimum card height preserves a usable scrollable region. Positive image extents preserve original aspect rather than stretching to the card.
- Fixed arrays bound current/last-uploaded frames and textures to two slots. All OpenGL calls/destruction remain on the main/context thread. Grid acquires each visible-window slot once per UI iteration, uploads only new pointers and records actual image submissions on the corresponding session. Details acquires its focus only.
- Generation/run checks and a fresh-grid-acquisition flag suppress an old image after reconfiguration, restart or a mode transition. A clipped/offscreen image is not counted as displayed. Nonpositive framebuffer size or minimized/closing windows suppress submission accounting. Minimized windows skip acquisition/grid uploads and further analyzer requests; a pending old detail result may still cause the pre-existing detail-texture upload.

No capture/backend/control/report schema or queue policy changed in MC3. MC2 DirectShow shared-state locking and cross-camera blocking limits remain. Read-completion/application timestamps do not establish simultaneous exposures, USB loss, calibrated latency or hardware fault isolation.

## Verification actually executed

| Check | Observed result |
|---|---|
| Windows Release build | All targets passed initially; final GUI rebuilt after wrapping, timing labels, view-control placement, hidden-window guard and synthetic-fault labels. |
| Windows headless CTest | 9/9 passed,22.43s. MC3 does not change the headless/core translation units. Later changes only affect the GUI and were verified by GUI smokes. |
| Two-synthetic grid smoke | Exit0; initial unique CPU display submissions9/8. Stops/restarts slot1 while slot2 advances, verifies restart run ID, opens correct FocusChart Details context, exports and joins cleanly. |
| Single-column grid smoke | Requests820x1000; verifies columns=1 with two slots; scrolls between cards; initial submissions16/8; same lifecycle/context/export/close checks passed. OS may constrain requested dimensions; no exact final native-size claim. |
| Synthetic error/recovery grid smoke | Exit0; initial submissions9/9. Explicit diagnostic wrapper injects a synthetic read error at attempt10 in slot1/run1, waits for Error plus retained image while peer displays, restarts only that slot and verifies Details/export/cleanup. Test-mode banner identifies injection; Details does not falsely label the affected run as fault-free. No physical disconnect was performed. |
| Actual webcam + synthetic grid smoke | Exit0; initial submissions8/24 from one actual discovered Windows webcam and a labeled synthetic FocusChart peer. Actual camera is stopped/restarted while peer advances; both render/clean up. This is not two real cameras or visual calibration of the real image. No camera control writes. |
| Existing analyzer GUI smoke | Exit0; latest six-mode pass:65 renders/32 distinct frames, ROI/reference/32-frame temporal variation/PNG/JSON/clean shutdown. |
| Existing controls GUI smoke | Exit0; simulated AE convergence, nine-position focus/readback restoration, software WB/JSON/PNG/clean shutdown. Not physical camera control verification. |
| Native visual inspection | Normal default grid, two clearly labeled synthetic previews side by side with preserved4:3 geometry, diagnostic readability, stopped card retaining frame2748 while peer advances, Inspect details routing to slot2 and close with a running peer. Native resize gestures did not establish a changed window size; one-column layout was verified by the dedicated smoke instead. |
| Minimize guard | Source/code review verifies visibility gates; no separate native minimize/restore experiment was executed. |
| Linux | No MC3 Linux GUI build/run. MC3 changes only the GUI file/docs; Linux headless code is unchanged and its prior MC2 evidence is not relabeled as a fresh MC3 run. |
| Independent review | Reviewed bounded ownership, per-slot accounting, generation/run/transition guards, fault labels and responsive layout. Final code/documentation follow-up complete with no remaining actionable findings. Reviewer did not execute tests/UI/hardware. |

The initial single-column smoke timed out because it required an offscreen card to increment display submissions. This was a test assumption error, not a reason to count hidden images as rendered. The corrected smoke explicitly scrolls to the other card. Its first failure stderr is preserved separately; the corrected run passes.

Only one physical webcam is available. Two actual-camera preview, actual two-camera disconnect/reorder, USB throughput, long-duration hardware resource soak, synchronized exposure, physical controls, Linux GUI/ARM and wedged-driver shutdown remain unverified. Application consumer skips do not prove transport loss. Submission timing excludes swap/compositor/scanout. Finite smoke checks are not indefinite stability evidence.

## Evidence and reproduction

Private logs remain ignored under `captures/mc3-validation/`:

- `smoke-manifest.json`: latest six-mode executed checks, exit codes/log names/new detail exports.
- `grid-smoke-test.stdout.txt`, `grid-narrow-smoke-test.stdout.txt`, `grid-error-smoke-test.stdout.txt`, `grid-webcam-smoke-test.stdout.txt` and corresponding stderr: actual pass output. The fault-label follow-up reran only error smoke and retained the same9/9 counts.
- `smoke-test.stdout.txt`, `controls-smoke-test.stdout.txt` and corresponding stderr: existing GUI regressions.
- `narrow-first-attempt.stderr.txt`: initial test-assumption timeout; retained, not counted as a pass.
- `verification-summary.json`: primary-agent recorded suite/smoke/export checks and explicit hardware limits.

Grid-smoke Details exports live in unique ignored `captures/grid-smoke-detail/capture-*/` bundles. Every smoke inspects slot2, which is a synthetic FocusChart peer even in the webcam mode. These exported images are not real webcam evidence; the webcam evidence is its actual capture/render submissions and lifecycle. The final error-label follow-up creates another unique bundle. Standard CTest output remains in build/Testing/Temporary/LastTest.log; the verification summary also records the observed9/9 total/timing.

Routine use:

```powershell
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\camera_workbench.exe
```

Choose up to two cameras while stopped, Start All, then use card controls/Inspect details. Grid returns to overview. For camera-free practice enable Two synthetic streams. Scroll when cards stack. Source configuration changes require all captures stopped.

Optional actual-window checks (never run by CTest):

```powershell
.\build\Release\camera_workbench.exe --grid-smoke-test
.\build\Release\camera_workbench.exe --grid-narrow-smoke-test
.\build\Release\camera_workbench.exe --grid-error-smoke-test
.\build\Release\camera_workbench.exe --grid-webcam-smoke-test
```

The first three use synthetic sources only; the last explicitly opens one Windows webcam plus a simulation. Use an external process watchdog for a hard deadline; driver calls remain noncancelable. Outputs are unique local bundles and not crash-atomic. Test-mode fault injection never runs in a normal GUI launch. The user passed MC3 review and authorized its publication plus MC4 on 2026-12-11; Milestone 8 remains excluded.
