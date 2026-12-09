# Investigation 002 — Pipeline reliability and resource sampling

Date: 2026-12-08. Scope: Milestone 2; synthetic/headless application behavior only.

## Symptoms and questions

Milestone 1 acquired and converted on one worker, so conversion time delayed the next capture. Its latest mailbox was bounded but had no application-drop accounting or processing/display latency evidence. How do overload, stop, and returned errors affect ownership? Can repeated source/worker creation retain resources?

## Hypotheses and controls

A separate processing worker and bounded FIFO should decouple acquisition while keeping memory bounded. Oldest-waiting eviction should favor fresh frames without mutating in-flight data. A latest display mailbox can skip processed frames independently. Test with controlled handshakes rather than scheduler timing assumptions. Simulate returned read and processing failures without claiming a hardware disconnect. Sample warmed process resources and directly assert source destruction/thread affinity and old-frame release.

## Evidence

- Exact overflow test: processor holds frame 0 while eight valid frames are admitted. Capacity-three FIFO keeps 5,6,7; processing outputs 0,5,6,7, with four processing drops. Without UI acquisition, four outputs create three display-mailbox skips. Counter conservation is checked under one snapshot lock.
- Stop with a full queue immediately clears/counts three waiting frames, then joins the producer and in-flight processor before Stopped. Tests verify returned disconnect errors release resources before Error and direct restart clears error/counters and increments run ID. Processing exceptions and invalid output format also release both workers.
- Fifty tracked source cycles verify one source destructor per open/read lifecycle on its capture thread. Existing core tests cover reused backend storage, immutable retained images, deterministic source reopen, and immediate shutdown during startup. Weak-reference checks verify old-run release after restart.
- Review found that initial queue timing included clone time and exact overflow tests needed a source/processor handshake. Added enqueue timestamps after cloning and the handshake before further reads. Independent static re-review found no remaining actionable issue.
- Final Release compilation succeeded. Final CTest: 3/3 passed, 13.84 seconds total. GUI smoke: 31 rendered frames, 14 distinct synthetic frames, PNG saved, CPU display submissions recorded, clean shutdown, exit 0. Smoke-generated 640x480 PNG header and JSON were independently checked; metadata timestamps ordered read <= enqueue <= processing start <= completion. Native visual inspection confirmed the new diagnostics layout; further manual input checks were interrupted by user input/window closure, so no claim is made about a full interactive M2 control pass.

## Resource experiment and correction

The initial five-second default-OpenCV soak passed. A longer default-pool run failed an assumed live-handle allowance: baseline/peak/final 208/235/209; private bytes 6094848/9297920/6340608. Measuring after every stop/join still showed transient variation: baseline/peak/final 225/239/225, highest joined sample 237. Both final handle counts returned near baseline, so these samples alone did not establish a retained-handle leak.

Installed OpenCV build logs identify `Parallel framework: Concurrency`. The official threading API documents serial OpenCV operations for thread count one. Configured cv::setNumThreads(1) once at each executable's startup, before application workers. The library does not change the global setting. This keeps the capture/processing concurrency explicit while avoiding nested image-processing pools. The experiment supports a runtime-pool explanation for earlier variability; individual handle types were not traced, so it does not prove the cause of every handle change.

The final check retains a peak private-memory allowance of baseline +32 MiB and a joined-handle allowance of baseline +2 after EVERY cycle. Active handle peaks are reported separately without an assumed fixed allocation count.

Final results with the selected application policy:

| Test | Runs / admitted frames | Max queue | Private bytes baseline / peak / final | Handles baseline / peak / final | Highest joined handles |
|---|---|---|---|---|---|
| 5-second CTest soak | 20 / 155 | 1 | 5840896 / 5906432 / 5840896 | 212 / 214 / 212 | 212 |
| 30-second soak | 117 / 933 | 1 | 5812224 / 6807552 / 5705728 | 208 / 210 / 208 | 208 |

The controlled overload tests, rather than the naturally light soak, separately exercised full queue depth three.

## Conclusions and limitations

Observed application queue bounds, counter accounting, synthetic recovery, and source/worker cleanup passed. Within the final 30-second test, joined handles stayed at baseline and private-memory peak was under 1 MiB above baseline. This is bounded evidence, not proof of indefinite leak freedom, physical webcam stability, transport integrity, disconnect/reconnect behavior, GPU stability, or stalled-driver cancellation. Manual restart after a returned camera error is supported; auto reconnect is not. Read timestamps and application skips cannot establish sensor exposure timing or camera losses.

## Reproduce (PowerShell, project root)

```powershell
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\pipeline_tests.exe --soak-seconds 30
.\build\Release\camera_workbench.exe --smoke-test
```

Official reference: [OpenCV utility/threading API](https://docs.opencv.org/4.9.0/db/de0/group__core__utils.html), checked against installed 4.12 headers and build logs. No dependency versions changed.
