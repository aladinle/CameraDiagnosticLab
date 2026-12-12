# Image metric definitions and experimental controls

## Inputs and grayscale

Inputs are nonempty CV_8UC3 BGR frames. ROI is either the full frame or a positive integer rectangle fully inside it. Invalid input/ROI throws a descriptive invalid_argument in the calculation layer; AnalysisSession catches it and returns an error without stopping capture. UI selection clamps to valid pixel coordinates. Strided input is supported.

OpenCV COLOR_BGR2GRAY converts to rounded 8-bit gray values, approximately 0.114 B + 0.587 G + 0.299 R. These are code values (DN), not calibrated physical intensity or linear scene luminance. No gamma removal, black-level correction, color-profile calibration, raw Bayer interpretation, or ISP tuning is performed.

## Per-frame metrics

- Histogram: 256 integer counts of gray code values in ROI; total equals ROI pixel count.
- Brightness: arithmetic gray mean, minimum, maximum, and population spatial standard deviation (denominator P). Spatial standard deviation mixes scene structure, illumination variation, and noise; do not interpret it as sensor noise.
- Shadow clipping indicator: 100 * count(gray <= 5) / P. Highlight indicator: 100 * count(gray >= 250) / P. Thresholds are fixed inclusive code-value heuristics, not calibrated saturation/black-level boundaries. A saturated individual RGB channel can be missed by grayscale clipping indicators.
- Sharpness indicator: population variance of a CV_64F Laplacian, ksize=1, scale=1, delta=0, four-neighbor kernel [[0,1,0],[1,-4,1],[0,1,0]]. The ROI is copied to gray before filtering and uses BORDER_REFLECT_101, so outside-ROI scene edges do not contaminate the boundary. Units are DN squared. There is no pre-blur or normalization for exposure, resolution, scene contrast, or texture. A noisy image can score high; this is not complete image quality or physical autofocus.

Reference and current images use the same requested ROI. Numeric differences are current minus reference and require matching image dimensions and resolved ROI. Geometry matching does not establish matching camera, scene, illumination, exposure, or processing. Both source identities are exported so differences can be interpreted with experimental context.

## Temporal variation measurement

User starts a 32-distinct-observed-frame experiment after acknowledging a static scene and stable camera settings. This is a user assertion, not measured scene stability. For every ROI pixel p, online Welford accumulation estimates sample variance:

`variance_p = sum((gray[p,t] - temporal_mean[p])^2) / (N-1)`

The reported result is `sqrt(mean_p(variance_p))` DN. This removes constant spatial texture/offset from the statistic; it does not remove scene motion, flicker, drift, compression, automatic camera adjustments, or the effects of temporal denoising. It does not separate read noise, shot noise, fixed-pattern noise, or ISP behavior. A stable scene is required, and the result still describes decoded application pixels rather than raw sensor noise.

Only increasing unique frame IDs within the same run/ROI/dimensions count. Processing/capture/display skips can make them nonconsecutive. The report records run ID, first/last frame IDs, sample count, completion and errors. Partial estimates use the same sample-variance formula once N>1 and are clearly labeled partial; N<=1 is not a usable estimate. Changing ROI/run/size or withdrawing acknowledgment cancels the experiment. Stopping capture without new frames leaves a partial count until resumed/new request; a new capture run cancels the old experiment. Two ROI-sized float64 accumulation arrays bound memory independently of sample count.

## Controlled synthetic experiment

Static gray + simulated noise is grayscale value 128 plus nominal independent Gaussian samples with sigma 0..32 DN, generated with OpenCV RNG from seed 12345 and frame index, then rounded/clipped into 8-bit values and replicated to BGR. There is no changing text overlay inside the pixels. The UI and reports explicitly identify synthetic input and simulated settings; no fault is injected. Source restart resets frame index and regenerates the sequence. The seeded sequence is pinned to the selected OpenCV implementation; it is not a hardware noise model or a promise of identical sequences across other library versions.

Sigma zero is the static control. Sigma eight yields approximately eight DN temporal RMS; quantization, clipping, finite samples and correlated/selected observations affect estimates. Moving color bars are disabled for the controlled-noise button because motion violates the scene assumption. Webcam reports never claim a configured synthetic sigma. Moving-bars reports show unused noise settings as null.

## Evidence and limitations

Tests use uniform images, a 0..255 ramp, a 2x2 checker with analytically known Laplacian variance 1040400, isolated/strided/one-pixel ROIs, RGB channel controls, alternating temporal levels with known sample variance, static textured images, and a seeded-noise sequence. Invalid input/ROI, duplicate IDs, source/ROI/size changes, asynchronous recovery, reference export, JSON escaping and cleanup failures are covered. The real-window smoke exercises the complete synthetic analyzer/ROI/reference/noise/export path. Physical camera metric/control behavior remains unverified.

Export PNGs preserve full original-resolution pixels, even when metrics use a smaller ROI. analysis.json contains metrics and 256 histogram bins, identity/settings, reference and geometry/deltas, user acknowledgment, temporal result/span, error strings, and definitions/limitations. metadata.json contains capture timestamps. The source image frame ID may be later than a completed temporal measurement's last sample; interpret that measurement using its own recorded sample span.

Official definitions: [OpenCV grayscale conversions](https://github.com/opencv/opencv/blob/4.12.0/modules/imgproc/doc/colors.markdown), [Laplacian API](https://legacy-docs.opencv.org/4.x/d4/d86/group__imgproc__filter.html). The chosen statistics, thresholds, boundary behavior and experimental controls are application decisions, documented here and tested rather than inferred from hardware.


## Control and software-WB extension

Raw metrics/noise calculations still use decoded captured BGR. When control revision, readback/mode or identity changes during collection, cancel the controlled temporal experiment and retain its original control provenance. Synthetic scene sigma is specified before the simulated actuator transforms, so nondefault exposure/gain/color/blur can alter measured variation. Completed noise results retain their own controls_at_measurement_start and frame span.

Optional gray-world WB produces a separate full-frame image, channel gains and corrected metrics; it does not mutate raw pixels or feed AE/focus/noise. Camera exposure/gain/WB/focus commands and software WB are different stages. Their definitions, bounds and physical-verification limits are in docs/controls.md.

## Historical comparison policy (Milestone 6)

The reporting companion retains these native measurement definitions unchanged. raw.*, software_wb.* and temporal.rms_dn are separate stages. It gates source/context/ROI/definitions/protocol and temporal measurement-start/run provenance before comparison. lower/higher/target policies measure degradation relative to the selected baseline with an absolute tolerance; a pass is not an absolute target-quality guarantee. Laplacian variance has no automatic higher-is-better default. Original reports/settings and requested versus backend-readback changes are retained. See tuning-and-reporting.md for exact formulas and eligibility rules.

## Linux evidence addition (Milestone 7)

Measurement formulas remain unchanged. Linux exposure controls use linear 100-microsecond units; existing log2 AE capability is false for them. Source/control/diagnostic metadata retain selected CAP_V4L2 and explicit path, while frame IDs and monotonic timestamps remain application observations. Linux synthetic soak does not sample memory/fd resources, and no physical camera performance/loss claim follows. Optional probe outcomes are separate from native diagnostics; see linux-backend.md.

## MC4 workspace scope

Each camera now has a separate bounded analyzer, requested ROI, immutable reference, software WB and noise accumulator. Other-camera frames/references are rejected using application session ownership, not local run/frame ID alone. Inspect changes do not reset measurements. New same-source runs clear prior noise and fixed-scene acknowledgment; geometry/control changes retain existing cancellation/validation semantics. A completed noise result records its own source/control scope. Source reassignment may reset the workspace. capture_session_id is process-local routing evidence, not physical identity or a repeatable baseline key. Frame samples remain observed decoded images with motion/flicker/ISP limits; on the available webcam, controlled noise was skipped because manual settings were not confirmed.
