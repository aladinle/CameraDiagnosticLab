"""Python-callable diagnostics supervisor. Standard library only; no shell invocation."""
import argparse
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile
import time


INTEGER_OPTIONS = {
    "camera_index", "duration_ms", "cycles", "startup_ms", "gap_ms", "frozen_frames",
    "seed", "error_at", "empty_at", "freeze_at", "delay_every", "delay_ms",
}
NUMBER_OPTIONS = {"noise_sigma", "frozen_epsilon"}
BOOLEAN_OPTIONS = {"expect_motion", "recover", "open_error"}
TEXT_OPTIONS = {"source", "scene", "device_path"}


def arguments(config):
    if not isinstance(config, dict):
        raise ValueError("Diagnostic configuration must be an object")
    result = []
    for key, value in config.items():
        option = "--" + key.replace("_", "-")
        if key in BOOLEAN_OPTIONS:
            if type(value) is not bool:
                raise ValueError(f"{key} must be boolean")
            if value:
                result.append(option)
            continue
        if key in INTEGER_OPTIONS:
            valid = type(value) is int
        elif key in NUMBER_OPTIONS:
            valid = type(value) in (int, float) and math.isfinite(value)
        elif key in TEXT_OPTIONS:
            valid = isinstance(value, str)
        else:
            raise ValueError(f"Unknown diagnostic option: {key}")
        if not valid:
            raise ValueError(f"Invalid value for {key}")
        result.extend([option, str(value)])
    return result


def run_diagnostics(executable, config, output="captures/diagnostics", timeout=30, probe_executable=None):
    """Return a supervisor result. A timeout kills/reaps this native child, not a driver reset."""
    if not math.isfinite(timeout) or not 0.05 <= timeout <= 900:
        raise ValueError("Process timeout must be finite, 0.05..900 seconds")
    native_arguments = arguments(config)
    if probe_executable and (not sys.platform.startswith("linux") or config.get("source") != "webcam"):
        raise ValueError("V4L2 probe evidence requires a Linux webcam configuration")
    executable = str(Path(executable).resolve())
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    directory = Path(tempfile.mkdtemp(prefix="session-", dir=output))
    command = [executable, "--output", str(directory), *native_arguments]
    started = time.monotonic()
    result = {
        "schema_version": 1, "status": "running", "passed": False,
        "started_unix_ms": time.time_ns() // 1_000_000,
        "config": config, "command": command, "timeout_seconds": timeout,
        "evidence_directory": str(directory), "report_path": None,
        "stdout": "stdout.log", "stderr": "stderr.log",
    }
    manifest = directory / "supervisor.json"

    def save():
        manifest.write_text(json.dumps(result, indent=2, allow_nan=False), encoding="utf-8")

    save()  # Reproducible command/config survive a native hang or crash.
    if probe_executable:
        probe_command = [str(Path(probe_executable).resolve()), "--device", config.get("device_path") or f"/dev/video{config.get('camera_index', 0)}"]
        probe = {"command": probe_command, "stdout": "v4l2-probe.json", "stderr": "v4l2-probe.stderr.log"}
        with (directory / probe["stdout"]).open("wb") as out, (directory / probe["stderr"]).open("wb") as err:
            try:
                observed = subprocess.run(probe_command, stdout=out, stderr=err, timeout=min(5, timeout), check=False)
                probe.update(status="completed", exit_code=observed.returncode)
            except subprocess.TimeoutExpired:
                probe.update(status="timeout", exit_code=3)
            except OSError as error:
                probe.update(status="launch_error", exit_code=2, error=str(error))
        result["device_probe"] = probe
        save()  # Probe is read-only evidence; native outcome remains separately reported.
    with (directory / "stdout.log").open("wb") as stdout, (directory / "stderr.log").open("wb") as stderr:
        try:
            remaining = timeout - (time.monotonic() - started)
            if remaining <= 0:
                raise subprocess.TimeoutExpired(command, timeout)
            completed = subprocess.run(command, stdout=stdout, stderr=stderr, timeout=remaining, check=False)
            result.update(status="completed", exit_code=completed.returncode)
        except subprocess.TimeoutExpired:
            # subprocess.run kills and waits for its child before raising TimeoutExpired.
            result.update(status="timeout", exit_code=3)
        except OSError as error:
            result.update(status="launch_error", exit_code=2, error=str(error))
    reports = list(directory.glob("diagnostic-*/report.json"))
    if reports:
        result["report_path"] = str(reports[0])
    result["checkpoint_reports"] = [str(p) for p in directory.glob("diagnostic-*/active-run-*/report.json")]
    result["elapsed_seconds"] = time.monotonic() - started
    result["passed"] = result["status"] == "completed" and result["exit_code"] == 0
    save()
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="build/Release/camera_diagnostics.exe" if sys.platform == "win32" else "build-linux/camera_diagnostics")
    parser.add_argument("--v4l2-probe", type=Path, help="Optional Linux read-only C device probe; capture JSON/stderr in this session")
    parser.add_argument("--config", type=Path, help="JSON object of native diagnostic options")
    parser.add_argument("--output", default="captures/diagnostics")
    parser.add_argument("--timeout", type=float, default=30)
    args = parser.parse_args()
    try:
        config = json.loads(args.config.read_text(encoding="utf-8-sig")) if args.config else {}
        result = run_diagnostics(args.exe, config, args.output, args.timeout, args.v4l2_probe)
    except (ValueError, OSError) as error:
        parser.error(str(error))
    print(json.dumps(result, indent=2, allow_nan=False))
    return result["exit_code"] if result["exit_code"] in (0, 1, 2, 3) else 2


if __name__ == "__main__":
    raise SystemExit(main())
