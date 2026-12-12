# MC4 — Per-Camera Analysis and Controls — 2026-12-11

## Authorization and publication

The user passed MC3 review and approved its merge plus MC4 implementation. MC3 was committed as `33cd90b50e64ca2ed83d51db900873ff4468dc11`, fast-forward merged/pushed to main and remote-verified. Private capture evidence was not staged; its branch is retained.

MC4 is local on `codex/per-camera-analysis-controls`; the user approved its publication and separately authorized MC5 on 2026-12-11. Group diagnostics/reporting (MC5), full two-camera hardware qualification (MC6) and Milestone 8 sensor-driver work remain outside scope.

## Delivered behavior

- Two fixed CameraWorkspaces each own one bounded AnalysisSession, ROI settings, immutable reference, software WB, scene acknowledgment, noise request/context and own completed result. Two ControlPanels retain separate unsent values/auto-mode/AE target/message state. Backend histories/experiments remain per CaptureSession.
- Inspect now changes visibility rather than resetting analysis/settings. Both sources are observed/analyzed while the window is visible, even in the other camera's Details view; Grid shows each camera's own mean/sharpness/noise summary. Minimized capture continues but new analysis observations/requests pause. Shared detail textures are reuploaded on focus changes, preventing another camera's pixels from appearing under preserved metrics/reference.
- ControlPanel uses a workspace dispatcher checking the target session, current run and owned frame before queueing. Cross-camera commands are rejected; there is no broadcast Apply. Unsupported controls remain disabled according to that camera's discovery. Capture-worker ownership, bounded queues/histories, experiment restoration and driver blocking limits are unchanged.
- References reject frames from another session, including otherwise identical source configs. Published pixels are never mutated. A same-source restart preserves ROI/WB/reference but clears old noise/scene acknowledgment and filters stale results; a new measurement requires reconfirmation. ROI is clamped to current geometry; incompatible reference/noise scopes keep existing errors/cancellation behavior.
- Persistence is in-memory for a current slot/source binding. Source reassignment/deselection resets affected settings/drafts/references. Some generation/config/index/reorder changes can invalidate/reset state; no permanent identity-migrated preference store or persistence across application restarts is claimed.
- Export remains one global pending save, retaining the chosen camera's completed immutable result. Its message records origin slot/run; later Inspect changes cannot relabel the saved pixels/metadata. No group report/database migration is added.

## Application session ownership

Local run/frame numbers can collide across two CaptureSessions. Each capture object now receives an immutable nonzero process-local session_id, retained across start/clear_retained and published into Frame/CaptureStatus. Display submissions reject peer IDs. CameraWorkspace validates both status/frame owner plus bound source configuration, and filters results by owner/context/run. Its control dispatcher additionally checks the current owned frame/run before queuing, closing a stale-rebind command path.

Snapshot and analysis source/reference JSON add capture_session_id. It is application-routing evidence, not a physical serial, stable identity, security token, process-independent unique key or SQLite baseline identity. Manually constructed/unassigned frames use0. Existing selected_device_identity and backend controls identity stay separate; imports remain compatible and identity/baseline rules were not loosened.

Every analyzer has at most one pending request, one in-flight operation and one latest result; sources/references/request snapshots are bounded by the fixed two slots. Unbound analysis workers remain idle. Clearing a workspace makes old results unavailable; bounded internal pending/latest snapshots can retain old immutable frames until replaced or destruction. No detached threads, per-frame workers or graphics calls on background threads were added.

## Verification actually executed

| Check | Observed result |
|---|---|
| Windows Release build/full CTest | Passed;10/10 in23.43s: new camera_workspace plus existing capture_group/camera_devices/core/pipeline/soak/analysis/controls/diagnostics/tuning_reporting. |
| Linux headless build/full CTest | Passed;12/12 in21.89s including existing V4L2 tests. No Linux GUI or physical camera was tested. |
| Later test-only follow-up | Added same-config peer-frame/status-owner and command-history assertions; focused workspace tests passed Windows1.31s/Linux1.32s. Core production code was unchanged after the full suites. |
| Deterministic workspace tests | Two labeled synthetic sources: separate ROI/reference/WB/noise and controls,32 samples each; rejects peer observations/references/commands/display submissions, including same-config metadata; rejected command never enters peer history. Retained pixels remain exact. Same-source restart clears own stale noise/acknowledgment while preserving ROI/WB/reference and peer completed noise/run. Reassignment clears old state; geometry fixture clamps ROI. |
| New two-synthetic GUI smoke | Exit0: slot1 ROI[16,16,96,64],WB enabled, simulated exposure-5; slot2 ROI[32,24,120,80],WB disabled, exposure-4.5. Both complete32 own observed frames while slot2 Details is open, directly verifying slot1 background progress. Rejects wrong-camera command/reference, retains settings/references across Inspect, exports each result and verifies restart isolation/cleanup. |
| New actual-webcam + synthetic GUI smoke | Exit0: one real Windows webcam plus a synthetic peer. Both have their own ROI/reference; real slot has derived software WB. Real control writes and controlled webcam noise are skipped because manual settings are unconfirmed on the available driver. Synthetic peer collects32 samples and receives only its own simulated command. Real source restart does not erase peer results. Not two physical cameras. |
| Existing grid GUI regressions | All exit0: regular synthetic grid submissions8/8, single-column scroll8/8, injected synthetic error/recovery9/9, actual-webcam-plus-synthetic grid8/22. Counts are initial unique CPU image submissions, not exposure synchronization. |
| Existing analyzer/control GUI regressions | Analyzer exit0,66 renders/32 distinct frames, ROI/reference/noise/PNG/JSON; controls exit0, simulated AE convergence/focus scoring/restoration/software WB/export. No physical control claim. |
| Native UI controls | Two synthetic streams: entered unsent exposure-5 in camera1; switched to camera2 which stayed-4; returned to camera1 with-5 retained. Apply changed only camera1 backend/readback to-5; camera2 remained-4. Closed normally with both streams active. |
| Export verification | Final smoke manifest locates separate per-camera bundles. Current/reference/metadata capture_session_id must match within each bundle and differ between slots. Expected ROI/pixel counts, WB presence, noise scope/sample count, PNG geometry and synthetic/real source labels are checked; full results are recorded in verification-summary.json. |
| Independent review | Core ownership, lifetime, routing, context/run/source fences and immutable references reviewed without an actionable correctness finding. Final code/documentation/smoke follow-up complete, with no remaining actionable finding. Reviewer did not execute tests/UI/hardware. |

Noise samples0/completefalse in the real-camera export mean **skipped/unavailable, not zero noise**. Scene acknowledgment is a user assertion, not automatic motion/illumination verification. Temporal variation includes flicker/motion/ISP; software WB is a derived decoded image, not native WB or ISP tuning. A preserved reference across restart does not prove unchanged physical settings or scene.

Only one real webcam was available. Two-camera physical controls, simultaneous physical AE/focus, actual two-device unplug/reorder, synchronized exposure, USB bandwidth, long-duration hardware resources, Linux camera/GUI/ARM and wedged-driver cancellation remain unverified. DirectShow shared/exclusive locking still allows a blocked driver call to delay another camera's lifecycle. No driver/register/permission/USB-forwarding change or undocumented workaround was performed.

## Local evidence and reproduction

Private evidence remains ignored under `captures/mc4-validation/`: per-camera and prior-mode stdout/stderr, smoke-manifest.json, verification-summary.json. A later GUI-only analysis-frame label was rebuilt and passed its focused synthetic per-camera smoke (analysis-frame-label-followup logs). Grid quality summaries identify their completed analysis frame, which may lag the raw preview. Current standard CTest logs may show the later focused test rather than the earlier full suite; the summary records the executed full totals/timings explicitly.

New per-camera exports live in ignored `captures/per-camera-smoke/slot-1|slot-2/capture-*/` and `captures/per-camera-webcam-smoke/slot-1|slot-2/capture-*/`. Unlike the prior grid smoke, the hardware per-camera mode exports actual webcam slot1 as well as synthetic slot2. The manifest associates each mode with its new bundle paths. Application session IDs may restart at1 in a new process and must not be compared as physical identity across those modes.

```powershell
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\camera_workbench.exe
```

Choose sources and Start All, then Inspect either camera. Set its ROI, Keep as before, software WB or a supported control; Inspect the peer and return to verify retained state. Confirm fixed scene/settings and Measure32 separately for each eligible source. After a same-binding restart, reconfirm before starting another noise collection. Stop all before source reassignment.

Optional actual-window checks (never run by CTest):

```powershell
.\build\Release\camera_workbench.exe --per-camera-smoke-test
.\build\Release\camera_workbench.exe --per-camera-webcam-smoke-test
```

The first uses synthetic inputs/controls only. The second explicitly accesses one Windows webcam but does not write its controls or claim controlled noise; the other stream is simulated. Use a bounded external subprocess watchdog; hardware calls remain noncancelable and exports are not crash-atomic. The user approved MC4 publication and MC5 implementation on 2026-12-11; Milestone8 remains excluded.
