# Automated Diagnostics investigation — 2026-12-09

## Questions, observations and hypotheses

Can the existing capture pipeline be diagnosed from Python without requiring a window, hardware or new packages? Can we retain reproducible failure evidence while avoiding claims that mailbox skips prove sensor losses or repeated pixels prove a frozen camera?

A decoded-image consumer can observe missing/delayed processed frames, but it does not see every camera/transport frame. Static scenes can legitimately repeat. A cooperative C++ deadline cannot cancel arbitrary OpenCV/DirectShow calls; process supervision is needed for a separate user-space timeout boundary. Killing a process still does not establish physical driver recovery.

## Implementation choices

The separate camera_diagnostics executable links workbench_core with no desktop graphics dependency. Its owner observes the existing latest-frame mailbox; source open/read/destruction and processing remain on existing workers. A diagnostic-only synthetic source wrapper injects attempted-read-index open/read/empty/delay/freeze faults. The regular desktop/make_source path remains unchanged. No diagnostic camera-control writes occur.

Python standard-library JSON/config validation and an argument-array subprocess launch avoid another parser/package or shell construction. Native option/range checks occur before camera access. The supervisor records effective command/settings and logs in a unique directory before launch, then records exit, timeout or launch error. subprocess.run(timeout) kills/reaps its child. Native diagnostics launch no further processes. File/OS/driver operations remain outside a universal real-time guarantee.

Missing observation covers startup, no new processed frames within a gap, and no frames by run end. Delay uses read-completion timestamps between observed frames. Frozen suspicion requires caller expectation of motion, near-identical full BGR images and a configured consecutive streak. Report terminology never turns these observations into confirmed hardware causes.

## Review findings and fixes

Independent review found that persisted completed runs still retained pixels through CaptureStatus.latest. The report now clears that reference along with selected first/last/finding references, caching scalar metadata/JSON instead. Source/queue/latest ownership remains bounded during an active run.

The original report was written only after stop/join, which could lose all active-run image evidence on a driver hang. The diagnostic owner now saves a separate incomplete checkpoint at first frame, finding/error events and before join. A checkpoint uses a copy of shared ownership; report persistence cannot alter the observer. It retains selected PNGs/timestamps when the child is later killed.

Follow-up found that default terminal state/zero counters would be misleading in incomplete checkpoints. workers_joined remains false and terminal_state/pipeline/stop_join_ms are null until join. passed requires joined workers. First-frame counting now occurs before its checkpoint event. Static follow-up confirmed the corrections and documentation; no remaining actionable issue was reported. The reviewer did not execute tests; the primary agent did.

## Executed verification

- Final Release build/CMake regeneration succeeded with existing VS 2026/vcpkg environment and external Python 3.11.4 (minimum 3.8). MSBuild required access outside the sandbox for Windows SDK registry reads, as before.
- Final CTest: 6/6 passed, 18.19s total: core 2.15s, pipeline 1.21s, pipeline_soak 5.52s, analysis 0.55s, controls 3.02s, diagnostics 5.74s.
- Actual native-program integration checks cover three start/stop cycles, static-scene similarity without false failure, expected-motion synthetic freeze and identical first/last PNG bytes, open/read/empty errors, clean restart with faults disabled, delayed/startup missing observations, invalid typed/options/ranges, launch failure, Unicode paths, strict JSON, PNG 640x480, monotonic timestamps and joined frame accounting.
- A 0.7-second watchdog interrupts a 5000-ms synthetic read delay after two frames. Persistent session-k6hgpo3_ reports timeout/exit 3, root report incomplete, and an active checkpoint with observed count 2, PNG/captured timestamp present, workers_joined=false and terminal/pipeline/join-time null. This is a simulated finite blocking read, not a verified wedged hardware driver.
- Persistent failure/recovery session-f7b_t9e9 has an injected error at read attempt 5, five observed frames and a failed first run, followed by 30 observed frames and passed clean recovery. Aggregate exit remains 1 and report complete=true.
- Final configurable synthetic soak: six 5-second cycles, supervisor elapsed 30.219s, 150 observed/151 captured frames per cycle (900/906 total), queue peak 1/3 each cycle, maximum observed read-completion gap 50.7453 ms, stop/join samples 0.1593..0.3907 ms. Every run passed, complete=true. Evidence: captures/diagnostics/session-t82r60xr/supervisor.json and its native report. Counters reflect observation/checkpoint/shutdown boundaries, not physical frame loss.
- Controls real-window GUI smoke passed after adding the diagnostic/checkpoint path: simulated AE, nine-position focus/readback restore, software WB, export and clean shutdown. Later changes only clarified checkpoint count/join metadata; no UI code changed. No final manual GUI interaction or physical webcam testing is claimed.
- Source/docs/config/script UTF-8, whitespace and final evidence consistency checks cover tracked and newly added files. Original third-party license copies are preserved.

## Conclusions and limits

The authorized headless/Python interface, bounded observation, deterministic synthetic failures, static-scene-aware suspicion, lifecycle/recovery/soak and failure-evidence paths have runnable evidence. Actual hardware capture success, transport loss, frozen camera root causes, unplug/replug and physical driver recovery remain unverified. No claim of indefinite stability follows from finite synthetic/resource tests. Checkpoint/report/image writes are not crash-atomic and backend logs are file-backed without a volume cap. Read/completion timestamps are application timing, not exposure timing.

No new external package was introduced; Python remains an external automation/test runtime. M4 was published to GitHub main as 968ff9172aea8971e6bddf1e7ca1f370e7379bbe. Publication update (2026-12-10): user review passed; M5 was committed as 753816bbdd705f972fc7f0519a7878fadcd0976c and merged/pushed to GitHub main, with the remote hash verified. Pre-publication CTest passed 6/6 in 18.72s. Milestone 6 is not started.
