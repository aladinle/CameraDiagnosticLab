# Project instructions

Read docs/progress.md at session start; then inspect relevant code and tests. Code is authoritative. Preserve user changes. Use a development branch; never push, merge, or create remotes without approval.

## Scope and workflow
Implement one approved milestone at a time. Milestones 1–5 are authorized, accepted and published to GitHub main; the user passed review and approved merging all completed milestones on 2026-12-10. Milestone 6 is not authorized; wait for explicit approval before starting it. Use a development branch for requested fixes; codex/automated-camera-diagnostics is retained. Maintain roadmap, progress, learning, architecture, and dependency notices. Never claim unexecuted verification. Use an independent review agent at milestone end when available.

## Engineering
C++17, Dear ImGui, GLFW/OpenGL, OpenCV, CMake/CTest; no Qt. Keep capture, processing, UI, diagnostics, and reporting separate. Use RAII, explicit ownership, descriptive names, and small interfaces. All graphics calls belong to the main/context thread. Capture and processing belong to a worker. Published cv::Mat data must never be mutated; clone at the source boundary. Bound all asynchronous work. Document backend blocking limitations. Hardware claims require hardware evidence. Synthetic inputs and faults must be identified.

## Commands (PowerShell, repository root)
See README.md for initial dependency setup and exact configuration. Routine commands:
```powershell
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\camera_workbench.exe
```
Run deterministic headless tests after capture/lifecycle changes. Review correctness, synchronization, cleanup, responsiveness, errors, and documentation before milestone delivery. Do not add later milestones without approval.
