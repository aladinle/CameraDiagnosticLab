# Progress — 2026-12-08

## Current state

Milestone 1 approved and Milestone 2 authorized by the user on 2026-12-08. Milestone 2 is implemented and verified for synthetic input; awaiting user review before Milestone 3. Existing uncommitted Milestone 1 work was preserved in the current dev/milestone-1 checkout. No commit, remote, push, or merge performed. No continuation scheduled.

## Milestone 2 delivered

- Separate capture/source, queued processing, UI/display, and snapshot/reporting responsibilities. Capture worker owns source open/read/destruction and joins its processing worker before terminal state.
- Three-frame FIFO with oldest-waiting eviction; latest processed-frame mailbox with explicit UI pickup/submission. Immutable BGR ownership and worker RGB conversion retained.
- Per-run/frame IDs; monotonic read/enqueue/processing timestamps; queue depth/peak, processing/display application skips, stop/error discards, processing and CPU display-submission timing.
- Explicit manual restart after returned capture/processing errors; new run resets status/counters. Unsupported automatic reconnect and driver cancellation are documented.
- Deterministic queue/order/counter/stop/failure/recovery tests; 50 tracked source cycles; old-frame release; warmed five/30-second Windows memory/handle sampling.
- Executables set cv::setNumThreads(1) before workers, avoiding OpenCV's nested Concurrency processing pool. Core embedding callers own this global policy.
- Updated instructions, roadmap, architecture, learning, dependency notices (no new packages), and evidence investigation.

## Verification actually run for Milestone 2

- Installed CMake/CTest 4.3.0, VS 2026/MSVC and existing pinned vcpkg dependencies inspected; reused the previous build/dependency installation. MSBuild required elevated execution for Windows SDK registry reads, as in M1.
- CMake regenerated successfully; final Release compilation succeeded.
- Final CTest: 3/3 passed, 13.84 seconds total (core 5.22s, pipeline 3.08s, five-second soak 5.52s).
- Final 30-second synthetic soak passed: 117 start/stop runs, 933 admitted frames; maximum observed queue depth one. Windows private bytes baseline/peak/final 5812224/6807552/5705728; handles 208/210/208; every joined sample at most 208. Controlled tests separately exercised depth three and exact oldest-frame eviction.
- Final real-window smoke passed: 31 rendered frames, 14 distinct captured frames, PNG saved, display diagnostic submissions present, clean shutdown, exit 0. Earlier M2 smoke passes also succeeded before final OpenCV policy refinement.
- Smoke PNG/JSON independently checked at 640x480 with synthetic=true, no injected faults, run_id>0, and ordered read/enqueue/processing timestamps. Core tests independently reopen PNG and compare pixels.
- Native visual check confirmed Milestone 2 diagnostics layout. Further interactive checks were interrupted by user input/window closure; no full manual M2 interaction pass or successful webcam preview claimed.
- git diff --check ran without errors; because files are still untracked, this command alone does not check their complete contents. Source and documentation were separately inspected.

## Review and corrections

Independent static review and follow-up checked thread ownership, cleanup, error/lifecycle paths, accounting, UI semantics, and tests. Fixed scheduler-dependent exact queue tests, separated queue timestamp from capture-copy cost, and included algorithm directly. Reviewer verified corrections and the final startup threading policy, and found no further actionable code issue. Owner review checked final code/docs and runtime resource findings.

The first two 30-second resource attempts failed assumptions about default OpenCV runtime handle counts even though final counts returned near baseline. Build logs showed Concurrency backend. Selected serial OpenCV operations within the existing application workers; final CTest and 30-second checks pass. The resource check samples handles after every joined cycle and reports active peaks separately. Full observations, hypotheses, interventions, results, and limitations are recorded in investigations/002-pipeline-reliability.md.

## Remaining limitations

- Physical webcam success, unplug/reconnect, backend-specific recovery and hung-driver shutdown remain unverified. DirectShow open/read cannot be portably cancelled with a guaranteed deadline; Start recovery requires the old operation to return first.
- Application skips cannot establish camera/transport losses. Display latency ends at CPU rendering submission and excludes swap/compositor/scanout; timestamps do not mark exposure. No automatic reconnect or device discovery.
- Resource evidence covers bounded synthetic tests, not long-duration hardware/GPU soak or proof of leak freedom. External consumers must not retain unbounded shared frames.
- Startup DPI only; cross-monitor scaling deferred. Saves are not crash-atomic; blocked filesystem I/O may delay close.
- No Milestone 3 image-quality metrics, 3A, diagnostic product CLI/fault controls, SQLite/history, or Linux/embedded implementation added.

## Exact next task

Wait for user review of Milestone 2. Only after explicit approval, read AGENTS.md and this note, inspect processing/capture/tests, and implement Milestone 3 deterministic image metrics with documented assumptions. Do not begin Milestone 3 before approval.

## Previous milestone evidence

The following describes the historical Milestone 1 delivery; current state and next task above take precedence.

### Milestone 1 verification (historical, 2026-10-30)

- Installed development tools inspected: CMake/CTest 4.3.0, MSVC 19.44 and 19.51, Git, Python 3.11, vcpkg and existing OpenCV. Selected VS 2026/MSVC 19.51.36248.0 and Windows SDK 10.0.26100.0 for this build.
- Pinned manifest install succeeded (OpenCV core/png/dshow/msmf, GLFW and ImGui backends). Initial pkg-config path issue resolved using standard no-space vcpkg download cache. See investigations/001-dependency-setup.md.
- CMake configuration and Release compilation succeeded. Agent sandbox registry restrictions required elevated execution for MSBuild SDK discovery; no application-specific admin requirement.
- CTest: 1/1 passed, 14.26 seconds. Covers deterministic sequence/motion/reopen, odd-width strided BGR-to-RGB conversion, 20 capture cycles and retained immutable frames, double-start/repeated-stop, reused backend buffer, injected open failure and empty reads, negative webcam index, 20 immediate startup/destructor cycles, PNG pixel-exact roundtrip/dimensions, metadata, unique saves, invalid directory, empty image.
- Real-window GUI smoke passed: 31 UI-rendered frames, 15 distinct captured frames with increasing monotonic timestamps, PNG written, exit code 0. Repeated after DPI change with same successful counts. Final layout adjustment compiled successfully, passed the same smoke test (31 rendered / 15 distinct frames), and was tested interactively.
- Interactive native GUI verification using computer-use skill: final DPI-scaled layout, source selection/control availability, synthetic Start and approximately 30 fps preview, correct visible bar colors and 4:3 image, Stop retaining last frame (earlier build with same capture logic), Save button success on final build, close while synthetic capture active exit code 0.
- Final GUI-saved captures/capture-1793384754742447-0/frame.png inspected with image viewer; PNG header and JSON independently checked at 640x480 with synthetic=true. Core CTest separately decodes PNG and compares every pixel via OpenCV.
- A DirectShow open failure was observed during visual checks; error state remained usable. No successful physical camera preview was established. No changes to OS camera/privacy settings.

### Milestone 1 review (historical)

Independent static review agent checked correctness, thread safety, cleanup, responsiveness, and errors. Fixed all actionable findings: scheduler-dependent frame-zero test, metadata stream left open before Windows test directory deletion, smoke test accepting repeated renders of only one frame. Addressed Windows GL header portability for edge-clamp constant. Reviewer found no additional data race/cleanup-order defect. Separate owner review checked documentation versus implementation, source/frame labels, bounded saves/mailbox, exception cleanup, graphics context lifetime, DPI layout, and driver blocking caveat. Visual inspection found and fixed undersized DPI controls and a clipped Save button.
