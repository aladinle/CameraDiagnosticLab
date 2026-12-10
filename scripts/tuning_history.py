"""SQLite history and controlled comparisons of existing workbench evidence bundles."""
from contextlib import contextmanager
import hashlib
import json
import math
from pathlib import Path, PurePosixPath
import sqlite3
import struct
import time

MAX_FILE = 16 * 1024 * 1024
MAX_TOTAL = 128 * 1024 * 1024
MAX_FILES = 1024


def encoded(value):
    return json.dumps(value, sort_keys=True, ensure_ascii=False, allow_nan=False)


def load_json(data):
    def unique(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ValueError(f"Duplicate JSON key: {key}")
            result[key] = value
        return result
    value = json.loads(data.decode("utf-8-sig"), object_pairs_hook=unique)
    encoded(value)  # Also rejects NaN, Infinity and overflowing JSON floating values.
    if not isinstance(value, dict):
        raise ValueError("Expected a JSON object")
    return value


def text(value, name, maximum=4096):
    if not isinstance(value, str) or not value.strip() or len(value) > maximum:
        raise ValueError(f"{name} must be nonempty text, at most {maximum} characters")
    return value


def number(value):
    try:
        finite = type(value) in (int, float) and math.isfinite(value)
    except OverflowError:
        finite = False
    if not finite:
        raise ValueError("Expected a finite metric number")
    return value


def mapping(value, name):
    if not isinstance(value, dict):
        raise ValueError(f"{name} must be an object")
    return value


def safe_name(name):
    if not isinstance(name, str) or not name or "\\" in name or ":" in name or "\0" in name:
        raise ValueError("Invalid evidence path")
    path = PurePosixPath(name)
    if path.is_absolute() or any(part in (".", "..", "") for part in name.split("/")):
        raise ValueError("Evidence paths must stay inside their bundle")
    return name


def read_bounded(path):
    with path.open("rb") as source:
        data = source.read(MAX_FILE + 1)
    if len(data) > MAX_FILE:
        raise ValueError(f"Evidence file exceeds {MAX_FILE} bytes: {path.name}")
    return data


@contextmanager
def database(path):
    if sqlite3.sqlite_version_info < (3, 24, 0):
        raise ValueError("Tuning history requires SQLite 3.24+ (provided by the external Python runtime)")
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    connection = sqlite3.connect(path, timeout=3)
    connection.row_factory = sqlite3.Row
    try:
        connection.execute("PRAGMA foreign_keys=ON")
        version = connection.execute("PRAGMA user_version").fetchone()[0]
        tables = connection.execute("SELECT name FROM sqlite_master WHERE type='table'").fetchall()
        if version == 0 and not tables:
            connection.executescript("""
                CREATE TABLE sources(id INTEGER PRIMARY KEY, identity TEXT NOT NULL UNIQUE);
                CREATE TABLE runs(
                    id INTEGER PRIMARY KEY, source_id INTEGER NOT NULL REFERENCES sources(id),
                    kind TEXT NOT NULL, label TEXT NOT NULL, context TEXT NOT NULL,
                    controlled INTEGER NOT NULL, complete INTEGER NOT NULL,
                    digest TEXT NOT NULL UNIQUE, imported_unix_ms INTEGER NOT NULL,
                    settings TEXT NOT NULL, scope TEXT NOT NULL, report TEXT NOT NULL);
                CREATE TABLE metrics(run_id INTEGER REFERENCES runs(id), name TEXT, value REAL NOT NULL,
                    PRIMARY KEY(run_id,name));
                CREATE TABLE artifacts(run_id INTEGER REFERENCES runs(id), name TEXT, sha256 TEXT NOT NULL,
                    data BLOB NOT NULL, PRIMARY KEY(run_id,name));
                CREATE TABLE findings(id INTEGER PRIMARY KEY, run_id INTEGER NOT NULL REFERENCES runs(id),
                    level TEXT NOT NULL CHECK(level IN ('observation','hypothesis','confirmed_cause')),
                    detail TEXT NOT NULL, evidence TEXT, verification TEXT, origin TEXT NOT NULL);
                CREATE TABLE baselines(name TEXT PRIMARY KEY, run_id INTEGER NOT NULL REFERENCES runs(id));
                CREATE TABLE comparisons(id INTEGER PRIMARY KEY, baseline_id INTEGER REFERENCES runs(id),
                    candidate_id INTEGER REFERENCES runs(id), result TEXT NOT NULL, created_unix_ms INTEGER NOT NULL);
                PRAGMA user_version=1;
            """)
        elif version != 1:
            raise ValueError("Unsupported or unrecognized history database; use a new database path")
        yield connection
    finally:
        connection.close()


def _identity(kind, camera_index, controls, device_path=None):
    if kind not in ("synthetic", "webcam"):
        raise ValueError("Unknown capture source")
    if controls is not None:
        mapping(controls, "Controls")
    if kind == "webcam" and (type(camera_index) is not int or camera_index < 0):
        raise ValueError("Invalid webcam index")
    if device_path is not None and not isinstance(device_path, str):
        raise ValueError("Device path must be text or null")
    result = {"source": kind, "camera_index": camera_index if kind == "webcam" and not device_path else None,
            "device_identity": "Deterministic synthetic source; no camera hardware" if kind == "synthetic" else (controls or {}).get("device_identity")}
    if kind == "webcam" and device_path:
        result["device_path"] = device_path
    return result


def known_identity(identity):
    value = identity.get("device_identity")
    return isinstance(value, str) and bool(value.strip()) and not value.strip().lower().startswith("unknown")


def _metrics(metrics, prefix):
    if not isinstance(metrics, dict):
        raise ValueError("Missing image metrics")
    roi = metrics.get("roi_xywh")
    if not isinstance(roi, list) or len(roi) != 4 or any(type(n) is not int for n in roi) or min(roi[:2]) < 0 or min(roi[2:]) <= 0:
        raise ValueError("Invalid metric ROI")
    if type(metrics.get("pixels")) is not int or metrics["pixels"] != roi[2] * roi[3]:
        raise ValueError("Metric pixel count does not match ROI")
    histogram = metrics.get("histogram")
    if not isinstance(histogram, list) or len(histogram) != 256 or any(type(n) is not int or n < 0 for n in histogram) or sum(histogram) != metrics["pixels"]:
        raise ValueError("Invalid histogram counts")
    keys = ["mean_dn", "spatial_stddev_dn", "min_dn", "max_dn", "shadow_percent_le5", "highlight_percent_ge250", "laplacian_variance_dn2"]
    result = {prefix + key: number(metrics[key]) for key in keys}
    for key, maximum in [("mean_dn", 255), ("spatial_stddev_dn", 255), ("min_dn", 255), ("max_dn", 255),
                         ("shadow_percent_le5", 100), ("highlight_percent_ge250", 100), ("laplacian_variance_dn2", 1040400)]:
        if not 0 <= result[prefix + key] <= maximum:
            raise ValueError("Metric exceeds decoded BGR8 measurement range")
    return result


def _control_parameters(controls):
    if controls is None:
        return {}
    mapping(controls, "Controls")
    values = controls.get("controls", [])
    if not isinstance(values, list) or len(values) > 32 or any(not isinstance(c, dict) for c in values):
        raise ValueError("Invalid control list")
    result = {}
    for c in values:
        name = text(c.get("name"), "Control name", 128)
        if name in result:
            raise ValueError("Duplicate control name")
        result[name] = {k: c.get(k) for k in ("units", "requested", "requested_auto", "backend_reported", "reported_auto")}
    return result


def _diagnostic_protocol(config):
    # Optional backend labels are metadata, not a changed measurement protocol.
    result = {k: v for k, v in config.items() if k not in ("faults", "selected_capture_backend")}
    if not result.get("device_path"):
        result.pop("device_path", None)
    else:
        result["camera_index"] = None  # An explicit path overrides this requested index.
    return result


def _png_geometry(data, width, height):
    if len(data) < 24 or data[:8] != b"\x89PNG\r\n\x1a\n" or struct.unpack(">II", data[16:24]) != (width, height):
        raise ValueError("PNG header geometry does not match exported analysis")


def import_run(connection, path, label, context, controlled=False):
    """Copy validated selected evidence into one atomic SQLite transaction; never follow paths outside input root."""
    text(label, "Label", 256)
    text(context, "Scene/illumination/fixture context", 1024)
    if type(controlled) is not bool:
        raise ValueError("Controlled acknowledgment must be boolean")
    path = Path(path).resolve()
    root = path.parent
    artifacts = {}
    total = 0

    def add(relative):
        nonlocal total
        relative = safe_name(relative)
        if relative in artifacts:
            return artifacts[relative]
        target = (root / relative).resolve()
        try:
            target.relative_to(root)
        except ValueError:
            raise ValueError("Evidence symlink/path escapes input bundle") from None
        data = read_bounded(target)
        total += len(data)
        if total > MAX_TOTAL or len(artifacts) >= MAX_FILES:
            raise ValueError("Evidence bundle exceeds 128 MiB/1024-file import limit")
        artifacts[relative] = data
        return data

    document = load_json(add(path.name))
    if type(document.get("schema_version")) is not int or document["schema_version"] != 1:
        raise ValueError("Unsupported workbench report schema")
    supervisor = None
    report_name = path.name
    if "status" in document and "command" in document:
        supervisor = document
        reports = list(root.glob("diagnostic-*/report.json"))
        if len(reports) != 1:
            raise ValueError("Supervisor import requires exactly one native diagnostic report")
        report_name = reports[0].relative_to(root).as_posix()
        document = load_json(add(report_name))
        for name in ("stdout.log", "stderr.log"):
            add(name)
        if supervisor.get("device_probe") is not None:
            add("v4l2-probe.json")
            add("v4l2-probe.stderr.log")
    if type(document.get("schema_version")) is not int or document["schema_version"] != 1:
        raise ValueError("Unsupported native report schema")
    prefix = str(PurePosixPath(report_name).parent)
    prefix = "" if prefix == "." else prefix + "/"
    findings = []
    if "current" in document and "metrics" in document:
        kind = "analysis"
        current = mapping(document["current"], "Current frame")
        metrics = _metrics(document["metrics"], "raw.")
        controls = document.get("frame_controls")
        identity = _identity(current["source"], current.get("camera_index"), controls, current.get("device_path"))
        for n in ("width", "height"):
            if type(current.get(n)) is not int or not 1 <= current[n] <= 16384:
                raise ValueError("Invalid image geometry")
        roi = document["metrics"]["roi_xywh"]
        if roi[0] + roi[2] > current["width"] or roi[1] + roi[3] > current["height"]:
            raise ValueError("ROI exceeds image geometry")
        _png_geometry(add("frame.png"), current["width"], current["height"])
        metadata = load_json(add("metadata.json"))
        for key in ("run_id", "frame_id", "width", "height", "source"):
            if metadata.get(key) != current.get(key):
                raise ValueError(f"PNG metadata/analysis mismatch: {key}")
        if document.get("reference") is not None:
            add("reference.png")
        wb = document.get("software_white_balance")
        if wb is not None:
            mapping(wb, "Software WB")
            if wb.get("algorithm") != "gray_world_roi_channel_means" or wb.get("stage") != "post_capture_not_ISP_tuning":
                raise ValueError("Unsupported software-WB definition")
            metrics.update(_metrics(wb["metrics"], "software_wb."))
            if wb["metrics"]["roi_xywh"] != roi:
                raise ValueError("Software-WB/raw ROI mismatch")
            _png_geometry(add("software_wb.png"), current["width"], current["height"])
        noise = document.get("temporal_variation")
        noise = {} if noise is None else mapping(noise, "Temporal variation")
        if noise.get("controls_at_measurement_start") is not None:
            mapping(noise["controls_at_measurement_start"], "Temporal measurement controls")
        if noise.get("complete") is True and noise.get("samples") == 32 and not noise.get("error"):
            metrics["temporal.rms_dn"] = number(noise["rms_dn"])
            if not 0 <= metrics["temporal.rms_dn"] <= 255:
                raise ValueError("Invalid temporal RMS")
        complete = not document.get("analysis_error")
        settings = {"current": current, "controls": controls, "software_white_balance": wb,
                    "noise_controls": noise.get("controls_at_measurement_start"),
                    "parameters": {"synthetic_settings": current.get("synthetic_settings"), "controls": _control_parameters(controls),
                                   "noise_measurement_controls": _control_parameters(noise.get("controls_at_measurement_start")) if "temporal.rms_dn" in metrics else None,
                                   "software_white_balance": {k: wb.get(k) for k in ("algorithm", "stage", "gains_bgr")} if wb else None}}
        scope = {"geometry": [current["width"], current["height"]], "roi": roi,
                 "scene": current.get("synthetic_settings"), "definitions": document.get("definitions"),
                 "noise_scope": {k: noise.get(k) for k in ("roi_xywh", "samples", "target")},
                 "noise_from_current_run": noise.get("run_id") == current.get("run_id"),
                 "noise_identity": {k: (noise.get("controls_at_measurement_start") or {}).get(k) for k in ("device_identity", "backend")}}
        if not scope["definitions"]:
            raise ValueError("Missing metric definitions")
        findings.append(("observation", "Decoded BGR/ROI metrics imported; no universal image-quality score or physical behavior inferred."))
    elif "runs" in document and "config" in document:
        kind = "diagnostics"
        runs = document["runs"]
        if not isinstance(runs, list) or len(runs) > 200:
            raise ValueError("Invalid/beyond-limit diagnostic runs")
        if any(not isinstance(r, dict) for r in runs):
            raise ValueError("Diagnostic runs must be objects")
        for r in runs:
            for key in ("first", "last", "finding"):
                if r.get(key) is not None:
                    frame = mapping(r[key], "Frame evidence")
                    if frame.get("controls") is not None:
                        mapping(frame["controls"], "Frame controls")
        config = mapping(document["config"], "Diagnostic config")
        if type(document.get("complete")) is not bool or type(document.get("passed")) is not bool:
            raise ValueError("Invalid diagnostic completion/pass flags")
        first = next((r.get("first") for r in runs if r.get("first")), None)
        identity = _identity(config["source"], config.get("camera_index"), (first or {}).get("controls"), config.get("device_path"))
        complete = document.get("complete") is True and bool(runs) and all(r.get("workers_joined") is True for r in runs)
        if supervisor and supervisor.get("status") != "completed":
            complete = False
        if supervisor and (type(supervisor.get("exit_code")) is not int or supervisor["exit_code"] not in (0, 1) or
                           bool(document.get("passed")) != (supervisor["exit_code"] == 0)):
            complete = False
            findings.append(("observation", "Abnormal/mismatched supervisor exit outcome; native report is not accepted as a normal completed session."))
        keys = {"failed_runs": "passed", "capture_errors": "capture_error", "missing_runs": "missing_observation",
                "delayed_runs": "delayed_observation", "frozen_suspicions": "frozen_suspected"}
        metrics = {}
        for name, field in keys.items():
            if any(type(r.get(field)) is not bool for r in runs):
                raise ValueError("Invalid diagnostic outcome flag")
            metrics["diagnostic." + name] = sum(not r[field] if field == "passed" else r[field] for r in runs)
        for r in runs:
            for key in ("first", "last", "finding"):
                if r.get(key):
                    add(prefix + safe_name(r[key]["image"]))
        # An interrupted root report may have no completed runs; preserve bounded active checkpoints.
        if supervisor and not complete:
            for checkpoint in sorted((root / prefix).glob("active-run-*/report.json")):
                name = checkpoint.relative_to(root).as_posix()
                active = load_json(add(name))
                for r in active.get("runs", []):
                    for key in ("first", "last", "finding"):
                        if r.get(key):
                            add(str(PurePosixPath(name).parent) + "/" + safe_name(r[key]["image"]))
        settings = {"config": config, "supervisor": supervisor, "parameters": config}
        identities = [(r.get(key) or {}).get("controls") or {} for r in runs for key in ("first", "last", "finding") if r.get(key)]
        observed_identities = sorted({str(c.get("device_identity")) for c in identities})
        consistent = config["source"] != "webcam" or bool(identities) and all(known_identity(c) for c in identities) and len(observed_identities) == 1
        if config["source"] == "webcam":
            identity["observed_identities"] = observed_identities
            identity["consistent"] = consistent
        if not consistent:
            findings.append(("observation", "Mixed/unknown webcam identities across selected cycle frames; baseline/comparison ineligible."))
        scope = {"config": _diagnostic_protocol(config)}
        findings.append(("observation", f"{len(runs)} reported diagnostic runs; counts describe application observations, not transport losses."))
    else:
        raise ValueError("Expected analysis.json, native report.json or supervisor.json")
    if not complete:
        findings.append(("observation", "Incomplete/error input retained as evidence; ineligible as a controlled baseline/comparison."))
    findings.append(("observation", "Physical camera behavior is unverified; synthetic input/fault settings remain in original evidence."))
    digest = hashlib.sha256(encoded([(name, hashlib.sha256(data).hexdigest()) for name, data in sorted(artifacts.items())]).encode()).hexdigest()
    existing = connection.execute("SELECT id,context,controlled FROM runs WHERE digest=?", (digest,)).fetchone()
    if existing:
        if existing["context"] != context or bool(existing["controlled"]) != controlled:
            raise ValueError("Identical evidence already imported with a different context/acknowledgment")
        return existing["id"]
    with connection:
        connection.execute("INSERT OR IGNORE INTO sources(identity) VALUES(?)", (encoded(identity),))
        source_id = connection.execute("SELECT id FROM sources WHERE identity=?", (encoded(identity),)).fetchone()[0]
        run_id = connection.execute("INSERT INTO runs(source_id,kind,label,context,controlled,complete,digest,imported_unix_ms,settings,scope,report) VALUES(?,?,?,?,?,?,?,?,?,?,?)",
            (source_id, kind, label, context, controlled, complete, digest, time.time_ns() // 1_000_000, encoded(settings), encoded(scope), encoded(document))).lastrowid
        connection.executemany("INSERT INTO metrics VALUES(?,?,?)", [(run_id, key, value) for key, value in metrics.items()])
        connection.executemany("INSERT INTO artifacts VALUES(?,?,?,?)", [(run_id, name, hashlib.sha256(data).hexdigest(), data) for name, data in artifacts.items()])
        connection.executemany("INSERT INTO findings(run_id,level,detail,origin) VALUES(?,?,?,?)", [(run_id, level, detail, "imported_observation") for level, detail in findings])
    return run_id


def get_run(connection, run_id):
    row = connection.execute("SELECT runs.*,sources.identity FROM runs JOIN sources ON sources.id=runs.source_id WHERE runs.id=?", (run_id,)).fetchone()
    if row is None:
        raise ValueError(f"Unknown run: {run_id}")
    result = dict(row)
    for key in ("settings", "scope", "report", "identity"):
        result[key] = json.loads(result[key])
    result["metrics"] = dict(connection.execute("SELECT name,value FROM metrics WHERE run_id=? ORDER BY name", (run_id,)))
    result["findings"] = [dict(r) for r in connection.execute("SELECT level,detail,evidence,verification,origin FROM findings WHERE run_id=? ORDER BY id", (run_id,))]
    result["artifacts"] = [dict(r) for r in connection.execute("SELECT name,sha256,length(data) AS bytes FROM artifacts WHERE run_id=? ORDER BY name", (run_id,))]
    return result


def set_baseline(connection, name, run_id):
    text(name, "Baseline name", 128)
    run = get_run(connection, run_id)
    if not run["complete"] or not run["controlled"]:
        raise ValueError("Baseline requires complete evidence and explicit controlled-scene acknowledgment")
    if run["identity"]["source"] == "webcam" and (not known_identity(run["identity"]) or not run["identity"].get("consistent", True)):
        raise ValueError("Webcam baseline requires recorded device identity")
    with connection:
        connection.execute("INSERT INTO baselines VALUES(?,?) ON CONFLICT(name) DO UPDATE SET run_id=excluded.run_id", (name, run_id))


def add_finding(connection, run_id, level, detail, evidence=None, verification=None):
    get_run(connection, run_id)
    if level not in ("observation", "hypothesis", "confirmed_cause"):
        raise ValueError("Unknown finding level")
    text(detail, "Finding")
    if evidence is not None:
        safe_name(evidence)
        if not connection.execute("SELECT 1 FROM artifacts WHERE run_id=? AND name=?", (run_id, evidence)).fetchone():
            raise ValueError("Evidence must name an artifact retained with this run")
    if level == "confirmed_cause" and (not evidence or not verification):
        raise ValueError("A recorded confirmed cause requires an evidence artifact and verification procedure/result")
    if verification is not None:
        text(verification, "Verification")
    with connection:
        connection.execute("INSERT INTO findings(run_id,level,detail,evidence,verification,origin) VALUES(?,?,?,?,?,?)",
            (run_id, level, detail, evidence, verification, "user_recorded; not independently verified by this tool"))


def compare(connection, baseline_name, candidate_id, policy=None):
    baseline = connection.execute("SELECT run_id FROM baselines WHERE name=?", (baseline_name,)).fetchone()
    if baseline is None:
        raise ValueError("Unknown baseline")
    before, after = get_run(connection, baseline[0]), get_run(connection, candidate_id)
    policy = {} if policy is None else policy
    if not isinstance(policy, dict):
        raise ValueError("Policy must map metric names to direction/tolerance rules")
    reasons = []
    for key in ("kind", "identity", "context"):
        if before[key] != after[key]:
            reasons.append(f"Different {key}")
    if not before["complete"] or not after["complete"]:
        reasons.append("Incomplete/error evidence")
    if not before["controlled"] or not after["controlled"]:
        reasons.append("Controlled scene/settings not acknowledged for both runs")
    for run in (before, after):
        if run["identity"]["source"] == "webcam" and (not known_identity(run["identity"]) or not run["identity"].get("consistent", True)):
            reasons.append("Unknown/mixed webcam source identity")
    # Temporal noise scope is checked only when evaluating that metric, not raw-image measurements.
    before_scope = {k: v for k, v in before["scope"].items() if k not in ("noise_scope", "noise_identity", "noise_from_current_run")}
    after_scope = {k: v for k, v in after["scope"].items() if k not in ("noise_scope", "noise_identity", "noise_from_current_run")}
    if before["kind"] == after["kind"] == "diagnostics":
        before_scope = {"config": _diagnostic_protocol(before_scope["config"])}
        after_scope = {"config": _diagnostic_protocol(after_scope["config"])}
    if before_scope != after_scope:
        reasons.append("Different geometry/ROI/scene/definitions or diagnostic protocol")
    rows = []
    for name in sorted(before["metrics"].keys() | after["metrics"].keys()):
        a, b = before["metrics"].get(name), after["metrics"].get(name)
        eligible = not reasons and a is not None and b is not None
        if name.startswith("temporal."):
            eligible = eligible and all(r["scope"].get("noise_from_current_run") and r["scope"].get("noise_identity", {}).get("device_identity") == r["identity"].get("device_identity") for r in (before, after))
            eligible = eligible and before["scope"].get("noise_scope") == after["scope"].get("noise_scope") and before["scope"].get("noise_identity") == after["scope"].get("noise_identity") and known_identity(before["scope"].get("noise_identity", {}))
        rows.append({"metric": name, "baseline": a, "candidate": b, "comparable": eligible,
                     "delta": b-a if eligible else None, "degradation": None,
                     "evaluation": "not_evaluated" if eligible else "incomparable"})
    rules = {}
    for name, rule in policy.items():
        if not isinstance(rule, dict) or set(rule) - {"direction", "tolerance", "target"} or rule.get("direction") not in ("lower", "higher", "target"):
            raise ValueError("Policy requires direction lower/higher/target and absolute nonnegative tolerance")
        tolerance = number(rule.get("tolerance", 0))
        if tolerance < 0:
            raise ValueError("Tolerance must be nonnegative")
        if rule["direction"] == "target":
            number(rule.get("target"))
        elif "target" in rule:
            raise ValueError("Target is only valid for a target-direction policy")
        if name not in before["metrics"] or name not in after["metrics"]:
            reasons.append(f"Metric unavailable in both runs: {name}")
        if not next((r["comparable"] for r in rows if r["metric"] == name), False):
            reasons.append(f"Incompatible measurement scope/identity: {name}")
        rules[name] = rule
    if not reasons:
        for row in rows:
            rule = rules.get(row["metric"])
            if rule is None:
                continue
            a, b = row["baseline"], row["candidate"]
            direction = rule["direction"]
            degradation = b-a if direction == "lower" else a-b if direction == "higher" else abs(b-rule["target"])-abs(a-rule["target"])
            row["degradation"] = degradation
            row["evaluation"] = "regression" if degradation > rule.get("tolerance", 0) else "within_tolerance"
    status = "blocked" if reasons else "observed" if not rules else "regression" if any(r["evaluation"] == "regression" for r in rows) else "pass"
    def flatten(value, prefix=""):
        if isinstance(value, dict):
            result = {}
            for key, child in value.items():
                result.update(flatten(child, prefix + "." + key if prefix else key))
            return result
        return {prefix: value}
    old, new = flatten(before["settings"]["parameters"]), flatten(after["settings"]["parameters"])
    changes = [{"parameter": name, "baseline": old.get(name), "candidate": new.get(name)}
               for name in sorted(old.keys() | new.keys()) if old.get(name) != new.get(name)]
    result = {"schema_version": 1, "baseline_name": baseline_name, "baseline_id": before["id"], "candidate_id": after["id"],
              "status": status, "blocked_reasons": reasons, "policy": policy, "metrics": rows,
              "settings_changed": bool(changes), "parameter_changes": changes,
              "limitations": "Controlled conditions are caller acknowledgment, not automatic scene/illumination verification. Policy evaluates named measurements, not complete image quality or physical root causes."}
    with connection:
        result["comparison_id"] = connection.execute("INSERT INTO comparisons(baseline_id,candidate_id,result,created_unix_ms) VALUES(?,?,?,?)",
            (before["id"], after["id"], encoded(result), time.time_ns() // 1_000_000)).lastrowid
    return result
