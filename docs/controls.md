# Camera controls and basic 3A

## Evidence model

Four controls are represented separately: exposure, gain, white-balance temperature, and focus. Every property reports discovered range/step/modes, requested value/mode, setter acceptance, backend readback/mode, source kind, units and reason for unavailability. These are different observations. Successful Get/Set does not establish that physical exposure, color, gain or lens position changed. physical_behavior_verified remains false throughout this milestone; synthetic values are explicitly simulated.

The UI disables unsupported/unknown controls and experiments. It does not infer support from OpenCV get returning a numeric zero or minus one. Discovery and writes happen on the capture worker, never the UI. The command FIFO has capacity eight and rejects the newest request when full; Stop discards pending writes. An already executing driver operation cannot be interrupted portably. Parameter history retains 120 entries and evicts oldest entries with a counter; it is not persistent run history.

## Windows backend and units

The existing stream remains OpenCV CAP_DSHOW. A native adapter enumerates the same CLSID_VideoInputDeviceCategory index and obtains the unique DevicePath through IPropertyBag. It compares the path before/after capture open and before writes. Missing/changed identity during discovery, failed binding, invalid GetRange data, failed Get, or unavailable capability support produces disabled controls with an explanation. If a mapping change is detected before a later write, that write is rejected and a restart is requested; previously discovered ranges can remain visible from the original bound filter. An ambiguous current mode blocks automatic experiments, while a discovered manual capability can still allow a manual Apply. Native COM interfaces and their apartment stay on the capture worker and use RAII. The capture is released before the auxiliary control apartment is destroyed.

The adapter binds an **auxiliary DirectShow control filter**, queries IAMCameraControl / IAMVideoProcAmp GetRange/Get, and submits Set with explicit manual/auto flags. It does not expose or own OpenCV's active graph/filter. Some drivers can scope settings to a filter instance; therefore even accepted Set and matching auxiliary Get cannot prove the captured stream changed. Verify actual image response on the intended device before interpreting hardware experiments. Range discovery does not establish physical verification. A busy driver may refuse auxiliary binding while preview still works; controls remain disabled in that case.

| Control | API/property | Units / limits |
|---|---|---|
| Exposure | IAMCameraControl Exposure | log2(seconds), e.g. -3 means nominal 1/8 s; driver-discovered range/step; actual duration unverified |
| Gain | IAMVideoProcAmp Gain | Driver units; do not interpret as calibrated dB without device documentation |
| White-balance temperature | IAMVideoProcAmp WhiteBalance | Nominal Kelvin; driver-defined range and actual color response |
| Focus | IAMCameraControl Focus | SDK nominal distance in mm, but verify actual driver/lens units; no universal position-to-distance calibration |

Only documented standard properties and discovered ranges are used; no sensor registers or vendor values are invented. Auto mode is offered only when reported by capability flags. Get mode flags that are ambiguous remain unknown; automatic experiments require known mode/readback and manual support. Milestone 7 adds Linux V4L2 standard controls using a capture-worker-owned auxiliary descriptor; see linux-backend.md for capability gates, linear exposure units, mode/flag checks and unverified hardware limits.

DirectShow is a legacy API. This milestone retains the existing DSHOW capture to keep scope bounded; it does not claim Media Foundation integration, sensor integration or driver development.

## Synthetic actuator model

Synthetic sources expose manual, simulated controls only:

- Exposure: -8..0 in steps of 0.25, default -4; pixel multiplier 2^(value+4).
- Gain: 1..4 in steps of 0.1, default 1; additional pixel multiplier.
- WB temperature: 2500..7500 in steps of 100, default 5000; a simple B/R color-cast model around 5000.
- Focus: 0..10 in steps of one, default/best model position 5; Gaussian blur sigma = abs(position-5)*0.65 when away from 5.

These are transformations of generated pixels, not physical shutter/analog gain/lens behavior. They do not model motion integration, photon noise, ISP pipelines or lens calibration. The Static focus chart has fixed fine checker detail and no changing overlay; it supports reproducible focus scoring. Existing scenes keep their prior pixels at default control values. Static-noise sigma describes the generated base scene before these simulated actuators; changing exposure/gain/color/blur can change observed temporal RMS and clipping.

## Auto-exposure feedback experiment

After the user affirms a fixed scene/settings, Start AE explicitly requests manual exposure. A source must expose a valid adjustable range, readback/mode, and documented log2 exposure scale. The processing worker measures mean grayscale code value and sharpness for experiment feedback; the capture worker receives those scalar results. It ignores old control revisions, mismatched reported actuator values and duplicate processed frame IDs. Two observed frames are skipped after a request before feedback is used; this is an application settling heuristic, not proof of hardware settling or buffer latency.

For target T and observed mean Y, request `current + clamp(log2(T/max(Y,1)), -1, +1)`, quantized/clamped to the discovered step/range. Target is limited to 16..235 DN. Stop when abs(Y-T)<=5 DN, when quantization/range cannot progress, after 24 updates, or after a 10-second observation deadline. Decoded brightness is the feedback variable; exposure is the actuator. No post-capture brightness correction is used by the feedback loop. Gamma, clipping, camera processing and scene changes can prevent convergence.

The result retains final feedback brightness/sharpness, its frame ID, target error, update count and elapsed time, including when no further request is issued. Parameter history records requests/readbacks and associated update feedback. Target convergence means the observed application mean reached tolerance under this experiment; physical behavior remains unverified. The loop leaves the last manual exposure/mode in place on completion/cancel; re-enable backend auto manually when desired. Driver blocking can prevent the next observation/deadline check; the time limit is not a hard cancellation guarantee.

## Focus scoring sweep

With manual focus support, known restorable mode/readback, and at least three legal positions, the sweep chooses up to nine unique positions across the discovered range. It sets each position, skips two observed matching-revision frames, then averages three full-frame Laplacian-variance scores. It retains requested/reported position, mean score, last sample frame, elapsed time, and best observed score/position. The default observation timeout is 20 seconds.

On completion, cancel, replacement by another command, or Stop, the capture worker attempts to restore initial focus/value/mode before releasing the source. Setter acceptance and matching readback are separate result fields. Failed/unknown restore is surfaced; no physical restoration is claimed. A focus-scoring sweep is not validated physical autofocus. Noise, moving texture, illumination and auto controls can change scores. Request best scored position is an explicit user action after scoring; the sweep itself restores the initial setting.

## Software white balance

Software WB is a distinct post-capture gray-world experiment. It measures B/G/R channel means in the selected ROI, sets their common target to their average, divides by max(channel_mean,1), clamps gains to 0.25..4, and applies those gains to a new full-frame image with 8-bit rounding/clipping. Original captured pixels are immutable. The UI shows raw/corrected images and corrected metrics; exports include software_wb.png, gains, algorithm/stage, and corrected metrics alongside the raw image/metrics.

Gray-world assumes the ROI is neutral on average. Colored scenes violate that assumption. Missing/clipped channel information cannot be recovered, and gains can introduce clipping or alter brightness. This is not ISP tuning and does not issue camera white-balance controls. It does not participate in AE feedback, focus scoring, or raw temporal-noise measurement. WB/RGB/corrected metrics are published together only after all calculations succeed.

## Noise coupling and reporting

An active controlled temporal measurement cancels when camera-control revision, reported value/mode, or device identity changes. This includes application control writes and observable backend auto changes. A completed measurement retains its own control state at measurement start and sample span; it is not relabeled with later settings. User acknowledgment and stable readback still do not prove physical scene or sensor stability.

A report distinguishes frame_controls (evidence attached before the read), reference_frame_controls (frozen before-frame evidence), and control_session_at_analysis_request (later session/experiment state requested for the report). These times can differ; a driver-buffered frame is not guaranteed to physically reflect the last requested setting. Temporal results retain controls_at_measurement_start. History IDs identify the next application capture ID at command time, not sensor exposure IDs. AE target/error fields are null for focus sweeps. No database or vendor collaboration is implied.

## Official references checked

- [DirectShow device selection / unique DevicePath](https://learn.microsoft.com/en-us/windows/win32/directshow/selecting-a-capture-device)
- [IAMCameraControl GetRange](https://learn.microsoft.com/en-us/windows/win32/api/strmif/nf-strmif-iamcameracontrol-getrange)
- [CameraControlProperty units](https://learn.microsoft.com/en-us/windows/win32/api/strmif/ne-strmif-cameracontrolproperty)
- [VideoProcAmpProperty units](https://learn.microsoft.com/en-us/windows/win32/api/strmif/ne-strmif-videoprocampproperty)
- [OpenCV VideoCapture property limitations](https://legacy-docs.opencv.org/4.x/d8/dfe/classcv_1_1VideoCapture.html)

The pinned local OpenCV 4.12 cap_dshow.cpp was inspected to confirm enumeration and property behavior. Hardware behavior was not tested; compile/synthetic verification is recorded in progress and investigation notes.

## Linux backend addition

V4L2 exposure uses 100-microsecond linear units and does not advertise log2 exposure, so the existing log2 AE button is disabled for this hardware control. Gain/focus units remain driver-defined; WB temperature is nominal Kelvin. Standard auto controls/menu items and flags determine availability. Mode may be changed before a manual value write; a later failure preserves observed actual state and is not an atomic rollback. The C probe can query read-only or explicitly write one named property. No physical Linux camera/control/lens behavior was verified; detailed mapping, node/identity scope and CLI recipes are in linux-backend.md.

## MC4 per-camera routing

Each prepared slot has a separate ControlPanel input draft/AE target and its CaptureSession's bounded command/history/experiment state. Inspect preserves drafts; source reassignment resets them and a new capture run initializes inputs from fresh readback. Workspace dispatch checks the immutable application session ID, current run and owned frame before queueing. No command is broadcast. Unsupported controls and missing modes remain disabled per camera, and physically verified stays false. Background experiments continue on their owning capture worker when another camera is inspected. Stop cancels/restores according to the existing experiment contract, subject to backend blocking limits. On the tested real webcam manual Set/readback remains unconfirmed; no new driver workaround was added.
