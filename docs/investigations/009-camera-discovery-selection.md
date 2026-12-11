# MC1 — Camera Discovery and Selection — 2026-12-10

## Authorization and scope

The user approved the Multi-Camera Testing plan and requested MC1 implementation only. Work is on `codex/camera-discovery-selection`; the user accepted review and approved MC1 publication on 2026-12-11. MC2 concurrent capture, group diagnostics/reports and Milestone 8 sensor-driver work are outside this delivery.

The initial target is Windows DirectShow, with up to two selected devices and one preview at a time. Linux keeps its existing numeric index/explicit V4L2 path workflow. No new dependency, OS permission change, USB forwarding, camera control write or sensor-driver change is introduced by discovery.

## Implemented behavior

- Choosing Webcam first starts a background metadata scan; Refresh requests another scan. Synthetic-only launches never enumerate cameras. One enumeration may be pending; results are polled on the UI thread.
- Friendly names and current indices identify rows for the user. Selection keys are DevicePath identities, so identical names do not collide. Optional identifier details are available for disambiguation.
- A catalog retains at most 64 entries; more entries make the snapshot incomplete/ineligible. Up to two unique identities can be selected. Missing identity, duplicate identity/index, incomplete scan or scan error disables selection/Start.
- Refresh resolves each selected identity against the new catalog, preserving selection when its index changes. Missing/ambiguous selections are removed with a visible notice; the app never silently substitutes index zero or another device.
- Preview must refer to a selected identity. Start opens that device using the existing single CaptureSession. Stop retains the frame. Selection/Refresh cannot change during Starting/Running/Stopping. Multiple selections do not start multiple streams in MC1.
- Selected capture carries optional expected_device_identity. On its worker, WebcamSource checks observed identity and a complete unique catalog mapping before and after OpenCV open; changed/unknown mapping fails with a Refresh/select-again message. Legacy numeric diagnostic capture remains available without this selection guarantee.
- Snapshot metadata and analysis source identity add selected_device_identity. It is separate from control-filter device_identity and does not turn unknown controls into known/physically verified controls. Existing imports remain compatible; no SQLite group schema was added.
- Standalone `camera_diagnostics --list-cameras` prints UTF-8 JSON: complete, error and device index/name/identity/selectable. Exit 0 includes successful empty discovery; exit 2 represents unsupported/failure/incomplete enumeration. It does not start capture, create capture evidence or write controls. Other arguments cannot be combined with this mode.

## Platform implementation and limits

DirectShow discovery uses the existing System Device Enumerator, video-input category, monikers and property bags. The existing balanced ComApartment guard owns COM initialization; interfaces are released before its reference. Discovery reads metadata without binding a capture filter/starting a stream. String properties are capped at 4096 UTF-16 code units and reject embedded NUL and invalid UTF-16 before explicit UTF-8 conversion. Friendly-name failure falls back to an unnamed label; identity failure remains unselectable.

The design follows Microsoft's [Selecting a Capture Device](https://learn.microsoft.com/en-us/windows/win32/directshow/selecting-a-capture-device) and [Using the System Device Enumerator](https://learn.microsoft.com/en-us/windows/win32/directshow/using-the-system-device-enumerator). It reuses the project's existing DirectShow backend rather than replacing the capture API. Pinned OpenCV 4.12 source was inspected: the actual device-binding path walks monikers by category index. No sorting/filtering of the native sequence is introduced by listing.

DevicePath is scoped OS identity, not a permanent serial or proof of physical continuity after a port/device change. Refresh requires the same identity to preserve selection. Pre/post catalog observations are **not atomic binding** to the OpenCV stream; concurrent hotplug/reorder and an ABA mapping change can escape those observations. No undocumented API/driver workaround is used to claim stronger binding.

Metadata enumeration/open/read/close can block in platform code. UI polling is nonblocking, but normal close waits for pending discovery/capture to finish; there is no guaranteed cancellation deadline for a wedged backend. CLI callers can use an external process timeout. The async worker is bounded and joined, never detached. Discovery starts lazily so this limitation does not affect synthetic-only launches.

Linux `--list-cameras` returns structured unsupported status/exit 2. Linux capture and expected-identity comparison retain their existing V4L2 path; automatic Linux listing, Linux GUI, actual V4L2 hardware and ARM are not delivered or newly verified here. No claim of synchronized exposures, actual multi-camera bandwidth, simultaneous control routing or concurrent capture is made.

## Verification actually executed

| Check | Result |
|---|---|
| Windows Release build | Passed, including CLI, GUI, new catalog tests and existing opt-in webcam validation target. Final GUI lazy-discovery change rebuilt successfully. |
| Windows CTest | Final 8/8 passed, 21.05s. Includes new camera_devices contracts, core, pipeline, pipeline_soak, analysis, controls, diagnostics and tuning_reporting. The later GUI-only lazy-start adjustment does not change these headless binaries and was exercised separately. |
| Linux native-cache headless build/CTest | Build passed; 10/10 tests passed, 20.17s. Includes catalog contracts and prior V4L2 tests. Later Windows-guarded metadata parsing/UI changes do not alter Linux behavior. |
| Deterministic selection contracts | Passed with explicitly synthetic catalogs: matching names/distinct identities, idempotent duplicate selection, max-two bound, selected preview requirement, index reorder, stale mapping rejection, missing device removal, duplicate identity/index, unknown identity, partial/error/empty/oversized snapshots and deselection. |
| Async contracts | Synthetic gated provider verifies one pending task/nonblocking poll; throwing provider verifies failed discovery returns an empty error catalog rather than retaining a usable old result. No physical camera is accessed by the catalog CTest. |
| Real metadata-only CLI | Returned complete=true/exit 0; one GENERAL WEBCAM, index 0, known/selectable identity. Final repeat matched the original result; combining list mode with capture arguments returned exit 2. Actual Linux listing returned structured unsupported status/exit 2. |
| Actual native GUI | Default Synthetic shown without discovery. Chose Webcam, saw real list, Start disabled before selection; selected webcam, saw 1/2 and Preview. Refresh retained selection. Start produced real 640x480 preview (~22.5fps); selection/Refresh disabled while running. Stop retained frame 173. Export succeeded to explicit writable project directory. Deselect changed 1/2 to 0/2 and disabled Start. Closed normally; a later process check found no running workbench. |
| Real export verification | PNG 640x480; histogram totals 307200; no analysis error. selected_device_identity matched CLI listing, metadata/analysis and the actual control identity. This is scoped matching evidence, not physical calibration/atomic binding. |
| Synthetic GUI smoke after lazy-start fix | Exit 0; 64 renders, 33 distinct frames, ROI/reference/32-frame noise/PNG/JSON, clean shutdown. |
| Independent review | Found unconditional initial discovery would make Synthetic depend on a potentially blocked enumeration. Fixed to lazy Webcam-only discovery. Hardened BSTR parsing following review. Final follow-up complete: no remaining actionable findings. Reviewer did not execute hardware/UI/tests. |

Only one real webcam is available in this session. Two-device selection, same-name distinction, disconnect/reorder/ambiguity and error/empty catalogs were verified with deterministic fixtures, not two physical cameras or actual OS index changes. Prior real USB unplug/replug evidence belongs to investigation 008; it is not reused as MC1 Refresh/reorder evidence. Actual two-camera validation remains an explicit hardware requirement for later delivery.

## Local evidence

Private evidence is under ignored `captures/mc1-validation/` and must not be committed/uploaded:

- `camera-list.json`, `camera-list.stderr.txt`, `camera-list-final.json`: actual read-only enumeration and final repeat.
- `combined-list-options.stderr.txt`, `linux-list-unsupported.json`: rejected mixed options and actual Linux unsupported result.
- `windows-ctest.txt`: final Windows suite output.
- `gui/capture-1796966908634390-0/`: actual selected-camera raw PNG/metadata/analysis.
- `export-validation.json`: geometry, histogram and identity-match verification summary.
- `synthetic-gui-smoke.stdout.txt`, `synthetic-gui-smoke.stderr.txt`: final synthetic GUI smoke output.

Linux test output is retained at `/home/trung_le/.cache/camera-workbench-m7-01a18e05/Testing/Temporary/LastTest.log`. Numeric artifact timestamps are produced by the host; this document's date follows the user's client date. No image/unique device path is copied into tracked documentation.

## Reproduction

```powershell
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\camera_diagnostics.exe --list-cameras
.\build\Release\camera_workbench.exe
```

In the Windows GUI, choose Webcam, check a camera, optionally Refresh, choose its Preview radio and Start. Stop before changing choices. A second connected camera should appear as another checkbox; full two-camera hardware selection has not been executed here. For image exports use a writable directory; relative paths resolve under the process working directory. Selections are session-local and are not persisted across app restarts.

MC1 is the identification/selection stage. The user separately authorized MC2 on 2026-12-11; Milestone 8 remains excluded.
