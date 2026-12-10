"""SQLite, controlled comparison, offline package and actual diagnostic import contracts."""
import copy
import hashlib
import json
from pathlib import Path
import shutil
import sqlite3
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
import zlib

SCRIPTS = Path(__file__).resolve().parents[1] / "scripts"
sys.path.insert(0, str(SCRIPTS))
from run_diagnostics import run_diagnostics
from tuning_history import add_finding, compare, database, get_run, import_run, load_json, number, set_baseline
from tuning_reports import export_report


def write_json(path, value):
    path.write_text(json.dumps(value, allow_nan=False), encoding="utf-8")


def png(value):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 16, 12, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress((b"\0" + bytes([value]) * 48) * 12)) + chunk(b"IEND", b"")


class TuningTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="camera-tuning-")
        self.root = Path(self.temp.name)
        self.db = self.root / "lịch sử.sqlite3"

    def tearDown(self):
        self.temp.cleanup()

    def fixture(self, name, value=40, exposure=-4):
        directory = self.root / name
        directory.mkdir()
        current = {"source": "synthetic", "camera_index": 0, "run_id": 1, "frame_id": value,
                   "width": 16, "height": 12, "synthetic_settings": {"scene": "static_gray_noise", "configured_sigma_dn": 0, "seed": 12345}}
        histogram = [0] * 256
        histogram[value] = 192
        metrics = {"roi_xywh": [0, 0, 16, 12], "pixels": 192, "mean_dn": value, "spatial_stddev_dn": 0,
                   "min_dn": value, "max_dn": value, "shadow_percent_le5": 0, "highlight_percent_ge250": 0,
                   "laplacian_variance_dn2": 0, "histogram": histogram}
        controls = {"device_identity": "Deterministic synthetic source; no camera hardware", "backend": "SIMULATED",
                    "controls": [{"name": "Exposure", "backend_reported": exposure, "requested": exposure, "reported_auto": False, "units": "simulated log2 exposure"}]}
        report = {"schema_version": 1, "current": current, "metrics": metrics, "frame_controls": controls,
                  "analysis_error": "", "definitions": "BGR2GRAY8; isolated reflect101 ksize1 Laplacian population variance",
                  "temporal_variation": {"complete": False}}
        write_json(directory / "analysis.json", report)
        write_json(directory / "metadata.json", current)
        (directory / "frame.png").write_bytes(png(value))
        return directory / "analysis.json"

    def ingest(self, connection, path, **kwargs):
        return import_run(connection, path, kwargs.get("label", path.parent.name), kwargs.get("context", "fixed-scene-light-fixture-A"), kwargs.get("controlled", True))

    def test_transaction_retention_dedup_reopen(self):
        path = self.fixture("first")
        with database(self.db) as con:
            first = self.ingest(con, path)
            self.assertEqual(first, self.ingest(con, path))
            with self.assertRaises(ValueError):
                self.ingest(con, path, context="different-scene")
            self.assertEqual(con.execute("SELECT count(*) FROM sources").fetchone()[0], 1)
        shutil.rmtree(path.parent)
        with database(self.db) as con:
            run = get_run(con, first)
            self.assertEqual(run["metrics"]["raw.mean_dn"], 40)
            directory = export_report(con, self.root / "export", run_id=first)
            with zipfile.ZipFile(directory / "investigation.zip") as archive:
                self.assertEqual(archive.read(f"runs/{first}/frame.png"), png(40))

    def test_rollback_on_write_failure(self):
        path = self.fixture("rollback")
        with database(self.db) as con:
            con.executescript("CREATE TRIGGER fail_write BEFORE INSERT ON artifacts BEGIN SELECT RAISE(ABORT,'injected SQLite write failure'); END;")
            with self.assertRaises(sqlite3.IntegrityError):
                self.ingest(con, path)
            for table in ("sources", "runs", "metrics", "artifacts", "findings"):
                self.assertEqual(con.execute(f"SELECT count(*) FROM {table}").fetchone()[0], 0)

    def test_policies_parameter_changes_and_gates(self):
        first, second = self.fixture("base"), self.fixture("candidate", 60, -3)
        with database(self.db) as con:
            a, b = self.ingest(con, first), self.ingest(con, second)
            set_baseline(con, "neutral", a)
            measured = compare(con, "neutral", b)
            self.assertEqual(measured["status"], "observed")
            self.assertTrue(any(row["parameter"] == "controls.Exposure.backend_reported" for row in measured["parameter_changes"]))
            worse = compare(con, "neutral", b, {"raw.mean_dn": {"direction": "target", "target": 40, "tolerance": 5}})
            self.assertEqual(worse["status"], "regression")
            within = compare(con, "neutral", b, {"raw.mean_dn": {"direction": "target", "target": 40, "tolerance": 20}})
            self.assertEqual(within["status"], "pass")
            better = compare(con, "neutral", b, {"raw.mean_dn": {"direction": "higher", "tolerance": 0}})
            self.assertEqual(better["status"], "pass")
            for policy in ({"no.metric": {"direction": "lower"}}, {"temporal.rms_dn": {"direction": "lower"}}):
                self.assertEqual(compare(con, "neutral", b, policy)["status"], "blocked")
            with self.assertRaises(ValueError):
                compare(con, "neutral", b, {"raw.mean_dn": {"direction": "lower", "tolerance": -1}})
            changed = self.fixture("different-context", 50)
            other = self.ingest(con, changed, context="scene-B")
            self.assertEqual(compare(con, "neutral", other)["status"], "blocked")
            unack = self.ingest(con, self.fixture("unack", 45), controlled=False)
            with self.assertRaises(ValueError):
                set_baseline(con, "unack", unack)
            self.assertEqual(compare(con, "neutral", unack)["status"], "blocked")

    def test_geometry_and_unknown_webcam(self):
        first = self.fixture("base")
        other = self.fixture("roi", 50)
        d = json.loads(other.read_text())
        d["metrics"]["roi_xywh"] = [0, 0, 8, 12]
        d["metrics"]["pixels"] = 96
        d["metrics"]["histogram"][50] = 96
        write_json(other, d)
        unknown = self.fixture("unknown", 55)
        d = json.loads(unknown.read_text())
        d["current"]["source"] = "webcam"
        d["current"]["synthetic_settings"] = None
        d["frame_controls"]["device_identity"] = "Unknown; controls disabled"
        write_json(unknown, d)
        write_json(unknown.parent / "metadata.json", d["current"])
        with database(self.db) as con:
            a, b, c = self.ingest(con, first), self.ingest(con, other), self.ingest(con, unknown)
            set_baseline(con, "base", a)
            self.assertEqual(compare(con, "base", b)["status"], "blocked")
            with self.assertRaises(ValueError):
                set_baseline(con, "unknown-webcam", c)

    def test_temporal_measurement_start_provenance(self):
        paths = [self.fixture("noise-a"), self.fixture("noise-b")]
        for i, path in enumerate(paths):
            report = json.loads(path.read_text())
            controls = copy.deepcopy(report["frame_controls"])
            controls["controls"][0]["backend_reported"] = -6 + i
            report["temporal_variation"] = {"complete": True, "samples": 32, "target": 32, "run_id": 1, "rms_dn": 2+i,
                                            "roi_xywh": [0, 0, 16, 12], "controls_at_measurement_start": controls}
            write_json(path, report)
        with database(self.db) as con:
            a, b = [self.ingest(con, p) for p in paths]
            set_baseline(con, "noise", a)
            result = compare(con, "noise", b, {"temporal.rms_dn": {"direction": "lower"}})
            self.assertEqual(result["status"], "regression")
            self.assertTrue(any("noise_measurement_controls.Exposure.backend_reported" == row["parameter"] for row in result["parameter_changes"]))
            third = self.fixture("noise-other-device")
            d = json.loads(paths[1].read_text())
            d["temporal_variation"]["controls_at_measurement_start"]["device_identity"] = "another recorded source"
            write_json(third, d)
            c = self.ingest(con, third)
            self.assertEqual(compare(con, "noise", c, {"temporal.rms_dn": {"direction": "lower"}})["status"], "blocked")
            raw = compare(con, "noise", c, {"raw.mean_dn": {"direction": "lower"}})
            self.assertEqual(raw["status"], "pass")
            self.assertIsNone(next(row["delta"] for row in raw["metrics"] if row["metric"] == "temporal.rms_dn"))
            stale = self.fixture("noise-stale-run")
            d = json.loads(paths[1].read_text())
            d["temporal_variation"]["run_id"] = 999
            write_json(stale, d)
            stale_id = self.ingest(con, stale)
            self.assertEqual(compare(con, "noise", stale_id, {"temporal.rms_dn": {"direction": "lower"}})["status"], "blocked")

    def test_mixed_webcam_and_abnormal_supervisor(self):
        def fixture(name, mixed=False):
            root = self.root / name
            directory = root / "diagnostic-fixture"
            directory.mkdir(parents=True)
            first = {"image": "first.png", "controls": {"device_identity": "DevicePath-A"}}
            last = {"image": "last.png", "controls": {"device_identity": "DevicePath-B" if mixed else "DevicePath-A"}}
            report = {"schema_version": 1, "complete": True, "passed": True,
                      "config": {"source": "webcam", "camera_index": 0, "duration_ms": 1000},
                      "runs": [{"passed": True, "workers_joined": True, "capture_error": False, "missing_observation": False,
                                "delayed_observation": False, "frozen_suspected": False, "first": first, "last": last}]}
            write_json(directory / "report.json", report)
            for name in ("first.png", "last.png"):
                (directory / name).write_bytes(png(40))
            return directory / "report.json"
        normal, mixed, abnormal = fixture("normal"), fixture("mixed", True), fixture("abnormal")
        supervisor = abnormal.parent.parent / "supervisor.json"
        write_json(supervisor, {"schema_version": 1, "status": "completed", "exit_code": 2, "command": []})
        for name in ("stdout.log", "stderr.log"):
            (supervisor.parent / name).write_text("", encoding="utf-8")
        with database(self.db) as con:
            a, b, c = [self.ingest(con, p) for p in (normal, mixed, supervisor)]
            set_baseline(con, "webcam", a)
            with self.assertRaises(ValueError):
                set_baseline(con, "mixed", b)
            self.assertEqual(compare(con, "webcam", b)["status"], "blocked")
            self.assertFalse(get_run(con, c)["complete"])
            self.assertEqual(compare(con, "webcam", c)["status"], "blocked")

    def test_settings_exclude_frame_identity_and_timestamp(self):
        first, second = self.fixture("same-a"), self.fixture("same-b")
        d = json.loads(second.read_text())
        d["current"]["frame_id"] = 999
        d["current"]["read_monotonic_ns"] = 123456
        write_json(second, d)
        write_json(second.parent / "metadata.json", d["current"])
        with database(self.db) as con:
            a, b = self.ingest(con, first), self.ingest(con, second)
            set_baseline(con, "same", a)
            self.assertFalse(compare(con, "same", b)["settings_changed"])

    def test_findings_html_zip_and_tamper(self):
        path = self.fixture("evidence")
        with database(self.db) as con:
            run_id = self.ingest(con, path, label="<script>alert('unsafe')</script> ảnh")
            add_finding(con, run_id, "hypothesis", "Exposure may explain the change; this is not confirmed.")
            with self.assertRaises(ValueError):
                add_finding(con, run_id, "confirmed_cause", "Unsupported claim")
            add_finding(con, run_id, "confirmed_cause", "Synthetic fixture uses a constant 40-DN image", "frame.png", "Known fixture construction; only a model confirmation")
            out = export_report(con, self.root / "báo cáo", run_id=run_id)
            page = (out / "report.html").read_text(encoding="utf-8")
            self.assertNotIn("<script>", page)
            self.assertIn("&lt;script&gt;", page)
            self.assertIn("user_recorded; not independently verified", page)
            with zipfile.ZipFile(out / "investigation.zip") as archive:
                manifest = json.loads(archive.read("manifest.json"))
                for entry in manifest["entries"]:
                    self.assertEqual(hashlib.sha256(archive.read(entry["name"])).hexdigest(), entry["sha256"])
                    self.assertNotIn("..", Path(entry["name"]).parts)
            con.execute("UPDATE artifacts SET data=? WHERE run_id=? AND name='frame.png'", (b"tampered", run_id))
            con.commit()
            outputs = set((self.root / "báo cáo").iterdir())
            with self.assertRaises(ValueError):
                export_report(con, self.root / "báo cáo", run_id=run_id)
            self.assertEqual(set((self.root / "báo cáo").iterdir()), outputs)

    def test_bad_input_and_path_escape(self):
        with self.assertRaises(ValueError):
            number(10 ** 400)
        for bad in (b'{"schema_version":NaN}', b'{"x":1,"x":2}', b'{"x":1e999}'):
            with self.assertRaises(ValueError):
                load_json(bad)
        path = self.fixture("bad")
        original = json.loads(path.read_text())
        with database(self.db) as con:
            report = json.loads(path.read_text())
            report["metrics"]["histogram"][40] = 1
            write_json(path, report)
            with self.assertRaises(ValueError):
                self.ingest(con, path)
            for field in ("current", "frame_controls", "software_white_balance", "temporal_variation"):
                malformed = copy.deepcopy(original)
                malformed[field] = [1]
                write_json(path, malformed)
                with self.assertRaises(ValueError):
                    self.ingest(con, path)
        unknown_db = self.root / "unknown.sqlite3"
        other = sqlite3.connect(unknown_db)
        try:
            with other:
                other.execute("PRAGMA user_version=99")
        finally:
            other.close()  # sqlite3's transaction context does not close its connection.
        with self.assertRaises(ValueError):
            with database(unknown_db):
                pass
            self.assertEqual(con.execute("SELECT count(*) FROM runs").fetchone()[0], 0)
            malicious = {"schema_version": 1, "config": {"source": "synthetic"}, "complete": True, "passed": True,
                         "runs": [{"passed": True, "workers_joined": True, "capture_error": False, "missing_observation": False,
                                   "delayed_observation": False, "frozen_suspected": False, "first": {"image": "../outside.png"}}]}
            write_json(path, malicious)
            with self.assertRaises(ValueError):
                self.ingest(con, path)

    def test_native_diagnostics_and_watchdog_import(self):
        native = Path(sys.argv[1]).resolve()
        healthy = run_diagnostics(native, {"duration_ms": 220, "gap_ms": 1000}, self.root / "native", 5)
        failed = run_diagnostics(native, {"duration_ms": 220, "gap_ms": 1000, "error_at": 3}, self.root / "native", 5)
        timeout = run_diagnostics(native, {"duration_ms": 1000, "delay_every": 3, "delay_ms": 5000}, self.root / "native", 0.7)
        open_error = run_diagnostics(native, {"duration_ms": 220, "gap_ms": 1000, "open_error": True}, self.root / "native", 5)
        with database(self.db) as con:
            ids = [self.ingest(con, Path(r["evidence_directory"]) / "supervisor.json") for r in (healthy, failed, timeout)]
            set_baseline(con, "native", ids[0])
            result = compare(con, "native", ids[1], {"diagnostic.failed_runs": {"direction": "lower", "tolerance": 0}})
            self.assertEqual(result["status"], "regression")
            partial = get_run(con, ids[2])
            self.assertFalse(partial["complete"])
            self.assertTrue(any("active-run-0" in row["name"] and row["name"].endswith(".png") for row in partial["artifacts"]))
            with self.assertRaises(ValueError):
                set_baseline(con, "timeout", ids[2])
            self.assertEqual(compare(con, "native", ids[2])["status"], "blocked")
            opened = self.ingest(con, Path(open_error["evidence_directory"]) / "supervisor.json")
            self.assertEqual(compare(con, "native", opened, {"diagnostic.failed_runs": {"direction": "lower"}})["status"], "regression")

    def test_cli_contract(self):
        path = self.fixture("cli")
        def invoke(*args):
            return subprocess.run([sys.executable, str(SCRIPTS / "tuning_reports.py"), "--db", str(self.db), *args], capture_output=True, text=True, encoding="utf-8", timeout=10)
        result = invoke("import", str(path), "--label", "cli", "--context", "fixture", "--controlled")
        self.assertEqual(result.returncode, 0, result.stderr)
        run = json.loads(result.stdout)["run_id"]
        self.assertEqual(invoke("baseline", "cli", str(run)).returncode, 0)
        self.assertEqual(invoke("baseline", "cli", str(run)).returncode, 2)
        self.assertEqual(invoke("baseline", "cli", str(run), "--replace").returncode, 0)
        compared = invoke("compare", "cli", str(run))
        self.assertEqual(compared.returncode, 0, compared.stderr)
        comparison = json.loads(compared.stdout)["comparison_id"]
        exported = invoke("export", "--comparison", str(comparison), "--output", str(self.root / "cli-export"))
        self.assertEqual(exported.returncode, 0, exported.stderr)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]], verbosity=2)
