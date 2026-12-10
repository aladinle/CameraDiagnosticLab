# Camera Controls and Basic 3A investigation — 2026-12-09

## Questions and hypotheses

Can controls be discovered without treating an unsupported numeric read as a valid setting? Can bounded feedback run away from the UI while keeping requests, reported state and physical behavior distinct? Can software WB and control changes preserve analyzer provenance?

Numeric OpenCV reads alone are ambiguous: negative exposure can be valid and a backend can use a numeric failure sentinel. Native range/flags/read evidence plus unique device identity was selected instead. A separate DirectShow filter might share hardware state, but this is a hypothesis requiring hardware evidence, not a property established by successful Get/Set.

## Implementation and evidence

The existing CAP_DSHOW stream remains unchanged. Native discovery uses DevicePath, GetRange/Get and explicit manual/auto flags on capture-thread-owned COM interfaces. Discovery rejects missing/changed identity or invalid metadata. A changed identity detected before a later write rejects that request and asks for restart; previously displayed ranges may remain. The auxiliary filter is not OpenCV's active graph. No physical camera was tested.

Synthetic controls provide deterministic evidence only: default exposure -4 preserves source pixels; log2 exposure scaling, gain/color-cast and focus blur are labeled simulated. The pure AE test reaches target 128 from exposure -7 in three updates. The final controls GUI smoke lowers the static-chart exposure to -6 and returns to its baseline mean (about 107.499 DN) in two updates, retaining the final zero-error observation. Focus samples nine positions and finds the known model optimum 5, then records accepted restore and matching readback. Focus AE target/error fields are null.

Command and ownership tests gate the capture worker: exactly eight pending requests fit, the ninth is rejected and Stop discards queued requests without executing them. A 131-write test keeps 120 history records and reports 11 evictions. Open/read/set/destruction affinity is checked. Published control snapshots and BGR pixels are immutable.

Software WB tests use BGR [50,100,150], obtaining [100,100,100] with gains [2,1,2/3], and verify unchanged input. Black remains black; invalid ROI is rejected. Corrected pixels, RGB and metrics are calculated locally before result publication. Raw processing supplies AE/focus feedback; corrected images do not enter feedback or raw temporal statistics.

## Review findings and corrections

- A converged AE observation can have no write: retain last feedback and its frame identity independently of write history.
- An in-run control change can invalidate temporal noise: cancel on revision/readback/mode changes and retain measurement-start controls rather than later UI state.
- Mouse ROI selection and displayed ROI metrics are separate concerns: pass each image's matching metric rectangle explicitly.
- A WB conversion/metric exception must not leave partial corrected state: publish all corrected fields after successful computation.
- Reports retain reference-frame controls, separate time stages, finite JSON values, restore evidence and null non-applicable AE fields. Smoke completion waits for a frame matching restored control state.

Independent review checked the corrections, synchronization, cleanup, queue bounds, error paths and documentation. No remaining actionable correctness issue was reported. Review was static; it does not establish hardware behavior.

## Executed validation

Final Release build succeeded. Final CTest passed 5/5: core 2.05s, pipeline 1.23s, pipeline_soak 5.52s, analysis 0.61s, controls 2.91s. Build uses the existing VS 2026/vcpkg environment; sandbox registry restrictions required elevated MSBuild execution.

Both real-window smoke modes passed after final code changes: controls exercises simulated AE, nine-position focus/restore, software WB and export; analyzer reports 65 renders and 32 distinct frames with ROI/reference/temporal export. Both exit cleanly. Python strict JSON/PNG inspection checks finite data, evidence labels, AE final observation, focus restore/frame revision, corrected artifact and analyzer histogram/reference/32-frame sample.

Interactive inspection on an earlier equivalent build confirmed live synthetic preview, control labels/readback, applying the existing exposure setting, and the software-WB comparison. Clipboard-driven numeric input failed under automation with GLFW clipboard access denied; this does not establish a product input defect or a successful numeric-edit check. Later metric/publication/caption corrections received build, smoke and static review, not a complete final manual pass.

## Conclusions and limits

Software control flow, bounds, scoring, provenance and reporting have deterministic and GUI-smoke evidence. Actual hardware control response, lens settling, physical exposure, webcam capture stability and driver recovery remain unverified. Setter acceptance, auxiliary readback and physical behavior must stay distinct. Observation deadlines do not interrupt blocked driver calls. No new external package was introduced; DirectShow SDK interfaces/libraries are documented in THIRD_PARTY_NOTICES.md and docs/controls.md.

Milestone 3 was merged/published at 18db234e36dce50ae57a4f49b02200b66c3a12d2. Milestone 4 stays local on feature/camera-controls-basic-3a pending user review; Automated Diagnostics is not started.
