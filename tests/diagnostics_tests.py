"""End-to-end headless contract, failure evidence and process watchdog checks."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from run_diagnostics import arguments, run_diagnostics


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def main():
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="camera-diagnostics-") as temp:
        def run(options, expected=1):
            config = {"duration_ms": 350, "gap_ms": 500, **options}
            result = run_diagnostics(exe, config, temp, timeout=10)
            require(result["status"] == "completed" and result["exit_code"] == expected, str(result))
            report = json.loads(Path(result["report_path"]).read_text(), parse_constant=lambda x: (_ for _ in ()).throw(ValueError(x)))
            require(report["complete"] and report["passed"] == (expected == 0), "Completion/pass contract")
            directory = Path(result["report_path"]).parent
            for r in report["runs"]:
                p = r["pipeline"]
                require(r["workers_joined"], "Completed run requires joined workers")
                require(p["queue_high_water"] <= 3, "Queue bound")
                require(p["captured"] == p["processed"] + p["processing_drops"] + p["shutdown_discards"] + p["processing_failures"], "Joined accounting")
                require(len(r["events"]) <= 16, "Bounded event evidence")
                for key in ("first", "last", "finding"):
                    evidence = r[key]
                    if evidence:
                        png = directory / evidence["image"]
                        require(struct.unpack(">II", png.read_bytes()[16:24]) == (640, 480), "Evidence dimensions")
                        require(evidence["processed_ns"] >= evidence["captured_ns"] > 0, "Evidence timestamps")
            return report, directory

        healthy, _ = run({"cycles": 3, "expect_motion": True}, 0)
        require(len(healthy["runs"]) == 3 and all(r["observed_frames"] > 1 for r in healthy["runs"]), "Lifecycle cycles")
        unicode_result = run_diagnostics(exe, {"duration_ms": 150}, Path(temp) / "kiểm thử ảnh", timeout=10)
        require(unicode_result["passed"] and Path(unicode_result["report_path"]).exists(), "Unicode evidence path")
        static, _ = run({"scene": "static", "noise_sigma": 0, "seed": 42}, 0)
        require(static["runs"][0]["near_identical_pairs"] > 2 and not static["runs"][0]["frozen_suspected"], "Static scene ambiguity")
        frozen, directory = run({"freeze_at": 0, "expect_motion": True, "frozen_frames": 4})
        r = frozen["runs"][0]
        require(r["frozen_suspected"] and r["injected_faults_active"], "Injected freeze detection")
        require((directory / r["first"]["image"]).read_bytes() == (directory / r["last"]["image"]).read_bytes(), "Deterministic frozen pixels")
        for fault in ({"error_at": 3}, {"empty_at": 0}, {"open_error": True}):
            report, _ = run({**fault, "recover": True})
            first, recovery = report["runs"]
            require(first["capture_error"] and not first["passed"], "Capture error evidence")
            require(recovery["recovery"] and recovery["passed"] and not recovery["injected_faults_active"], "Clean source restart")
        delayed, _ = run({"delay_every": 3, "delay_ms": 220, "duration_ms": 700, "gap_ms": 100})
        require(delayed["runs"][0]["delayed_observation"] and delayed["runs"][0]["missing_observation"], "Delayed and missing observation")
        missing, _ = run({"delay_every": 1, "delay_ms": 300, "startup_ms": 60, "duration_ms": 180})
        require(missing["runs"][0]["missing_observation"] and missing["runs"][0]["observed_frames"] == 0, "Startup missing timeout")
        for options in (["--source", "webcam", "--freeze-at", "0"], ["--gap-ms", "0"], ["--frozen-epsilon", "nan"], ["--cycles", "999"], ["--unknown", "1"]):
            completed = subprocess.run([str(exe), *options], capture_output=True, timeout=5)
            require(completed.returncode == 2, "Invalid input must fail before camera access")
        for invalid in ({"unknown": 1}, {"duration_ms": True}, {"recover": "false"}, {"frozen_epsilon": float("nan")}):
            try:
                arguments(invalid)
            except ValueError:
                pass
            else:
                raise AssertionError("Python config validation")
        timeout = run_diagnostics(exe, {"duration_ms": 1000, "delay_every": 3, "delay_ms": 5000}, temp, timeout=0.7)
        require(timeout["status"] == "timeout" and timeout["exit_code"] == 3 and timeout["elapsed_seconds"] < 3, "Process watchdog must kill and reap")
        require((Path(timeout["evidence_directory"]) / "supervisor.json").exists(), "Timeout reproducibility evidence")
        checkpoint_path = Path(timeout["checkpoint_reports"][0])
        checkpoint = json.loads(checkpoint_path.read_text())
        require(not checkpoint["complete"] and checkpoint["runs"][0]["first"]["captured_ns"] > 0, "Active-run timestamps survive watchdog")
        require(not checkpoint["runs"][0]["workers_joined"] and checkpoint["runs"][0]["terminal_state"] is None and checkpoint["runs"][0]["pipeline"] is None, "Unjoined checkpoint must not claim terminal evidence")
        require(checkpoint["runs"][0]["observed_frames"] > 0, "Checkpoint first frame count")
        require((checkpoint_path.parent / checkpoint["runs"][0]["first"]["image"]).exists(), "Active-run image survives watchdog")
        launch = run_diagnostics(exe.parent / "not-a-camera-executable.exe", {}, temp)
        require(launch["status"] == "launch_error" and launch["exit_code"] == 2, "Launch error evidence")
    print("PASS: diagnostic lifecycle, static/frozen/delayed/missing/errors, recovery, PNG/JSON, config validation and watchdog")


if __name__ == "__main__":
    main()
