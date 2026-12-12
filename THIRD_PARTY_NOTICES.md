# Third-party notices

Selected by vcpkg baseline `80a18bee6a2dc9a56618d7743061ce3bf1adeeec`, x64-windows, verified 2026-10-30. Full installed copyright/license texts are copied into third_party/licenses/ and must accompany redistribution. This inventory does not replace their terms.

| Component | Selected version | License / attribution | Use |
|---|---|---|---|
| Dear ImGui | 1.92.7 | MIT; Copyright 2014-2026 Omar Cornut; bundled stb notices in license text | UI + GLFW/OpenGL3 backends |
| GLFW | 3.4, port revision 1 | zlib/libpng-style (SPDX Zlib); Marcus Geelnard, Camilla Lowy and contributors | Window/context/input |
| OpenCV | 4.12.0, port revision 1 | Apache-2.0; OpenCV team/contributors; bundled component terms in notice | BGR capture, conversion, PNG |
| libpng | 1.6.56 | libpng-2.0; PNG reference library authors | PNG codec |
| zlib | 1.3.1 | Zlib; Jean-loup Gailly and Mark Adler | Compression |
| vcpkg-cmake | 2024-04-23 | MIT; Microsoft | Build helper |
| vcpkg-cmake-config | 2024-05-23 | MIT; Microsoft | Build helper |
| vcpkg-get-python-packages | 2025-04-05 | MIT; Microsoft | Build helper |

OpenGL is supplied by the operating system/graphics driver; it is not vendored. MSVC, Windows SDK, CMake 4.3.0, Git, Python 3.11 and vcpkg are development prerequisites/tools, not application-shipped libraries. vcpkg may acquire additional build tools (7-Zip, Ninja, MSYS2/pkgconf) under their upstream terms; do not distribute the .deps directory or tool caches as an application package. No FFmpeg, Qt, SQLite, or Python runtime is linked by this milestone.

OpenCV features deliberately selected: core, png, dshow, msmf. Linked modules: core, imgproc, imgcodecs, videoio; OpenCV may build required internal modules as well. Dear ImGui features: glfw-binding and opengl3-binding. GLFW is a direct dependency. Future dependency changes require refreshing this inventory and license copies.

## Official documentation consulted

- [vcpkg manifest tutorial](https://learn.microsoft.com/en-us/vcpkg/consume/manifest-mode) and [CMake integration](https://learn.microsoft.com/en-us/vcpkg/users/buildsystems/cmake-integration): manifest declares dependencies; toolchain integrates CMake. We explicitly install the manifest before configuration.
- [Dear ImGui GLFW/OpenGL3 example](https://github.com/ocornut/imgui/blob/v1.92.7/examples/example_glfw_opengl3/main.cpp): backend initialization, render loop, DPI scaling, shutdown.
- [GLFW 3.4 getting started](https://www.glfw.org/docs/3.4/quick.html): context ownership and termination.
- [OpenCV VideoCapture](https://docs.opencv.org/4.10.0/d8/dfe/classcv_1_1VideoCapture.html): read failure/empty-frame handling; stable API documentation, checked against installed 4.12 headers.
- [OpenCV licensing](https://opencv.org/license/): Apache-2.0 for modern OpenCV; full installed notice retained.

Dependency versions were read from the local pinned port manifests and confirmed in vcpkg_installed/vcpkg/status after successful installation. They are selected reproducible versions, not a claim about latest upstream releases.

Milestone 2 (2026-12-08): dependency versions/features are unchanged. Pipeline resource tests additionally use Windows SDK process-memory/handle APIs (Psapi); these are system APIs, with no new vendored package.

Additional official API reference consulted for Milestone 2: [OpenCV threading utilities](https://docs.opencv.org/4.9.0/db/de0/group__core__utils.html), checked against installed 4.12 headers. Executables set the process-wide OpenCV operation thread count before starting application workers.

Image Quality Analyzer (2026-12-09) uses the same pinned dependency versions and licenses. No plotting, JSON, testing, or database package was added. OpenCV core/imgproc/imgcodecs provide grayscale, statistics, Laplacian, deterministic RNG, and PNG encoding. JSON reports use a small local writer for the fixed report schema.

Official API references checked for metric definitions: [OpenCV image filtering/Laplacian](https://legacy-docs.opencv.org/4.x/d4/d86/group__imgproc__filter.html), [color conversions](https://github.com/opencv/opencv/blob/4.12.0/modules/imgproc/doc/colors.markdown), and installed OpenCV 4.12 headers. Exact parameter/border choices and limitations are documented in docs/metrics.md and verified using known images.

Camera Controls and Basic 3A (2026-12-09): package versions/features remain unchanged. Native control discovery uses Windows SDK DirectShow/COM headers (including WRL ComPtr) and system import libraries ole32, oleaut32 and strmiids. No additional vendored library was introduced. SDK terms apply to development tools; system APIs are not copied into this repository. Microsoft documents DirectShow as legacy; the existing DSHOW capture is retained with explicit auxiliary-filter/hardware limitations. Official control/device/unit references are listed in docs/controls.md.

Automated Diagnostics (2026-12-09): existing C++/OpenCV package versions/features and licenses are unchanged. Python 3.8+ is an external runtime for the standard-library supervisor and CTest integration, not embedded/linked or redistributed by the native executable. The verified interpreter is Python 3.11.4; no pip package is used. Official timeout/cleanup reference: [Python subprocess.run](https://docs.python.org/3.11/library/subprocess.html#subprocess.run). C++17 filesystem/chrono/from_chars, existing OpenCV image comparison/PNG encoding and local fixed-schema JSON writing are reused.

Tuning and Reporting (2026-12-10): native package versions/features, vcpkg manifest and C++ links are unchanged. The companion uses the external Python standard library sqlite3, json, hashlib, html, zipfile, pathlib and unittest. Verified Python 3.11.4 exposes SQLite 3.42.0; runtime minimum is Python 3.8 / SQLite 3.24 for UPSERT. No pip package, SQLite server/library copy, JavaScript/charting package or bundled interpreter is added. SQLite is dedicated to the public domain by its authors ([official copyright statement](https://www.sqlite.org/copyright.html)); this repository uses the copy supplied by the external interpreter and does not redistribute it. Python/runtime distribution remains under its upstream terms. Official APIs consulted: [sqlite3 transactions/context/parameter binding](https://docs.python.org/3.11/library/sqlite3.html), [html.escape](https://docs.python.org/3.11/library/html.html#html.escape), and [ZipFile writing](https://docs.python.org/3.11/library/zipfile.html#zipfile.ZipFile.writestr).

## Linux / V4L2 runtime (Milestone 7, 2026-12-10)

The Windows vcpkg versions/features/license copies above are unchanged. Verified Linux dependencies are external Ubuntu 24.04.4 packages libopencv-core-dev, libopencv-imgproc-dev, libopencv-imgcodecs-dev and libopencv-videoio-dev, all 4.6.0+dfsg-13.1ubuntu1 (modern OpenCV Apache-2.0). GCC 13.3.0, CMake 3.28.3, Python 3.12.3 and linux-libc-dev 6.8.0-149.149 are build/runtime system prerequisites, not vendored copies. The running WSL2 kernel is 6.18.58.1-microsoft-standard-WSL2. No native SQLite, Qt, libcamera or new vcpkg package was introduced. No system/dependency binary is committed or packaged by this change.

The C utility includes the installed Linux UAPI videodev2.h. Its inspected SPDX identifier is ((GPL-2.0+ WITH Linux-syscall-note) OR BSD-3-Clause); project helper/utility code is newly written and does not copy a kernel driver. Kernel/UAPI headers are not redistributed here. Official API references and control units are linked in docs/linux-backend.md.

Ubuntu videoio links distribution codec dependencies: actual ldd showed libavcodec.so.60, libavformat.so.60 and libgstreamer-1.0.so.0, with no Qt library in the headless executable dependency list. This differs from the Windows vcpkg feature selection; the earlier Windows-only statement about FFmpeg must not be read as a Linux redistribution inventory. Distribution packages have their own bundled/transitive license terms and installed copyright files under /usr/share/doc; deploy using the appropriate architecture's package manager and review those terms before redistributing runtime binaries. This repository does not copy those distro libraries. No new HTML/plotting/Python package is added.

Real-webcam validation (2026-12-10) added no third-party dependency or version change. The COM guard uses the existing Windows SDK/ole32; the opt-in validation executable reuses existing OpenCV and workbench libraries. Private camera evidence is not part of the redistributed source package.

MC1 Camera Discovery and Selection (2026-12-10) adds no package or version change. Windows discovery uses existing Windows SDK DirectShow/property-bag interfaces and ole32/oleaut32/strmiids; the async/catalog implementation uses C++17 standard library. Linux manual backend dependencies are unchanged.

MC2 Concurrent Capture (2026-12-11) adds no dependency/version change. Fixed slots, shared_mutex/reservations and analysis context fencing use C++17 facilities and the existing OpenCV/DirectShow stack. No OpenCV vendor source or sensor driver was patched.

MC3 Multi-Camera Viewer (2026-12-11) adds no package/version change. Grid layout/rendering uses existing Dear ImGui, GLFW/OpenGL, OpenCV RGB frames and C++17 fixed arrays. No capture backend/vendor source or sensor driver changed.

MC4 Per-Camera Analysis and Controls (2026-12-11) adds no package/version change. Per-slot workspaces, dispatch/session ownership and bounded workers use C++17 and existing OpenCV/ImGui facilities. No vendor source or sensor driver changed.
