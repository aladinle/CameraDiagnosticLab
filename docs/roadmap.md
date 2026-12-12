# Roadmap

Each milestone ends with verification, review, updated learning notes, and explicit user approval before the next. Sessions target about two hours; this is learning guidance, not an execution cap.

1. **Camera Viewer Foundation (completed; accepted and published)**: ImGui window; synthetic/webcam selection; start/stop; aspect-correct preview; PNG still capture to configurable directory; source/state/resolution/measured FPS; useful failures; safe shutdown. Acceptance: build succeeds; GUI launches if permitted; hardware-free preview; saved PNG reopens at expected dimensions; repeated lifecycle/close tests; unavailable source does not crash; headless coverage; explicit GUI/hardware limitations.
2. **Reliable Capture Pipeline (completed; accepted and published)**: explicit processing boundary, bounded buffering/drop policy, IDs/monotonic timestamps, queue depth/application drops/latencies, repeated open/close, supported disconnect recovery, resource/soak checks. Do not infer transport losses from application drops.
3. **Image Quality Analyzer (accepted and published)**: histogram, brightness, clipping, documented sharpness, ROI, controlled noise, before/after, metric export. Verify deterministic images; distinguish scene texture from noise and sharpness from full quality.
4. **Camera Controls and Basic 3A (accepted and published)**: discover controls; requested versus backend-reported versus physically verified values; supported exposure/gain/WB/focus; AE experiment, software WB, supported focus sweep; histories/convergence. Explain units, disable unsupported controls, label simulations. Physical exposure differs from software brightness; software WB differs from ISP tuning; focus scoring differs from autofocus.
5. **Automated Diagnostics (accepted and published 2026-12-10)**: Python-callable headless interface, structured configurable tests, delays/errors, static-scene-aware frozen detection, labeled synthetic faults, recovery/soak tests, bounded timeouts, reproducible settings/logs/images.
6. **Tuning and Reporting (accepted and published)**: repeatable comparisons, SQLite history, regression baselines, JSON/HTML, investigation packages. Separate observations, hypotheses, confirmed causes. Vendor reports are practice only.
7. **Linux and Embedded Backend (accepted and published 2026-12-10)**: first inspect actual Linux/hardware and current official docs; select supported API; Linux backend, C capability/control utility, diagnostic integration, deployment/troubleshooting. USB capture is not sensor-driver development.
8. **Sensor Driver Learning Extension (awaiting approval and suitable hardware)**: requires suitable hardware and supported existing driver. Study modes/registers/controls/timing/streaming/responsibilities. Propose justified small change and validation plan before hardware behavior changes. Use documented registers, never invented values.

Video files may be added when useful after foundation review. Python automation is available in Milestone 5; SQLite history/baselines and offline reporting are available through the Milestone 6 companion. The Linux headless V4L2/C utility path is implemented; physical hardware/ARM and Linux GUI remain unverified. Sensor-driver work awaits separate approval.

## Post-publication hardware validation

M1–7 Windows webcam validation was authorized separately from M8 on 2026-12-10. See [actual result matrix](investigations/008-real-webcam-validation.md). Windows capture, image analysis/export, returned disconnect/reopen and report/history checks succeeded. Physical manual exposure/AE, fixed-settings temporal noise, unsupported native controls and Linux hardware are not blanket passes. M8 remains unapproved.

## Multi-Camera Testing (separate from Milestone 8)

The user approved this plan and authorized implementation of MC1 on 2026-12-10. Deliver one stage at a time; The user approved MC1 publication and authorized MC2 on 2026-12-11; MC2 was published as f7d0926 and MC3 was published as 33cd90b and MC4 publication and MC5 implementation were approved on 2026-12-11; later stages still wait.

| Stage | Scope | State |
|---|---|---|
| MC1 — Camera Discovery and Selection | Windows list/identity, select up to two devices, duplicate/unknown guards, identity-aware refresh; one preview | Implemented and independently reviewed on codex/camera-discovery-selection; accepted and published as 03a7294 on 2026-12-11. One real camera tested; multi-device cases use fixtures. |
| MC2 — Concurrent Capture | Independent capture pipelines and individual/all lifecycle controls | Implemented on codex/concurrent-camera-capture; verified/reviewed with one real + simulated peer and synthetic pairs; accepted and published as f7d0926 on 2026-12-11 |
| MC3 — Multi-Camera Viewer | Grid preview and per-camera diagnostics | Implemented on codex/multi-camera-viewer; verified and independently reviewed; accepted and published as 33cd90b on 2026-12-11 |
| MC4 — Per-Camera Analysis and Controls | Isolated ROI/reference/noise/WB/control routing | Implemented on codex/per-camera-analysis-controls; verified and independently reviewed; accepted for publication on 2026-12-11 |
| MC5 — Group Diagnostics and Reporting | Parallel supervised checks, grouped evidence/history/reports | Planned |
| MC6 — Hardware Validation and Delivery | Actual two-camera lifecycle/disconnect/soak/resource checks and independent review | Planned |

Initial target is two Windows cameras; higher counts depend on measurements. Concurrent capture does not promise synchronized exposure. Only one real webcam is available in the present session; deterministic multi-device fixtures do not establish two-camera hardware success. Milestone 8 sensor-driver work remains unapproved.
