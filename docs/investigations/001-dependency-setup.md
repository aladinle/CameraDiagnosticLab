# Investigation 001 — Windows dependency configuration

Date: 2026-10-30. Environment: Windows x64, CMake 4.3.0, vcpkg baseline 80a18bee6a2dc9a56618d7743061ce3bf1adeeec, OpenCV 4.12.0#1.

## Symptoms

The first manifest install built GLFW/ImGui but OpenCV configure failed: `Could NOT find PkgConfig (missing: PKG_CONFIG_EXECUTABLE)`. The downloaded pkgconf executable itself ran and returned 2.5.1. Initial downloads were inside the repository, whose absolute path includes spaces. A separate normal-sandbox CMake configuration failed with MSBuild `Requested registry access is not allowed` during Windows SDK discovery.

## Hypotheses

The OpenCV port sets environment PKG_CONFIG to a tool path; the CMake lookup may parse a space-containing path incorrectly. The MSVC version warning may instead cause configuration trouble. Sandbox registry restrictions explain the separate MSBuild error.

## Evidence and interventions

- Inspected `.deps/buildtrees/opencv4/config-x64-windows-out.log`: fatal error is pkg-config lookup. The unknown MSVC 1951 message was a warning.
- Inspected the pinned port recipe: vcpkg_find_acquire_program(PKGCONFIG), then set ENV{PKG_CONFIG}. No upstream project source was edited.
- A command-line `--x-cmake-args` retry was rejected by vcpkg in manifest mode before building; this is not the selected setup.
- Re-ran install using vcpkg's normal download root, `C:/vcpkg/downloads`, leaving the manifest and library build/install destinations unchanged. Logs then reported Found PkgConfig at a no-space path; all packages built successfully, including OpenCV with the same MSVC version.
- Ran CMake configuration/build outside the execution sandbox after its registry read error. Both succeeded. These are agent-environment permission requirements, not additional normal user setup steps.

## Conclusion and limitations

Using the standard no-space download/tool cache resolves the observed OpenCV configure failure. This supports the path-handling hypothesis, but does not isolate the exact parser implementation or establish every path-with-spaces combination fails. README records the working commands. No vcpkg checkout update, global port edit, or dependency-version drift was needed.

Headless CTest and real-window smoke verification are recorded in docs/progress.md. Webcam availability is a separate hardware question, not established by this dependency build.
