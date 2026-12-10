"""Actual Linux CLI errors and source/report integration without camera hardware."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from run_diagnostics import run_diagnostics
from tuning_history import database, get_run, import_run


def main():
    probe, native = map(lambda p: str(Path(p).resolve()), sys.argv[1:3])
    for path, stage in [("/dev/camera-workbench-ảnh-missing", "open"), ("/dev/null", "querycap")]:
        result = subprocess.run([probe, "--device", path], capture_output=True, text=True, timeout=5)
        assert result.returncode == 1
        data = json.loads(result.stdout)
        assert data["device"] == path and data["stage"] == stage and not data["physical_behavior_verified"] and not data["simulated"]
    bad = subprocess.run([probe, "--set", "unknown", "1"], capture_output=True, timeout=5)
    assert bad.returncode == 2
    with tempfile.TemporaryDirectory(prefix="linux-camera-backend-") as temp:
        result = run_diagnostics(native, {"source": "webcam", "device_path": "/dev/camera-workbench-missing", "duration_ms": 150}, temp, 5, probe)
        assert result["exit_code"] == 1 and result["status"] == "completed"
        report = json.loads(Path(result["report_path"]).read_text())
        assert report["config"]["device_path"] == "/dev/camera-workbench-missing"
        assert report["config"]["selected_capture_backend"] == "opencv_v4l2"
        assert report["runs"][0]["capture_error"] and "V4L2 open" in report["runs"][0]["error"]
        assert result["device_probe"]["exit_code"] == 1
        with database(Path(temp) / "history.sqlite3") as connection:
            run_id = import_run(connection, Path(result["evidence_directory"]) / "supervisor.json", "Missing Linux node", "no-hardware-environment", False)
            stored = get_run(connection, run_id)
            assert stored["identity"]["device_path"] == "/dev/camera-workbench-missing"
            assert any(row["name"] == "v4l2-probe.json" for row in stored["artifacts"])
    print("PASS: Linux C probe JSON/Unicode/errno, explicit CAP_V4L2 missing-node path, diagnostics/history integration; no physical camera")


if __name__ == "__main__":
    main()
