# Linux and Embedded Backend

## Verified environment and scope

Milestone 7 was built/tested in the existing Ubuntu 24.04.4 LTS WSL2 distro: x86_64, kernel 6.18.58.1-microsoft-standard-WSL2, GCC 13.3.0, CMake 3.28.3, Python 3.12.3 and Ubuntu OpenCV 4.6.0+dfsg-13.1ubuntu1. No `/dev/video*` node was present. Windows Release/DirectShow regression tests and controls GUI smoke also passed. Physical camera streaming, control response, unplug/replug, ARM hardware and Linux GUI operation are unverified.

The supported Linux capture interface is explicitly OpenCV `CAP_V4L2`, using video-node-centric **single-planar VIDEO_CAPTURE + STREAMING** devices. When DEVICE_CAPS is present, the opened node's device_caps is authoritative, not the aggregate capabilities. Metadata/output nodes, multi-planar-only devices and MC-centric pipelines are rejected with an explanation. A CSI/media-controller camera can require libcamera/topology/sub-device setup and is outside this implementation. USB capture is not sensor-driver development.

No OS privacy/permission settings, USB forwarding, udev rules, kernel modules, sensor registers or drivers were changed. Ubuntu component dependencies were installed for the build. Docker client was present but daemon stopped; it was not started. The existing Windows vcpkg manifest is unchanged and selects Windows capture features; the verified Linux route below uses distribution component packages.

## Native Linux build and run

Run from a Linux checkout/repository directory. These commands build headless native executables and all applicable tests; they do not need a graphics context or camera. Use a Linux-native build directory to avoid mixed Windows/DrvFS timestamp issues.

```bash
sudo apt-get update
sudo apt-get install --no-install-recommends gcc g++ make cmake python3 \
  libopencv-core-dev libopencv-imgproc-dev libopencv-imgcodecs-dev libopencv-videoio-dev
repo="$PWD"
build="$HOME/.cache/camera-workbench-build"
cmake -S "$repo" -B "$build" -DCMAKE_BUILD_TYPE=Release -DWORKBENCH_BUILD_GUI=OFF
cmake --build "$build" --parallel 4
ctest --test-dir "$build" --output-on-failure
python3 scripts/run_diagnostics.py --exe "$build/camera_diagnostics" --config configs/diagnostics-healthy.json --timeout 15
python3 scripts/run_diagnostics.py --exe "$build/camera_diagnostics" --config configs/diagnostics-soak.json --timeout 45
```

The component-library CMake fallback uses installed OpenCV 4 headers and exactly core/imgproc/imgcodecs/videoio shared libraries when OpenCVConfig.cmake is absent. It avoids installing the entire OpenCV meta-package's unrelated GUI modules. No Qt API or Qt library is used by this app. Distro videoio still has its own codec/GStreamer dependencies; see THIRD_PARTY_NOTICES.md.

The native GUI remains optional and requires the project's modern Dear ImGui (1.92.7)/GLFW/OpenGL dependencies and backend bindings. Ubuntu's older libimgui-dev is not a verified substitute. This session did not build or run the Linux GUI; the Linux-specific source selector/path input is present in code, while the shipped Windows GUI still uses DirectShow. Headless deployment is the verified route for Linux/embedded targets.

## PowerShell commands for this verified WSL setup

```powershell
$linuxRepo = '/mnt/d/Self Projects/C++ Apps/Camera Diagnostics and Image Tuning Workbench'
$linuxBuild = '/home/trung_le/.cache/camera-workbench-m7-01a18e05'
wsl -d Ubuntu --exec cmake -S $linuxRepo -B $linuxBuild -DWORKBENCH_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Release
wsl -d Ubuntu --exec cmake --build $linuxBuild --parallel 4
wsl -d Ubuntu --exec ctest --test-dir $linuxBuild --output-on-failure
wsl -d Ubuntu --exec python3 "$linuxRepo/scripts/run_diagnostics.py" --exe "$linuxBuild/camera_diagnostics" --config "$linuxRepo/configs/diagnostics-healthy.json" --output "$linuxRepo/captures/linux-diagnostics" --timeout 15
```

Change distro/home/repository paths on another machine. WSL listing/execution inside the agent sandbox initially returned E_ACCESSDENIED; outside-sandbox invocation of the existing distro worked. Initial builds under the Windows-mounted repository emitted GNU Make clock-skew warnings. A native user-cache build completed without those warnings. A `/tmp` build did not survive between WSL invocations here, so the persistent home cache was used instead; no system clock was changed.

## Device selection, controls and units

An empty device_path maps numeric camera_index to `/dev/videoN`. An explicit Linux path such as `/dev/video0` or a `/dev/v4l/by-id/...` alias overrides that requested index. Paths must begin `/dev/` and resolve to a character device. They are passed directly as arguments/paths, not interpreted by a shell. Windows rejects explicit device paths for webcam capture. Reports retain requested camera_index, explicit device_path and selected_capture_backend; selecting a backend does not prove an open succeeded. History uses the explicit path instead of the unused index for identity.

Before capture open, the node is queried for capability/identity; an auxiliary read/write nonblocking close-on-exec descriptor is reopened and checked around capture initialization and before writes. OpenCV still owns its own capture descriptor. Driver/card/bus_info/path/device-number identity is node/bus scoped, not a permanent serial or proof the same physical unit survived a reconnect. A replaced/invalid descriptor or path check rejects a write and asks for restart. All descriptors, ioctls and source destruction stay on the capture worker; capture releases before auxiliary controls. Published BGR/control snapshots remain immutable.

| App control | V4L2 standard control | Units / behavior |
|---|---|---|
| Exposure | EXPOSURE_ABSOLUTE | Linear 100 microseconds per unit, not DirectShow log2(seconds). Existing log2 AE is disabled for this hardware control. |
| Gain | GAIN | Driver-defined units, not calibrated dB/ISO. |
| White balance | WHITE_BALANCE_TEMPERATURE | Nominal Kelvin; physical color response unverified. |
| Focus | FOCUS_ABSOLUTE | Driver-defined lens position, not calibrated distance or verified autofocus. |

Automatic counterparts use EXPOSURE_AUTO menu or AUTOGAIN/AUTO_WHITE_BALANCE/FOCUS_AUTO booleans. Exposure manual requests select MANUAL (1); automatic requests prefer APERTURE_PRIORITY (3), then AUTO (0), only when the menu advertises the item. Readback modes 0/3 mean automatic exposure and 1/2 manual exposure; mode 2 can still have automatic iris. The bool view cannot represent all iris distinctions, which remain in the C probe's numeric mode readback.

If the standard auto controller is absent (EINVAL), direct writes of an active writable value are allowed, but reported mode remains unknown; the absence of a controller is not a manual-mode readback. Experiments requiring an observed mode remain disabled. An exposed controller with unreadable/ambiguous mode disables writes. Disabled/read-only/write-only/inactive/grabbed flags, finite integer/range/step checks and menu holes prevent invalid writes. Manual application may first change mode, then set the value after rediscovery. If the second step fails, actual readback is retained and the partial mode change is reported; this is not atomic rollback. A near-integer valid request is rounded before the int32 ioctl. Setter acceptance, backend readback and physical verification remain separate.

Existing focus scoring can operate when a manual writable range and observed mode permit the experiment. Two observed settling frames do not prove a physical lens settled. Existing focus restoration is an attempted request with acceptance/readback evidence, not proof of motion. Linux hardware AE is not enabled by reinterpreting linear units as log2. Software WB remains post-capture processing.

## Small C capability/control utility

`v4l2_probe` is Linux-only, C11/UAPI-based and does not depend on OpenCV or graphics. It reports QUERYCAP driver/card/bus/capability flags and eight named standard control ranges/defaults/flags/readbacks. It is not an exhaustive inventory of every vendor/compound control. Read-only probing is the default:

```bash
"$build/v4l2_probe" --help
"$build/v4l2_probe" --device /dev/video0
```

No-device/non-video/permission errors are structured JSON, exit 1; invalid arguments exit 2. Successful query exits 0 even if some optional controls are unavailable. physical_behavior_verified is always false. UTF-8 path aliases round-trip through JSON. The helper retries EINTR at most eight times, but an individual driver call can still block.

`--set NAME INTEGER` explicitly writes exactly one discovered standard control; it does not automatically change another control's mode or restore original values. For a device whose discovered menu/range actually permits these values, manual exposure would use separate deliberate calls:

```bash
"$build/v4l2_probe" --device /dev/video0 --set exposure_auto 1
"$build/v4l2_probe" --device /dev/video0 --set exposure_absolute 100
```

Here 100 means 10 ms; the driver can limit it by frame interval. Each call validates discovered range/step/flags/menu and reports request acceptance separately from subsequent values. Writes can persist globally beyond fd close. No real control write was performed in this environment.

## Diagnostic and history integration

Edit configs/diagnostics-linux-webcam.json to a real readable supported device, then run:

```bash
python3 scripts/run_diagnostics.py --exe "$build/camera_diagnostics" \
  --v4l2-probe "$build/v4l2_probe" --config configs/diagnostics-linux-webcam.json --timeout 10
```

The optional preflight invokes only the probe's read-only form, stores v4l2-probe.json/stderr alongside the supervisor session, then attempts normal diagnostics. Probe status/exit and native outcome are separate evidence; a native pass does not certify physical behavior or erase a preflight issue. The probe uses at most five seconds of the same process-time budget, leaving the remainder for native diagnostics. Process creation/OS/driver operations are still not universally cancellable. If preflight exhausts the budget before native report creation, original supervisor/probe logs remain, but history import still requires a native report as in Milestone 6.

Supervised imports retain the two probe artifacts when present. Optional backend labels/null path metadata are normalized out of protocol compatibility, so an older baseline is not blocked solely by added metadata. An explicit path overrides an unused numeric index in identity/protocol. Unknown/mixed webcam identities remain ineligible for controlled baselines. A whole Linux-created session can be imported on Windows: the importer finds its contained report instead of following old absolute Linux paths.

The actual no-camera session is captures/linux-camera-check/session-5xkzbkq7: C probe reports open/ENOENT for /dev/video0, native capture reports a V4L2 open error, supervisor completes with expected exit 1 and joined workers. Import into captures/linux-validation/history.sqlite3 and offline package export succeeded on Windows, retaining six original artifacts including probe JSON/stderr. This is unavailable-device/error evidence, not successful hardware capture.

## Deployment, troubleshooting and evidence limits

Use a supported existing USB/UVC/V4L2 driver exposing a video-node-centric single-planar streaming node and an OpenCV-supported BGR-decodable format. On an embedded Linux board, build natively with its compiler/architecture-specific OpenCV/runtime libraries. Do not copy Windows DLLs or assume these x86_64 tests establish ARM or CSI support. This milestone does not install/configure a kernel driver or media graph.

If `/dev/video*` is absent under WSL, that is not evidence Windows has no camera. USB forwarding is a separate host setup; it was not performed. Review [Microsoft's WSL USB documentation](https://learn.microsoft.com/en-us/windows/wsl/connect-usb) for the actual device/environment. The app never changes camera privacy, user groups, udev permissions or forwarding settings. Permission denied, unsupported caps, metadata node, busy capture and decode errors remain explicit; manual restart requires old backend operations to return.

OpenCV capture and driver/control calls have no guaranteed cancellation deadline. Stop joins owned workers; the external supervisor can terminate its child process, which does not prove driver reset/recovery. Timestamps remain application read completion, not sensor exposure. Frame skips/gaps do not establish transport losses. Node fingerprint/readback never implies verified physical behavior.

Final native Linux build and 9/9 CTest passed. v4l2_contract uses explicitly SIMULATED ioctl callbacks for capability/flag/grid/menu/mode/readback/partial-write checks; /dev/null and missing-node failures exercise real system calls. linux_backend checks UTF-8 probe JSON, path/backend propagation, optional preflight and history ingestion. Synthetic Linux soak passed six 5-second observation cycles. Linux resource counters are not sampled: the soak reports lifecycle/accounting only, not memory/fd stability. Windows resource tests retain their original private-byte/handle checks.

Linux GUI rendering, physical capture/control response, lens settling, unplug/replug, wedged-driver cancellation and embedded-board performance remain unverified. Stop before Milestone 8; sensor-driver learning/changes require suitable hardware and a separately approved plan.

Official references consulted: [QUERYCAP/device_caps](https://docs.kernel.org/userspace-api/media/v4l/vidioc-querycap.html), [capture interfaces](https://docs.kernel.org/userspace-api/media/v4l/dev-capture.html), [video-node versus MC-centric devices](https://docs.kernel.org/userspace-api/media/v4l/open.html), [controls/flags](https://docs.kernel.org/userspace-api/media/v4l/control.html), [query/menu controls](https://docs.kernel.org/userspace-api/media/v4l/vidioc-queryctrl.html), [camera units/modes](https://docs.kernel.org/userspace-api/media/v4l/ext-ctrls-camera.html).
