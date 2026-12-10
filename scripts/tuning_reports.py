"""Import workbench evidence, select baselines and export offline JSON/HTML/ZIP reports."""
import argparse
import base64
import hashlib
import html
import json
from pathlib import Path
import shutil
import sqlite3
import tempfile
import time
import zipfile

from tuning_history import add_finding, compare, database, encoded, get_run, import_run, load_json, read_bounded, safe_name, set_baseline


def _html(payload, previews):
    def escape(value):
        if value is None:
            return "unavailable"
        return html.escape(str(value), quote=True)

    comparison = payload["comparison"]
    parts = ["<!doctype html><html lang='en'><meta charset='utf-8'><meta name='viewport' content='width=device-width, initial-scale=1'>",
             "<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; img-src data:; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'\">",
             "<title>Camera Lab — Tuning and Reporting</title><style>body{font:16px/1.5 system-ui,sans-serif;color:#173143;background:#f0f4f6;margin:0}main{max-width:1150px;margin:auto;padding:32px}section{background:white;border:1px solid #cbd5db;border-radius:10px;padding:24px;margin:20px 0}h1{font-size:32px;line-height:1.2}h2{margin-top:0}table{border-collapse:collapse;width:100%}td,th{padding:10px;text-align:left;border-bottom:1px solid #d6dfe4;overflow-wrap:anywhere}pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#f3f6f8;padding:16px}img{max-width:100%;height:auto}figure{display:inline-block;width:min(450px,100%);vertical-align:top;margin:10px}figcaption{font-size:14px}.bars{min-width:100px}.base,.candidate{display:block;height:8px;margin:4px 0;background:#176f98}.candidate{background:#bf6508}.regression,.blocked{color:#942a16;font-weight:bold}.pass{color:#14633b;font-weight:bold}.scroll{overflow-x:auto}.muted{color:#4d6573}@media print{body{background:white}section{break-inside:avoid}main{padding:0}}</style><main>",
             "<p class='muted'>CAMERA DIAGNOSTIC LAB · OFFLINE INVESTIGATION PACKAGE · v0.6</p><h1>Tuning and Reporting</h1>",
             "<p>Practice technical report. Observations, hypotheses and user-recorded confirmations are separate. This is not external-vendor collaboration.</p>"]
    if comparison:
        parts.append(f"<section><h2>Baseline comparison: {escape(comparison['baseline_name'])}</h2><p>Status: <strong class='{escape(comparison['status'])}'>{escape(comparison['status'])}</strong></p>")
        for reason in comparison["blocked_reasons"]:
            parts.append(f"<p>{escape(reason)}</p>")
        parts.append("<p class='muted'>Blue: baseline · Orange: candidate. Bar scales are separate for each metric. Delta = candidate − baseline. Degradation uses the configured policy direction; tolerances are relative to the baseline. A pass does not establish that an absolute brightness target was reached. Unconfigured metrics have no quality verdict.</p><div class='scroll'><table><tr><th>Measurement</th><th>Baseline</th><th>Candidate</th><th>Delta</th><th>Degradation</th><th>Relative values</th><th>Evaluation</th></tr>")
        for row in comparison["metrics"]:
            a, b = row["baseline"], row["candidate"]
            scale = max(abs(a or 0), abs(b or 0), 1e-12)
            bars = f"<span class='base' style='width:{100*abs(a or 0)/scale:.3f}%'></span><span class='candidate' style='width:{100*abs(b or 0)/scale:.3f}%'></span>"
            parts.append("<tr>" + "".join(f"<td>{escape(row.get(key))}</td>" for key in ("metric", "baseline", "candidate", "delta", "degradation")) + f"<td class='bars' aria-hidden='true'>{bars}</td><td class='{escape(row['evaluation'])}'>{escape(row['evaluation'])}</td></tr>")
        parts.append("</table></div><h3>Changed parameters</h3><pre>" + escape(encoded(comparison["parameter_changes"])) + "</pre><h3>Policy</h3><pre>" + escape(encoded(comparison["policy"])) + "</pre><p>" + escape(comparison["limitations"]) + "</p></section>")
    for run in payload["runs"]:
        parts.append(f"<section><h2>Run {run['id']}: {escape(run['label'])}</h2><p>{escape(run['kind'])} · Complete: {bool(run['complete'])} · Controlled conditions acknowledged: {bool(run['controlled'])}</p><p>Context: {escape(run['context'])}</p><pre>{escape(encoded(run['identity']))}</pre>")
        for name, uri in previews.get(run["id"], []):
            parts.append(f"<figure><img src='{uri}' alt='{escape(name)}'><figcaption>Run {run['id']} · {escape(name)}</figcaption></figure>")
        parts.append("<h3>Measurements</h3><pre>" + escape(encoded(run["metrics"])) + "</pre>")
        for level in ("observation", "hypothesis", "confirmed_cause"):
            parts.append(f"<h3>{escape(level.replace('_', ' ').title())}</h3><ul>")
            findings = [f for f in run["findings"] if f["level"] == level]
            if not findings:
                parts.append("<li>None recorded.</li>")
            for finding in findings:
                parts.append(f"<li>{escape(finding['detail'])}<br><small>{escape(finding['origin'])}; evidence: {escape(finding['evidence'])}; verification: {escape(finding['verification'])}</small></li>")
            parts.append("</ul>")
        parts.append("<details><summary>Source settings and provenance</summary><pre>" + escape(encoded(run["settings"])) + "</pre></details></section>")
    parts.append("<section><h2>Evidence and limitations</h2><p>Selected original artifacts and SHA-256 hashes are in investigation.zip and manifest.json. The database retains evidence bytes, so moving/deleting original captures does not change this export.</p><p>Controlled scene/illumination is caller acknowledgment. Readback does not establish physical behavior. Decoded brightness/sharpness/noise and application frame gaps have the limitations recorded in each original report. No hardware root cause is automatically confirmed.</p></section></main></html>")
    return "".join(parts)


def export_report(connection, output, run_id=None, comparison_id=None):
    if (run_id is None) == (comparison_id is None):
        raise ValueError("Choose exactly one run or saved comparison")
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    directory = Path(tempfile.mkdtemp(prefix="report-", dir=output))
    try:
        # A read transaction keeps notes/metadata/artifacts from different writers consistent.
        connection.execute("BEGIN")
        comparison = None
        ids = [run_id]
        if comparison_id is not None:
            row = connection.execute("SELECT result FROM comparisons WHERE id=?", (comparison_id,)).fetchone()
            if row is None:
                raise ValueError("Unknown comparison")
            comparison = json.loads(row[0])
            comparison["comparison_id"] = comparison_id
            ids = list(dict.fromkeys([comparison["baseline_id"], comparison["candidate_id"]]))
        runs = [get_run(connection, n) for n in ids]
        payload = {"schema_version": 1, "producer": "Camera Diagnostic Lab Tuning and Reporting 0.6",
                   "exported_unix_ms": time.time_ns() // 1_000_000, "comparison": comparison, "runs": runs}
        manifest = []
        previews = {}
        with zipfile.ZipFile(directory / "investigation.zip", "x", compression=zipfile.ZIP_DEFLATED) as archive:
            def write(name, data):
                safe_name(name)
                if isinstance(data, str):
                    data = data.encode("utf-8")
                archive.writestr(name, data)
                manifest.append({"name": name, "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data)})

            for run in runs:
                previews[run["id"]] = []
                for row in connection.execute("SELECT name,sha256,data FROM artifacts WHERE run_id=? ORDER BY name", (run["id"],)):
                    data = row["data"]
                    if hashlib.sha256(data).hexdigest() != row["sha256"]:
                        raise ValueError("Stored evidence hash mismatch")
                    write(f"runs/{run['id']}/{safe_name(row['name'])}", data)
                    if row["name"].endswith(".png") and len(previews[run["id"]]) < 2:
                        previews[run["id"]].append((row["name"], "data:image/png;base64," + base64.b64encode(data).decode("ascii")))
            report_json = json.dumps(payload, indent=2, ensure_ascii=False, allow_nan=False)
            report_html = _html(payload, previews)
            write("report.json", report_json)
            write("report.html", report_html)
            manifest_json = json.dumps({"schema_version": 1, "entries": manifest}, indent=2)
            archive.writestr("manifest.json", manifest_json)
        connection.commit()
        (directory / "report.json").write_text(report_json, encoding="utf-8")
        (directory / "report.html").write_text(report_html, encoding="utf-8")
        (directory / "manifest.json").write_text(manifest_json, encoding="utf-8")
        return directory
    except Exception:
        connection.rollback()
        if directory.resolve().parent != output:
            raise RuntimeError("Refusing cleanup outside reserved output")
        shutil.rmtree(directory)
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db", default="captures/history.sqlite3")
    commands = parser.add_subparsers(dest="command", required=True)
    ingest = commands.add_parser("import", help="Archive an analysis/native diagnostic/supervisor JSON and its selected evidence")
    ingest.add_argument("input", type=Path)
    ingest.add_argument("--label", required=True)
    ingest.add_argument("--context", required=True, help="Stable scene/illumination/fixture identifier shared by comparable runs")
    ingest.add_argument("--controlled", action="store_true", help="Acknowledge held scene/illumination/geometry; tuning parameters may change")
    listing = commands.add_parser("list")
    listing.add_argument("--limit", type=int, default=30)
    base = commands.add_parser("baseline")
    base.add_argument("name")
    base.add_argument("run", type=int)
    base.add_argument("--replace", action="store_true", help="Explicitly allow replacing an existing named baseline")
    comparison = commands.add_parser("compare")
    comparison.add_argument("baseline")
    comparison.add_argument("candidate", type=int)
    comparison.add_argument("--policy", type=Path)
    note = commands.add_parser("note")
    note.add_argument("run", type=int)
    note.add_argument("--level", choices=("observation", "hypothesis", "confirmed_cause"), required=True)
    note.add_argument("--text", required=True)
    note.add_argument("--evidence")
    note.add_argument("--verification")
    export = commands.add_parser("export")
    choice = export.add_mutually_exclusive_group(required=True)
    choice.add_argument("--run", type=int)
    choice.add_argument("--comparison", type=int)
    export.add_argument("--output", default="captures/reports")
    args = parser.parse_args()
    try:
        with database(args.db) as connection:
            if args.command == "import":
                result = {"run_id": import_run(connection, args.input, args.label, args.context, args.controlled)}
            elif args.command == "list":
                if not 1 <= args.limit <= 1000:
                    raise ValueError("List limit must be 1..1000")
                result = [dict(r) for r in connection.execute("SELECT id,kind,label,context,controlled,complete,imported_unix_ms FROM runs ORDER BY id DESC LIMIT ?", (args.limit,))]
            elif args.command == "baseline":
                if not args.replace and connection.execute("SELECT 1 FROM baselines WHERE name=?", (args.name,)).fetchone():
                    raise ValueError("Baseline already exists; use --replace deliberately")
                set_baseline(connection, args.name, args.run)
                result = {"baseline": args.name, "run_id": args.run}
            elif args.command == "compare":
                policy = load_json(read_bounded(args.policy)) if args.policy else None
                result = compare(connection, args.baseline, args.candidate, policy)
            elif args.command == "note":
                add_finding(connection, args.run, args.level, args.text, args.evidence, args.verification)
                result = {"recorded": True}
            else:
                result = {"directory": str(export_report(connection, args.output, args.run, args.comparison))}
        print(json.dumps(result, indent=2, ensure_ascii=True, allow_nan=False))
        if args.command == "compare":
            return 1 if result["status"] == "regression" else 3 if result["status"] == "blocked" else 0
        return 0
    except (ValueError, KeyError, TypeError, OSError, sqlite3.Error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    raise SystemExit(main())
