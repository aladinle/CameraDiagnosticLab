# Camera Diagnostics and Image Tuning Workbench

A C++17 desktop camera learning lab. Milestones 1–2 provide deterministic 640x480 synthetic video, optional webcam preview, start/stop, a bounded three-frame processing queue, application drop/timing indicators, measured capture FPS, and PNG stills with source metadata. No Qt, new hardware, Python packages, or SQLite required.

## Windows prerequisites

Install Visual Studio C++ desktop workload with Windows SDK, Git, CMake 4.3.0 for the VS 2026 commands below, and vcpkg (the project itself requires CMake >=3.24 with a compatible generator). This session found CMake 4.3.0, VS 2022/MSVC 19.44 and VS 2026/MSVC 19.51, Python 3.11; vcpkg selected VS 2026 for dependencies. The verified application build uses that same VS 2026 generator. Use a vcpkg path without spaces (here C:\vcpkg); see investigation below.

## Reproducible PowerShell commands

Run from the repository root. Dependency versions are pinned by vcpkg.json's baseline. First build downloads/compiles dependencies and can take several minutes. vcpkg uses its normal download/tool and binary caches; library/build outputs below stay in the project.

```powershell
Set-Location 'D:\Self Projects\C++ Apps\Camera Diagnostics and Image Tuning Workbench'
$env:VCPKG_ROOT = 'C:\vcpkg'
& "$env:VCPKG_ROOT\vcpkg.exe" install --triplet x64-windows --x-install-root="$PWD/vcpkg_installed" --x-buildtrees-root="$PWD/.deps/buildtrees" --x-packages-root="$PWD/.deps/packages"
if ($LASTEXITCODE -ne 0) { throw 'Dependency installation failed' }
cmake -S . -B build -G 'Visual Studio 18 2026' -A x64 "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" "-DVCPKG_INSTALLED_DIR=$PWD/vcpkg_installed" -DVCPKG_MANIFEST_INSTALL=OFF
if ($LASTEXITCODE -ne 0) { throw 'Configuration failed' }
cmake --build build --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
ctest --test-dir build -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
.\build\Release\camera_workbench.exe
```

For VS 2022 use a fresh build folder and generator `Visual Studio 17 2022`; that combination has not been verified here. Do not change generators inside an existing build folder. vcpkg manifest mode is still used for the explicit install; `VCPKG_MANIFEST_INSTALL=OFF` only prevents CMake repeating that step. On a new machine clone microsoft/vcpkg into C:\vcpkg and run its bootstrap-vcpkg.bat first. The baseline in the manifest must exist in that checkout.

Optional real-window smoke test (automatically starts synthetic input, saves a PNG, requires advancing video, then closes):
```powershell
.\build\Release\camera_workbench.exe --smoke-test
```
Headless-only build: append `-DWORKBENCH_BUILD_GUI=OFF` to configure in a separate build directory. Core CTest needs no OpenGL context or camera. vcpkg copies runtime DLLs beside the executables during the build.

## Using the viewer

Select Synthetic, then Start capture. Bars and a moving target reset deterministically on restart. Stop retains the last image, labeled as such. Source selection is disabled until capture stops. Webcam uses a numeric device index and Windows DirectShow; discovery and controls belong to later milestones. Camera resolution is backend-selected and shown from actual frames.

Enter a UTF-8 output directory (relative paths use the process working directory), then Save still PNG. The save runs asynchronously; one save may be pending. Each capture gets a unique subdirectory containing `frame.png` and `metadata.json`. PNG uses original-resolution BGR pixels, independent of preview scaling. Metadata identifies synthetic/webcam, no injected faults, frame ID, dimensions, run ID, monotonic read/enqueue/processing times, timestamp meaning, and save wall-clock time. Monotonic values are meaningful within a running system and are not calendar timestamps. Output directory is editable per run; no settings database yet.

## Pipeline diagnostics and tests

Capture, processing, and graphics run on distinct threads. The executables set OpenCV to one internal thread at startup, so image operations stay within the application workers rather than starting nested processing pools. The capture-to-processing FIFO holds three waiting frames and drops the oldest waiting frame on overflow. A latest-frame mailbox feeds the UI. Counters distinguish processing overflow, mailbox replacements before UI pickup, and stop/error discards. Hardware and transport losses are unknown. Per-run IDs and steady-clock timestamps reset/group frames when restarting.

Timing shows queue residence, RGB conversion, read-to-processed, and read-to-CPU-display-submission latency. The last includes copy/queue/processing/UI work but excludes swap, compositor, scanout, and exposure. Values are latest samples; see docs/architecture.md for exact definitions and accounting. On a returned capture error, check/reconnect the source and press Start capture to reopen it. Automatic reconnect and stable hardware device IDs are not implemented.

CTest runs core checks, deterministic pipeline overflow/stop/recovery/failure checks, and a five-second warmed synthetic resource soak. No camera or graphics context is needed by those tests. The soak samples Windows private bytes and process handles, asserts queue bounds and frame accounting, and cycles source/worker lifetimes. A bounded sample is not proof of indefinite hardware stability.

For a longer local test (test executable only; allowed duration 1–600 seconds):
```powershell
.\build\Release\pipeline_tests.exe --soak-seconds 30
```

## Troubleshooting and limits

- Cannot open webcam: check the index, connection, other camera applications, and Windows camera permissions yourself. No permission settings are changed by this app.
- OpenGL 3.3 required; remote/headless desktops may not support it. Initialization errors go to stderr.
- Stop is asynchronous; closing waits for the driver to return and a pending save to finish. OpenCV DirectShow open/read calls have no portable cancellation deadline. A wedged driver can delay shutdown; hardware shutdown/recovery is unverified. Never detach a worker accessing destroyed objects.
- PNG save errors appear in the viewer. Choose a writable directory; long paths and disk-full behavior depend on Windows/filesystem configuration.
- Full manifest dependency licenses are under vcpkg_installed/x64-windows/share. Do not redistribute only this README as license compliance.
- OpenCV pkg-config failure with a download path containing spaces: use vcpkg's standard C:\vcpkg\downloads cache. See docs/investigations/001-dependency-setup.md.

See docs/architecture.md, docs/learning.md, docs/roadmap.md, and docs/progress.md. Milestone 3 requires review approval; no background continuation is scheduled.
