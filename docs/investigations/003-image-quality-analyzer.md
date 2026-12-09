# Investigation 003 — Image Quality Analyzer verification

Date: 2026-12-09. Scope: decoded application images and synthetic experiments; no physical webcam verification.

## Symptoms / questions

The viewer exposed frames and capture timing but no image metrics or ROI comparison. Spatial variation, sharpness and temporal change could easily be mislabeled as complete image quality or raw sensor noise. Asynchronous analysis also risks pairing measurements with the wrong visible frame or ROI. Can calculations, identities, ownership, and export be verified independently of camera hardware?

## Hypotheses / implementation choices

Use exact deterministic image controls to verify each statistic. Keep analysis on a separate worker with one pending request and immutable frame/reference ownership. Publish the input identity and computed ROI with each result, and display/export that same result. Measure temporal per-pixel sample variance over 32 unique observed frames, with fixed-scene acknowledgment and explicit confounders, instead of treating spatial standard deviation as sensor noise. Use synthetic gray plus seeded noise as a controlled experiment, without changing text overlays inside the pixels.

## Evidence

- Ramp 0..255: histogram count one in each bin, mean 127.5, population variance 65535/12, inclusive shadow/highlight counts six each.
- Uniform input: expected mean and zero spatial standard deviation/Laplacian variance. 2x2 checker: analytically expected Laplacian variance 1040400. Tests cover isolated/strided/one-pixel ROIs, BGR red-to-gray code value, invalid rectangles including large coordinates, and unsupported input formats.
- Alternating gray 100/102 over 32 samples: temporal RMS sqrt(32/31). Repeated textured frames: temporal RMS zero while spatial standard deviation is positive. Duplicate IDs do not count, and run/ROI/dimension changes cancel collection. Seeded sigma-eight frames recover approximately eight DN; sigma zero is the static control.
- Async tests cover same-frame ROI changes, invalid-ROI recovery, unchanged source pixels, reference metric delta +2 DN, reference PNG/metric export, error-string escaping, unused webcam/moving-bars noise settings, and cleanup of a failed reference export bundle.
- Final Release compilation succeeded. Final full CTest: core, pipeline, pipeline_soak and analysis all passed, 9.58 seconds total (2.22 / 1.26 / 5.49 / 0.60). The final small UI reference-cache release correction was subsequently compiled and GUI-smoke verified; core/test binaries did not change.
- Final real-window analyzer smoke: 63 renders, 32 distinct displayed frames; completed ROI/reference/32-sample temporal measurement, PNG/JSON export, and clean shutdown, exit 0. ROI [32,32,128,128], mean 127.991210938 DN, temporal RMS 8.00187135544 DN for configured sigma 8. Strict Python JSON parsing rejects nonfinite constants and validates histogram total 16384, 256 bins, complete sample count, source settings, user acknowledgment, reference metrics and geometry/deltas. Both smoke image headers were verified 640x480 on the preceding equivalent product build.
- Interactive native GUI: started synthetic moving bars with live histogram/metrics, stopped frame 219, dragged ROI [94,121,119,119], saw recalculated metrics without restarting, kept a reference, viewed two aspect-correct before/after images, exported and closed cleanly. Parsed exported JSON confirms 14161 ROI pixels, matching current/reference frame 219, geometry true, zero mean delta for the identical image, and null unused noise sigma/seed. This is a synthetic comparison, not camera performance evidence.

## Review findings and corrections

Independent static review identified mismatched pending/computed ROI overlay, possible first-preview ID regression, and unapplied synthetic settings in reports. Fixed by separate cyan computed/orange pending outlines, waiting for first analysis result before preview, and null unused settings. Export also records user static-scene acknowledgment and geometry/deltas. Follow-up verified formulas, concurrency, ownership, report semantics and documentation. A cached uploaded reference pointer was released when no reference is shown, and the architecture diagram now includes analysis.

A new test initially searched all JSON for `nan`, incorrectly matching the word `luminance` in legitimate explanatory text. Corrected to numeric-token checks; strict Python JSON parsing independently validates real export output. The subsequent full suite passed. No product defect was inferred from that false-positive assertion.

## Conclusions

The application now produces tested per-frame ROI metrics, bounded asynchronous analysis, before/after evidence, controlled temporal variation, and JSON/PNG artifacts. The exact-image controls and synthetic experiment agree with their expected calculations. Export identity/ROI/source settings are explicit and the UI presents the analyzed frame rather than newer unrelated pixels.

## Limitations

Code values are not calibrated luminance. Clipping is grayscale-threshold based and can miss individual saturated channels. Laplacian variance depends on scene detail, scale, exposure and noise; it is not complete image quality. Temporal variation includes motion, lighting, automatic controls, compression and ISP effects; user acknowledgment does not verify physical stability or isolate raw sensor noise. Observed/analyzed frame IDs may skip because requests are bounded. Physical webcam operation, controls, unplug/reconnect, GPU long soak, and raw sensor behavior remain unverified. Earlier driver/filesystem blocking and non-atomic export limitations remain.

## Reproduce

```powershell
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\camera_workbench.exe --smoke-test
.\build\Release\camera_workbench.exe
```

Definitions and official API links: docs/metrics.md. Initial setup commands: README.md.
