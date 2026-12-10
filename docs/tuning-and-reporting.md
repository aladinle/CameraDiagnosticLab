# Tuning and Reporting

Milestone 6 adds a Python-standard-library reporting companion to the C++ desktop/headless tools. The desktop exports original PNG/metrics/control evidence; `scripts/tuning_reports.py` archives those bundles, selects baselines and produces offline reports. History is accessed through the CLI, not a new native history panel. Existing manual controls and bounded AE/focus experiments remain the parameter-setting workflow.

## Reproducible workflow

Build/test from the repository root using the README configuration and the normal commands:

```powershell
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\camera_workbench.exe
```

1. Choose a fixed scene, source, illumination and ROI. For hardware-free practice use Synthetic / Static focus chart. Export a baseline PNG + metrics JSON.
2. Change one intended exposure/gain/WB/focus parameter. Wait for meaningful readback/image settling, hold other conditions, and export the candidate. Readback alone does not establish physical settling or stream response; synthetic controls are models.
3. Import each `analysis.json`, sharing an explicit context identifier only when the scene/illumination/fixture was controlled. `--controlled` records your acknowledgment, not a scene detector. Paths below are examples to replace with the actual exported bundle paths.

```powershell
$before = python scripts/tuning_reports.py --db captures/history.sqlite3 import 'captures/before/analysis.json' --label 'Before tuning' --context 'chart-light-fixture-01' --controlled | ConvertFrom-Json
$after = python scripts/tuning_reports.py --db captures/history.sqlite3 import 'captures/after/analysis.json' --label 'After tuning' --context 'chart-light-fixture-01' --controlled | ConvertFrom-Json
python scripts/tuning_reports.py --db captures/history.sqlite3 baseline chart-v1 $before.run_id
$comparison = python scripts/tuning_reports.py --db captures/history.sqlite3 compare chart-v1 $after.run_id --policy configs/tuning-policy-image.json | ConvertFrom-Json
$package = python scripts/tuning_reports.py --db captures/history.sqlite3 export --comparison $comparison.comparison_id | ConvertFrom-Json
Start-Process (Join-Path $package.directory 'report.html')
```

The compare command can exit 1 for a measured regression or 3 for a blocked comparison while still printing valid structured JSON and saving the comparison. Check `$LASTEXITCODE` if scripting pass/fail. Other successful commands exit 0; invalid configuration/evidence/I/O/database errors exit 2. Export a single investigation with `export --run RUN_ID`; inspect bounded history with `list --limit 30`. Baseline replacement requires the CLI's explicit `--replace` flag. Saved comparisons retain the original run IDs even after a named baseline is replaced.

Diagnostics input can be a native `report.json` or its Python `supervisor.json`. Importing the supervisor also retains stdout/stderr logs and available active checkpoints on incomplete runs. A moved session is discovered inside its supplied root; old absolute paths in supervisor JSON are never followed. Supervisor imports require exactly one native report; a launch failure before any native report exists remains available in the original supervisor directory but is not a history input in this milestone.

```powershell
python scripts/tuning_reports.py --db captures/history.sqlite3 import 'captures/diagnostics/session-example/supervisor.json' --label 'Diagnostic run' --context 'fixed-diagnostic-protocol' --controlled
python scripts/tuning_reports.py --db captures/history.sqlite3 compare diagnostic-baseline RUN_ID --policy configs/tuning-policy-diagnostics.json
```

## SQLite data and ownership

Python 3.8+ and SQLite 3.24+ are required. The verified external Python 3.11.4 provides SQLite 3.42.0. No SQLite server, pip package, native SQLite/vcpkg addition or bundled Python distribution is needed. Native capture was version 0.5 at Milestone 6 delivery; Milestone 7 identifies native diagnostics as 0.7.0. The reporting companion remains 0.6 and schema version 1.

The version-1 database uses sources (including device identity), runs, metrics, artifacts, findings, baselines and comparisons tables. Source settings, frame controls, measurement-start controls, original report JSON, labels/context, import time, configured policies and findings are retained. Parameter changes use effective/requested tuning values, not frame IDs, timestamps or control history timing. Full provenance remains separately available.

PNG/report/log bytes are stored as SQLite BLOBs with SHA-256 hashes. Moving/deleting original capture folders does not break archived evidence. Import validates the complete selected file set before a single source/run/metric/artifact/finding transaction; write failures roll back the whole import. Identical evidence is deduplicated; importing it under a different context/acknowledgment is rejected rather than silently reinterpreted. Reimporting identical evidence returns its original ID/label. Runs/artifacts/metrics are immutable through this CLI; notes can be appended and baselines deliberately replaced.

Connections enable foreign keys, wait at most three seconds for database locks, reject unknown schema versions and close deterministically. Export opens a read transaction so concurrent notes/metadata cannot mix different snapshots. History grows with imports; no automatic purge or background database job is installed. The database is local and not encrypted. Hashes establish retained byte consistency, not authenticity or a tamper-proof database.

## Eligibility and measurement policy

Baselines need complete evidence and controlled-condition acknowledgment. Webcam baselines require a known recorded identity; the native `Unknown; controls disabled` sentinel is rejected. All selected frames across diagnostic cycles must identify the same webcam. Missing/mixed identity is retained as an observation but cannot serve as a baseline or comparable candidate. Synthetic identity is the nominal deterministic model even if an injected open failure prevents a first frame; this allows a genuine synthetic open-failure regression to compare against the healthy model baseline.

Comparison requires matching kind, source/device identity and context. Image comparisons additionally require matching dimensions, ROI, synthetic scene/settings and exact metric definitions. Diagnostic comparisons require the same configured duration/cycles/thresholds/protocol; intentional synthetic fault settings may differ and are listed as parameter changes. A completed supervisor with exit 2/crash or a mismatched pass/exit outcome remains incomplete; exit 0 and diagnostic-finding exit 1 are normal completed outcomes. Incomplete evidence is archivable but ineligible for baseline/controlled comparison.

Temporal RMS uses its own measurement-start controls, ROI/sample count and device identity. Temporal rows are incomparable if provenance is unknown, comes from an earlier capture run or a different current source, or differs in geometry/sample scope. Changes in measurement-start actuator values are visible even when current-frame controls match. These temporal-only restrictions do not suppress otherwise comparable raw image measurements. Software-WB metrics have a separate `software_wb.` prefix and known post-capture algorithm/stage; raw and corrected stages are not silently substituted.

Without a policy, compatible measurements are shown as observations with deltas and no quality verdict. A policy maps exact metric names to `direction`, absolute nonnegative `tolerance`, and a `target` only for target-direction rules. For example:

```json
{"raw.mean_dn":{"direction":"target","target":128,"tolerance":5}}
```

For `lower`, degradation is candidate minus baseline; for `higher`, baseline minus candidate; for `target`, it is the increase in absolute distance from the named target. Only degradation strictly greater than tolerance is a regression; the boundary passes. A missing/incompatible configured metric blocks evaluation. Unconfigured metrics receive no judgment, and incomparable rows have null deltas. `pass` means within the configured measurement tolerances, not universally good image quality. The supplied image policy is an example (brightness target plus clipping percentage-point tolerances), not a calibrated camera acceptance standard. No default sharpness-improvement claim is made; texture/noise/scale can increase Laplacian variance.

## Investigation reports and findings

`export` reserves a unique `report-*` directory containing `report.json`, `report.html`, `manifest.json` and `investigation.zip`. HTML uses no network assets or JavaScript; selected PNGs are embedded, text is escaped, values/deltas/policies/parameter changes are shown, and original settings remain available. Bar scales are separate per metric. ZIP contains both reports and selected original artifacts under run-specific paths. The manifest hashes every other ZIP entry; it does not hash itself. Export rechecks retained artifact hashes and removes only its newly reserved directory on failure. ZIP/extracted report files are not a signed or crash-atomic release package.

Findings are separated as observation, hypothesis and confirmed_cause. Imported outcomes are observations. User notes preserve their declared level and are explicitly labeled user-recorded, not independently verified by this tool:

```powershell
python scripts/tuning_reports.py --db captures/history.sqlite3 note RUN_ID --level hypothesis --text 'Exposure may explain the change; verify with controlled capture.'
python scripts/tuning_reports.py --db captures/history.sqlite3 note RUN_ID --level confirmed_cause --text 'Known synthetic fixture cause' --evidence analysis.json --verification 'Repeat the controlled model change and record the result; simulation only.'
```

A confirmed-cause record requires a retained artifact name and a verification procedure/result. That requirement does not automatically establish physical truth. These packages are practice technical feedback, not actual external-vendor collaboration.

## Limits and verification

Each imported file is capped at 16 MiB, the selected bundle at 128 MiB/1024 files. Selected final images/reports are retained; supervisor logs/checkpoints are included only through a supervisor import. Paths must be relative within the supplied bundle; traversal, symlink escape and unsafe archive names are rejected. JSON requires finite numbers, unique keys and supported schema/shape; analysis histograms/ROI/ranges and raw/software-WB PNG headers/geometry are validated. Diagnostic/reference PNGs are retained and hashed without recomputing or validating their decoded geometry. Pixel metrics are retained from the native report, not recomputed by Python; PNG header checks do not constitute a full decoder validation. Importing files while a run is still writing them may fail; prefer completed bundles or completed watchdog output.

Per-run work is bounded; total history size grows deliberately. Large exports and filesystem I/O are synchronous CLI operations and can be slow. They run outside the desktop capture/UI process. No new capture/control/hardware behavior is established. Source settings, images and diagnostic counts retain the M1–M5 limitations. Physical webcam tuning, long hardware soak, transport losses and driver recovery remain unverified.

The CTest `tuning_reporting` case runs deterministic storage/rollback, dedup/reopen, policy/gate, temporal/device-provenance, escaping/ZIP/hash/cleanup, CLI and actual native diagnostic/watchdog integration checks. Actual desktop-generated bundles were also imported/exported. Visual browser verification of HTML was blocked by the tool's file-URL policy; structure, embedded PNGs, escaping and ZIP CRC/hashes were checked programmatically. Open `report.html` locally for visual review.

Official references: [Python sqlite3 transactions/connection context](https://docs.python.org/3.11/library/sqlite3.html#how-to-use-the-connection-context-manager), [HTML escaping](https://docs.python.org/3.11/library/html.html#html.escape), [ZIP writing](https://docs.python.org/3.11/library/zipfile.html#zipfile.ZipFile.writestr). The connection context commits/rolls back; the code separately closes the connection.

Milestone 7 adds optional C probe evidence to supervised imports. The importer finds fixed-name v4l2-probe.json/stderr inside the supplied session root; it does not follow arbitrary external paths from the manifest. Explicit Linux device paths override unused requested indices in identity/protocol. Optional backend/null-path metadata is normalized during protocol comparison so older baselines are not rejected solely by informational fields. Physical node identity remains scoped/unverified; unknown/mixed sources still cannot be controlled baselines.
