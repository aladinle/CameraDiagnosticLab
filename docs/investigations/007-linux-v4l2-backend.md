# Linux / V4L2 backend investigation — 2026-12-10

## Questions and observations

What Linux environment/hardware is actually available, which capture API is supported, and which claims can be tested without a camera? Existing Ubuntu 24.04.4 LTS WSL2 is installed; Docker daemon is stopped. The distro reports GCC 13.3.0, CMake 3.28.3, Python 3.12.3, kernel 6.18.58.1-microsoft-standard-WSL2 and no /dev/video nodes. The initial Windows sandbox WSL listing returned E_ACCESSDENIED; outside-sandbox read-only invocation succeeded. No OS permissions/privacy/forwarding/kernel settings were modified.

OpenCV development components were absent. Installed the four Ubuntu component-dev packages (4.6.0+dfsg-13.1ubuntu1) instead of the full GUI meta-package. apt update reported an existing unrelated Hashicorp signing-key warning; no signing key was changed or validation bypassed. Native Linux CMake fallback finds the four component libraries/headers. Windows vcpkg remains unchanged.

## API choice and hypotheses

Official kernel QUERYCAP/open/capture/control/menu/unit documentation was read before implementation. Explicit CAP_V4L2 is appropriate for the scoped video-node-centric single-planar streaming API. device_caps describes the actual opened node when DEVICE_CAPS is present; aggregate capabilities can describe unrelated sibling functions. Metadata, multi-planar-only and MC-centric nodes require another configured pipeline and are not reported as supported. No actual UVC/camera capability was observed here.

OpenCV owns its capture descriptor; a second worker-owned descriptor queries/writes standard controls. Device path, device number, driver/card and bus_info provide node-scoped checks, not a permanent serial or proof of physical response. Linear exposure uses 100-microsecond units, so existing log2 AE is disabled instead of reusing the wrong units. Mode/value writes are sequential, not transactional. Missing standard auto-controller information does not become a reported manual mode.

## Implementation / review corrections

C11 helpers and v4l2_probe share capability/range/read/write/menu validation. The utility is read-only unless --set explicitly requests one named property. C++ maps exposure/gain/WB/focus and supported auto modes into existing requested/accepted/readback evidence. All native operations/destruction stay on capture worker; graphics remain on the UI thread. BGR is cloned before immutable publication, as before.

Static review found C++ helper/member name hiding, near-integer truncation, errno overwritten during readback, and high UTF-8 bytes escaped into mojibake. The implementation renames the helper, rounds validated integer requests, saves errno before readback and preserves UTF-8 bytes. Linux path input uses a separate visible label, avoiding clipping. Additional review confirmed mode absence remains null, focus experiments require observed mode, and Linux resource output does not present unsupported zero values as measurements. No remaining actionable code issue was reported in final follow-up; review was static.

Optional Python preflight runs only the C probe's read-only form. Its fixed JSON/stderr/status are retained separately from native outcome and use the same outer budget. Supervised history imports copy those contained files; explicit device path overrides unused index, and optional metadata is normalized so older protocols are not blocked solely by new labels. No arbitrary external manifest paths are followed.

## Build environment issue

Initial builds on /mnt/d succeeded but GNU Make warned about future timestamps/clock skew. A later /tmp directory was observed missing between WSL invocations; no root cause is claimed. A persistent native user-cache build at /home/trung_le/.cache/camera-workbench-m7-01a18e05 configured/compiled cleanly, without changing the OS clock. The final tests use that build. Linux GUI dependencies/rendering were not validated; headless deployment is the verified route.

## Executed verification

- Linux native C/C++ build passed with external Ubuntu OpenCV4.6 components. Final CTest 9/9 passed, 19.44s: core 1.74, pipeline 0.55, pipeline_soak 5.39, analysis 0.16, controls 2.63, diagnostics 5.79, tuning_reporting 2.94, v4l2_contract <0.01, linux_backend 0.22 seconds. Log persisted at captures/linux-validation/ctest-linux.txt.
- Windows Release build and 7/7 CTest passed in 22.31s (2.07/1.37/5.54/0.73/3.32/6.06/3.20s respectively). Windows controls real-window smoke passed simulated AE/focus/restore/WB/export/clean close. Subsequent Linux-only mode-evidence clarification changed no Windows-preprocessed behavior and passed final Linux tests.
- SIMULATED ioctl callbacks test single-planar/device_caps gates, node exclusions, access/inactive/grabbed flags, failed get, menu holes, grid/int32 arithmetic, rounding, mode-first writes/partial failures, errno, readback mismatch and unknown-mode evidence. These are deterministic backend contract tests, not hardware success.
- Actual /dev/null QUERYCAP failure and missing UTF-8 /dev path errors were tested. Optional preflight + native missing-node report + history import are exercised end-to-end.
- Linux synthetic six-cycle soak passed 30 seconds of configured observation (31.263s supervisor elapsed), 900 observed/923 captured frames, queue peak 1/3 and maximum observed read-completion gap 39.638323ms. More frames can be captured during checkpoint I/O before stop; these counters are not transport loss. Linux memory/fd sampling is unavailable, and only lifecycle/accounting is verified. Artifact: captures/linux-soak/session-6atoqaxp.
- Actual no-node session captures/linux-camera-check/session-5xkzbkq7 shows probe open/ENOENT and native V4L2 open failure for /dev/video0, expected exit1, joined workers and no fabricated frame. Windows SQLite import/export retained six original artifacts including probe JSON/stderr; package captures/linux-validation/reports/report-j_7ktkaf. Old Linux absolute paths did not need to exist on Windows.
- Native Linux dependency inspection showed Ubuntu libavcodec.so.60/libavformat.so.60/GStreamer linked by distro OpenCV, with no Qt library in this headless executable's dependency list. Installed UAPI videodev2.h SPDX is ((GPL-2.0+ WITH Linux-syscall-note) OR BSD-3-Clause). Versions/terms are recorded in THIRD_PARTY_NOTICES.md; distro runtime binaries are not redistributed here.

## Conclusions and limits

Explicit Linux backend/control mapping, C capability/control utility, diagnostics/history integration, reproducible headless build/tests and deployment documentation are implemented. Physical video capture/control/lens behavior, unplug/replug, driver cancellation/recovery, Linux GUI and ARM/CSI deployment remain unverified. WSL lacking /dev/video nodes does not prove Windows lacks a camera. No camera forwarding or driver/module/permission changes were attempted.

Blocking kernel/driver calls can delay stop despite nonblocking-open and bounded EINTR attempts. Process timeout does not establish a hardware reset. Identity/readback remain node-scoped observations; control writes can partially change mode/value. Existing application timestamps/drops/noise/quality assumptions remain. Synthetic finite tests do not prove indefinite memory/handle/hardware stability.

Milestone 6 was merged/published as 5e6f5c775384601f1e8f5743f3087d5099c322fb. Publication update (2026-12-10): the user approved merging Milestone 7; commit ad71de112647ad0a487cce6bf478a4ba9c77e37a was fast-forward merged/pushed and remote-verified. Publication rechecks passed Windows 7/7 (22.69s) and Linux 9/9 (21.29s). Milestone 8 needs separate approval, suitable hardware/driver documentation and an approved change/validation plan. USB capture is not sensor-driver development.
