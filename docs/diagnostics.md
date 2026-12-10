# Automated Diagnostics

## Entry points and configuration

`camera_diagnostics` is a separate headless C++ executable reusing workbench_core. It does not link the desktop UI or require a graphics context. Python 3.8+ is needed for the supervisor and six-case CTest suite; the native executable can run without Python. The GUI is unchanged and has no fault injection controls.

Use `python scripts/run_diagnostics.py --config configs/diagnostics-healthy.json --timeout 15`. The script accepts `--exe`, `--config`, `--output`, `--timeout` and optional Linux `--v4l2-probe`; it emits a structured supervisor result. A config is a JSON object whose keys map to native CLI options below. Unknown keys and wrong types are rejected. Native validation enforces ranges before opening a source. No external Python packages, JSON parser library or shell command construction are used.

Python callers can import `run_diagnostics` from `scripts/run_diagnostics.py` and call `run_diagnostics(executable, config, output, timeout)`. It returns a dictionary including status, exit_code, report_path, checkpoint_reports and evidence_directory. Use an absolute executable path outside the repository working directory. Relative CLI/config/output paths use the caller's working directory.

| JSON key / CLI option | Default | Meaning and range |
|---|---|---|
| source | synthetic | synthetic or webcam |
| camera_index | 0 | Nonnegative numeric webcam index; explicit Linux device_path overrides it |
| device_path | empty | Linux /dev character-device path; empty maps index to /dev/videoN. Windows webcam rejects a nonempty path. |
| scene | moving | moving, static (gray/noise), focus (static chart); synthetic only |
| noise_sigma / seed | 8 / 12345 | Static scene sigma 0..32 DN, seed 0..2147483647; irrelevant scene settings exported null |
| duration_ms | 1000 | Observation budget per run, 1..600000 ms; includes startup |
| cycles | 1 | 1..100 independent start/stop cycles |
| startup_ms | 2000 | First processed-frame deadline, 1..10000 ms |
| gap_ms | 250 | No-new-observation deadline and observed read-completion gap threshold, 1..10000 ms |
| expect_motion | false | Caller expects changing images; enables frozen suspicion |
| frozen_frames | 5 | 2..10000 consecutive near-identical observed frames |
| frozen_epsilon | 0 | Mean absolute BGR channel difference threshold, finite 0..255 DN |
| recover | false | After a failed run, restart the same session with injection disabled |
| open_error | false | Inject synthetic open exception |
| error_at / empty_at | -1 / -1 | Throw read exception or return empty BGR at zero-based read attempt; -1 disables, maximum 1000000 |
| freeze_at | -1 | From this attempt onward repeatedly return the same copied model frame; -1 disables |
| delay_every / delay_ms | 0 / 0 | Delay each Nth read attempt by 1..5000 ms; both must be positive or both zero; N <=1000000 |

Boolean native options are presence flags (e.g. `--expect-motion`); other options take values and use dashes (`--duration-ms`). Total configured observation time, including all possible recovery runs, is limited to 600000 ms. Startup/gap checks do not extend a short run: ending with no observed frame is a finding. Python process timeout must be 0.05..900 seconds and must exceed the planned work plus startup, join and evidence overhead. The 30-second soak example uses timeout 45; the default 30 is unsuitable for that example.

Faults are rejected for webcam input before camera access. Schedules are deterministic in attempted-read indices, not exact wall-clock timestamps. Delay sleeps are finite and scheduler-dependent. Combined effects apply delay, error/empty, then freeze. Each cycle resets the source/fault counter. Clean recovery disables all injected faults and resets model frames/control defaults; it is a software restart test, not unplug/replug or recovery from a physically wedged driver.

## Observation semantics

The owner polls the existing latest processed-frame mailbox every approximately 2 ms. It counts each frame ID once, retains first/last/finding images and checks ordered monotonic read-completion times. IDs skipped by this consumer and queue/mailbox drops are application observations, not measured camera/USB transport losses. The detector can miss a short event between observed frames; no full camera-frame audit is claimed.

A missing observation means no first processed frame within startup_ms, no new processed frame within gap_ms, or no frame by run end. A delayed observation means two observed frames have read-completion timestamps farther apart than gap_ms. Skipped frames, processing, I/O/checkpoint work and scheduling can contribute; findings do not isolate a hardware root cause. Capture/open/read/processing exceptions use the existing session error path and are retained verbatim. Evidence PNG/checkpoint work runs on the diagnostic owner, not the capture worker; it can itself delay mailbox observation.

Frozen checking uses full decoded BGR images: mean absolute channel difference <= frozen_epsilon increases the consecutive-similarity streak. A changed image resets it. Static scenes with expect_motion=false retain similarity counts without failing. With expect_motion=true the same evidence raises frozen_suspected, never a confirmed frozen camera. Motion expectation is caller acknowledgment, not automatic scene validation. Compression/noise may hide a freeze; very slow motion or a large epsilon may create false suspicion. No sensor frame counter or exposure metadata is available.

## Results and failure evidence

Each Python invocation reserves a unique session directory, writing supervisor.json before launch and after completion, stdout.log and stderr.log. The native process reserves a unique diagnostic directory, initially writes an incomplete report, updates completed-cycle evidence, and marks complete=true only after all requested cycles/recoveries finish. Reports include source settings, synthetic fault schedule and per-run active flag, thresholds, system wall-clock report time, ordered application timestamps, frame IDs/geometry, control identity/evidence, bounded event logs, findings and joined pipeline counters. First/last/finding PNGs each identify their frame and read-completion/processed timestamps. A successful clean recovery does not erase an original finding or turn the overall result into pass.

Each active run also saves an incomplete checkpoint under active-run-N at first observed frame, new finding/error events, and before stop/join. The supervisor lists these paths. A watchdog kill after receiving frames can therefore retain observed timestamps/images even when join never returns. A hang before the first frame has configuration/log evidence but no captured image. Checkpoints set workers_joined=false, terminal_state=null and pipeline=null until an actual join; they are never final results. Filesystem operations, JSON truncation/PNG writes and OS process creation are not crash-atomic or universally time-bounded; abrupt termination can leave a partial file. Do not infer successful worker cleanup from a killed process.

At most 16 summary events and three selected frames are retained per active run. Completed runs persist images and release all frame references, including CaptureStatus.latest; only scalar metadata/JSON and bounded control history remain. At most 200 runs (100 cycles plus recovery) and 600 final PNGs plus active checkpoint images can be written. Logs are redirected to files; backend stderr volume is not assumed bounded. Output directories are never reused or deleted by the runner.

Exit codes: 0 = all observations pass, 1 = diagnostic finding (including deliberate injections), 2 = invalid configuration/I/O/launch error, 3 = supervisor process timeout. A native crash is preserved as its raw child exit code in supervisor.json; the script maps other CLI exit codes to 2. Incomplete reports must not be treated as pass based on a partial passed field. The supervisor's passed flag requires native exit 0.

## Timeouts and limitations

Native deadlines are cooperative. CaptureSession.stop joins its workers and cannot interrupt arbitrary DirectShow/OpenCV/driver calls. The Python supervisor uses subprocess.run(timeout=...), which kills and waits for its native child on timeout; it does not reset the driver or guarantee camera hardware recovery. This executable launches no child processes. A wedged OS/driver or process creation/filesystem issue is beyond the user-space deadline guarantee.

Physical webcam success, disconnect recovery, frozen hardware behavior, real transport losses and hardware soak remain unverified. Existing decoded-image, auxiliary-filter, application timestamp and blocking-I/O limitations remain. No SQLite, HTML comparison, tuning regression database, multi-camera, Linux or sensor-driver feature is added.

Official API reference: [Python 3.11 subprocess](https://docs.python.org/3.11/library/subprocess.html#subprocess.run), consulted for timeout kill/wait behavior. Installed OpenCV/C++17 APIs and the existing capture interface are reused; dependency versions are unchanged.

Milestone 7 integration: Linux capture selects CAP_V4L2 explicitly and native diagnostics identify application version 0.7.0. The optional --v4l2-probe EXE preflight is read-only, uses at most five seconds of the same outer process budget and retains v4l2-probe.json/stderr with separate status. Native overall outcome remains independently reported; it does not certify physical behavior or erase a failed probe. History import includes those artifacts for supervised sessions. See linux-backend.md for node suitability, units, permissions/WSL troubleshooting and verified Linux build commands.
