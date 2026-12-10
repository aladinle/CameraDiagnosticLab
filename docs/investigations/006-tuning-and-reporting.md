# Tuning and Reporting investigation — 2026-12-10

## Questions and hypotheses

Can existing GUI/native diagnostic exports provide repeatable historical comparisons without another native database package? Can a saved baseline give a meaningful regression result while preserving control/source/time provenance and avoiding unsupported hardware or quality claims?

The existing external Python runtime exposes sqlite3, so a synchronous companion can archive/report without changing capture workers or main-thread graphics. Matching geometry alone is insufficient: scene/lighting context, source identity, definitions and diagnostic protocol must also align. A measurement direction/target must be explicitly configured; higher sharpness or changed brightness alone is not improvement.

## Implementation and evidence ownership

SQLite schema version 1 stores source/device identity, runs, settings, metrics, original selected artifact BLOBs/hashes, finding levels, baselines and comparisons. A full import is one transaction; a failed write rolls it back. Duplicate evidence retains its original context/acknowledgment. Export uses a consistent read transaction and selected run IDs, not the current target of a later-replaced baseline. The report package is offline JSON/HTML/ZIP with original selected reports/images/logs and a manifest of all other archive entries.

Selected import files are bounded/resolved inside the source root. Native report paths stored in supervisor JSON are not followed outside that root. Text is escaped; HTML uses embedded PNGs with no script/network dependency. The output directory is uniquely reserved and only that owned directory is removed after failure. Native capture/controls/UI are unchanged; reporting is CLI-accessible, not a new ImGui history panel.

## Review findings and corrections

- Unknown identity is not merely an empty string: the actual native Unknown; controls disabled sentinel must be rejected. Mixed identities across selected webcam cycle frames also block baseline/evaluation.
- Temporal RMS retains measurement-start controls. Current-frame controls can change after completed noise collection; comparison now includes the original actuator changes and checks temporal source/run/ROI/sample provenance separately from raw-image rows.
- A completed supervisor process with exit 2/crash or contradictory pass/exit evidence must not turn a native report into a complete baseline. The original abnormal evidence is retained but evaluation blocked.
- Synthetic source identity is nominally known even when injected open failure prevents a first frame. Its failed-run count can therefore regress against the healthy model; this does not prove any physical device identity.
- Invalid shapes, unsupported schema, nonfinite/overflowing numbers and out-of-range metrics produce controlled input errors. Tests caught/fixed a finding-insert placeholder mismatch. Baseline-relative degradation is explicitly displayed so a pass is not mistaken for reaching an absolute brightness target.

Independent static follow-up found no remaining actionable code issue. Documentation clarified that raw/software-WB analysis PNG header/geometry checks do not imply diagnostic/reference image decoding validation. Reviewer did not execute the suite or visually render HTML.

## Executed verification

Existing VS 2026/vcpkg CMake regeneration and Release build succeeded; Windows SDK registry restrictions required MSBuild outside the sandbox as before. Python 3.11.4 provides SQLite 3.42.0; minimum runtime is Python 3.8/SQLite 3.24. No pip or native database dependency was added.

Full CTest passed 7/7 in 21.65s: core 2.11s, pipeline 1.34s, pipeline_soak 5.50s, analysis 0.68s, controls 3.29s, diagnostics 5.64s, tuning_reporting 3.08s. Subsequent reporting-only validation/display refinements passed the targeted case again in 3.09s (11 scenarios, with expanded malformed-shape/unknown-schema coverage). No native code changed after the full suite. The expanded unknown-schema fixture initially held its own SQLite connection open after a transaction context, causing a Windows cleanup lock; the fixture now closes it explicitly and the case passes. Product connections already close in the database wrapper.

Tests exercise atomic rollback using a deliberately failing SQLite trigger, retained PNG bytes after original fixture deletion, reopen/dedup/context protection, controlled baseline and protocol/geometry/source gates, exact threshold boundary, observation-only mode, source/temporal provenance, SQL parameter binding with hostile labels, user-recorded note requirements, HTML escaping, ZIP manifest hashes/CRC, tampered-BLOB detection/owned-output cleanup, CLI behavior and actual native read/open failure/watchdog imports. Constructed uniform-image fixtures are deterministic synthetic test data, not hardware measurements.

Two genuine existing desktop/native exports were imported: captures/controls-smoke-ae/capture-1796868046454289-0/analysis.json and captures/controls-smoke-focus/capture-1796868048453478-2/analysis.json. Both use the fixed synthetic focus chart, full 640x480 ROI and default effective model controls after experiments. Raw mean is 107.498544922 DN; Laplacian variance is 3593.37979167 DN2; both deltas are zero. The requested focus state changes null to 5, while backend readback remains 5. The sample image policy passes zero degradation relative to baseline; it does not establish target 128 was reached.

Persistent sample: captures/tuning-demo/history.sqlite3; saved comparison 2; export captures/tuning-demo/reports/report-h0_9d7fh. Structural HTML nesting/no-script checks, four embedded raw/corrected PNG signatures, ZIP CRC and all 10 manifest-entry SHA-256 hashes passed. A previous equivalent export was also structurally checked before the degradation-display clarification.

The browser tool blocked the local file:// protocol. Visual rendering was not verified, and no alternate browser/network route was used to bypass that restriction. No manual final native-GUI interaction or physical camera test was performed for this milestone; actual source bundles came from earlier verified GUI smokes.

## Conclusions and limitations

Transactional evidence history, controlled baseline comparison, explicit relative regression rules, parameter histories, offline reports and selected investigation packages have runnable evidence. Context is caller acknowledgment; reports do not automatically confirm scene stability, physical response, hardware loss/root cause or complete image quality. User-recorded confirmed causes remain labeled assertions with a required artifact/verification description. Artifact hashes establish byte consistency rather than authenticity.

Import is bounded per file/bundle; total history grows, and filesystem/report I/O is synchronous and not crash-atomic. Python does not recalculate native pixel metrics or fully decode images. Supervisor imports need a native report, so launch failure before native output stays in its original supervisor directory. No Linux/embedded, sensor-driver or multi-camera work was started.

Milestone 6 remains local/uncommitted on codex/tuning-and-reporting pending user review. Published main remains 80cfd7b9d3a61dc31dff1a4204e773b2910364b6 (Milestones 1–5). No merge/push was performed or authorized for this implementation turn. Milestone 7 awaits explicit approval.
