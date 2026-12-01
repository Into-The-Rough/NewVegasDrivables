#!/usr/bin/env python3
"""Builds the lane traffic simulator, runs the scenario suite on the live, 7 column and rebaked road sets and writes build/lanesim/report.html."""
import argparse
import concurrent.futures
import glob
import html
import json
import os
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(ROOT, "build", "lanesim")
BINARY = os.path.join(OUT, "lanesim")
STATICS = os.path.join(OUT, "statics")
ROAD_DIR = "config/drivables/patrols/falloutnv_esm-0DA726"
BAKED_COMMIT = "6dfb369af"  # the last commit whose patrol roads are the 7 column bake
SETS = {
    "live": os.path.join(ROOT, ROAD_DIR),
    "baked7": os.path.join(OUT, "roads7"),
    "rebake8": os.path.join(ROOT, "build", "rebake", "falloutnv_esm-0DA726"),
}
CLASS_HALF_WIDTH = {"car": 87, "truck": 122, "motorcycle": 37, "horse": 62}
DEFAULT_HALF_WIDTH = 122.6
PICKS = {
    "wide": ("wide", max),
    "narrowCount": ("narrowUsable", max),
    "narrowLongest": ("narrowLongest", max),
    "legGap": ("legGap", min),
    "grade": ("grade", max),
}
STILL = ["none", "leader", "oncoming", "exit", "closed", "merge", "arrived", "swept", "reversing", "givenup", "contact"]


def build():
    cmd = ["g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-I.", "-Isrc", "-Idynamics", "tools/lanesim/lanesim.cpp", "src/LaneRoad.cpp",
           "src/LaneDrive.cpp", "-o", BINARY]
    os.makedirs(OUT, exist_ok=True)
    result = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    if result.returncode:
        sys.exit("build failed:\n" + result.stderr)
    if result.stderr.strip():
        print(result.stderr)


def extract_baked():
    """The 7 column roads from the last commit that had them, later commits carry the rebake."""
    folder = SETS["baked7"]
    os.makedirs(folder, exist_ok=True)
    names = subprocess.run(["git", "ls-tree", "--name-only", BAKED_COMMIT, ROAD_DIR + "/"], cwd=ROOT, capture_output=True, text=True).stdout.split()
    for name in names:
        if not name.endswith(".txt"):
            continue
        text = subprocess.run(["git", "show", BAKED_COMMIT + ":" + name], cwd=ROOT, capture_output=True, text=True).stdout
        with open(os.path.join(folder, os.path.basename(name)), "w") as f:
            f.write(text)


def roads(set_name):
    return sorted(glob.glob(os.path.join(SETS[set_name], "*.txt")))


def info(set_name, half_width, cache={}):
    key = (set_name, half_width)
    if key not in cache:
        rows = {}
        for path in roads(set_name):
            cmd = [BINARY, "--info", path, "--halfwidth", str(half_width)]
            statics = os.path.join(STATICS, os.path.basename(path)[:-4] + ".json")
            if os.path.exists(statics):
                cmd += ["--statics", statics]
            out = subprocess.run(cmd, capture_output=True, text=True)
            if out.returncode == 0:
                row = json.loads(out.stdout)
                rows[row["road"]] = row
        cache[key] = rows
    return cache[key]


def half_width(scenario):
    if "trafficHalfWidth" in scenario:
        return scenario["trafficHalfWidth"]
    if "soak" in scenario:
        return None
    widths = [CLASS_HALF_WIDTH[v.get("class", "car")] for v in scenario.get("vehicles", [])]
    return max(widths) if widths else DEFAULT_HALF_WIDTH


def pick_roads(scenario, set_name):
    if "roads" in scenario:
        return [tuple(scenario["roads"])]
    road = scenario.get("road", "*")
    w = half_width(scenario)
    rows = info(set_name, w if w is not None else DEFAULT_HALF_WIDTH)
    if road == "*":
        return sorted(rows)
    if isinstance(road, str):
        return [road]
    field, best = PICKS[road["pick"]]
    usable = {name: row for name, row in rows.items() if row[field] > 0}
    if not usable:
        return []
    if field == "narrowUsable" and not any(row[field] for row in rows.values()):
        field = "narrow"
        usable = {name: row for name, row in rows.items() if row[field] > 0}
    return [best(usable, key=lambda name: (usable[name][field], usable[name]["narrow"] if field == "narrowUsable" else 0))]


def run_one(job):
    scenario_path, set_name, road, hz, w, tag = job
    stem = os.path.join(OUT, set_name, tag)
    cmd = [BINARY, "--scenario", scenario_path, "--roads-dir", SETS[set_name], "--statics-dir", STATICS, "--hz", str(hz),
           "--set", set_name, "--trace", stem + ".trace.json", "--metrics", stem + ".metrics.json"]
    if w is not None:
        cmd += ["--halfwidth", str(w)]
    for name in (road if isinstance(road, tuple) else (road,)):
        cmd += ["--road", name]
    result = subprocess.run(cmd, capture_output=True, text=True)
    if result.returncode:
        return job, None, result.stderr.strip()
    with open(stem + ".metrics.json") as f:
        metrics = json.load(f)
    with open(stem + ".trace.json") as f:
        trace_text = f.read()
    events, hits = {}, {}
    for e in json.loads(trace_text)["events"]:
        events[e["type"]] = events.get(e["type"], 0) + 1
        if e["type"] == "collision-static":
            edid = e["note"].split(" ")[0]
            hits[edid] = hits.get(edid, 0) + 1
    metrics["events"] = events
    metrics["staticHits"] = hits
    with open(os.path.join(HERE, "view.html")) as f:
        page = f.read().replace("/*TRACE*/null", trace_text)
    with open(stem + ".html", "w") as f:
        f.write(page)
    return job, metrics, ""


def lookup(metrics, path):
    if path.startswith("ride:"):
        _, rid, field = path.split(":", 2)
        ride = next((r for r in metrics["rides"] if r["id"] == int(rid)), None)
        if ride is None:
            return None
        if field == "still.total":
            return sum(ride["still"].values())
        if field.startswith("still."):
            return ride["still"][field[6:]]
        if field == "resolve":
            return ride["endTime"] - ride["firstStill"] if ride["firstStill"] >= 0 and ride["endTime"] >= 0 else (0 if ride["endTime"] >= 0 else 1e9)
        return ride.get(field)
    if path.startswith("still."):
        return metrics["still"][path[6:]]
    if path.startswith("events."):
        return metrics["events"].get(path[7:], 0)
    return metrics.get(path)


def check(metrics, expect):
    failures = []
    for path, op, want in expect:
        got = lookup(metrics, path)
        ok = got is not None and {
            "==": lambda: got == want, "<=": lambda: got <= want, ">=": lambda: got >= want, "<": lambda: got < want, ">": lambda: got > want,
            "in": lambda: got in want}[op]()
        if not ok:
            failures.append(f"{path} {op} {want} (got {got if not isinstance(got, float) else round(got, 2)})")
    return failures


def fmt(v, digits=1):
    return f"{v:.{digits}f}" if isinstance(v, float) else str(v)


def top_still(metrics, count=3):
    total = metrics["rideSeconds"] or 1
    items = sorted(((v, k) for k, v in metrics["still"].items() if v > 0), reverse=True)[:count]
    return ", ".join(f"{k} {v / total * 100:.1f}%" for v, k in items)


def row_html(result):
    m, rel = result["metrics"], result["link"]
    status = "PASS" if not result["failures"] else "FAIL"
    colour = "#c8f0c8" if status == "PASS" else "#f6c8c8"
    cells = [
        f'<a href="{rel}">{html.escape(result["tag"])}</a>', html.escape(m["meta"]["road"]), f'{m["meta"]["hz"]}',
        f'<span style="background:{colour}">{status}</span>', f'{m["completed"]}/{m["spawned"]}', fmt(m["travelRatio"], 2),
        f'{m["stillShare"] * 100:.1f}%', top_still(m), fmt(m["longestStill"]), f'{m["collisionsVehicle"]}/{m["collisionsStatic"]} ({m.get("brushes", 0)}/{m.get("brushesStatic", 0)})',
        fmt(m["minSeparation"], 0), f'{m["conflicts"]} ({fmt(m["conflictSeconds"])} s)', fmt(m["exposureUnheld"]), fmt(m["reversed"], 0),
        fmt(m["flipsPerMinute"], 2), str(m["reverses"]), str(m.get("turns", 0)), str(m["giveups"]), str(m["wrongLeg"]), f'{m["grantExpiries"]}',
        f'{m["starvedStuck"]:.0f} / {m["starvedBoth"]:.0f} / {m["starvedOther"]:.0f}', f'{m["mutuals"]} ({m["mutualSeconds"]:.0f} s)', str(m["holdSwings"]),
        f'{fmt(m["stepMean"], 1)} / {fmt(m["stepP99"], 0)} / {fmt(m["stepMax"], 0)}', f'{fmt(m["driveMean"], 1)} / {fmt(m["driveP99"], 0)} / {fmt(m["driveMax"], 0)}',
        f'{m["staticsOnRoad"]}/{m["staticsLoaded"]}' if m["staticsFile"] else "no file", html.escape("; ".join(result["failures"])),
    ]
    return "<tr>" + "".join(f"<td>{c}</td>" for c in cells) + "</tr>"


HEADER = ["scenario", "road", "Hz", "result", "done/spawned", "travel ratio", "still share", "top still reasons", "longest still s", "collisions v/s (brushes)",
          "min sep", "conflicts", "unheld opposing s", "reversed u", "flips/min", "reverses", "turns", "give-ups", "wrong leg", "grant lapses",
          "starved at a free section s (stuck blocker / both ways / other)", "deadlock rings (ride s)", "hold swings", "step us mean/p99/max", "drive us mean/p99/max", "statics on road/loaded",
          "failed checks"]


SOAKS = ["12-soak", "13-soak-no-statics", "22-soak-eight", "23-soak-eight-no-statics", "14-soak-straight-sweep", "20-soak-obnd", "21-soak-routed", "15-soak-primm-group", "16-soak-188-group"]


def soak_totals(results, name):
    rows = [r["metrics"] for r in results if r["metrics"]["meta"]["name"] == name]
    if not rows:
        return None
    total = {k: 0.0 for k in ["rideSeconds", "stillSeconds", "collisionsVehicle", "collisionsStatic", "giveups", "wrongLeg", "completed", "spawned",
                              "reverses", "turns", "conflicts", "conflictSeconds", "exposureUnheld", "grantExpiries", "locateFails", "starvedStuck",
                              "starvedBoth", "starvedOther", "mutuals", "mutualSeconds", "holdSwings", "brushes", "brushesStatic"]}
    hits = {}
    still = {k: 0.0 for k in STILL}
    step_sum = step_max = drive_sum = drive_max = step_p99 = 0.0
    ratio_sum = ratio_n = 0
    for m in rows:
        for k in total:
            total[k] += m.get(k, 0)
        for k in still:
            still[k] += m["still"][k]
        for k, v in m["staticHits"].items():
            hits[k] = hits.get(k, 0) + v
        step_sum += m["stepMean"]
        step_p99 = max(step_p99, m["stepP99"])
        step_max = max(step_max, m["stepMax"])
        drive_sum += m["driveMean"]
        drive_max = max(drive_max, m["driveMax"])
        ratio_sum += m["travelRatio"] * m["travelRatios"]
        ratio_n += m["travelRatios"]
    total["still"] = still
    total["stepMean"] = step_sum / len(rows)
    total["stepMax"] = step_max
    total["stepP99"] = step_p99
    total["hits"] = hits
    total["driveMean"] = drive_sum / len(rows)
    total["driveMax"] = drive_max
    total["travelRatio"] = ratio_sum / ratio_n if ratio_n else 0
    total["roads"] = len(rows)
    return total


def soak_html(name, t, soak):
    if not t:
        return f"<p>{soak}: not run</p>"
    secs = t["rideSeconds"] or 1
    reasons = "".join(f"<tr><td>{k}</td><td>{v:.0f} s</td><td>{v / secs * 100:.2f}%</td></tr>" for k, v in sorted(t["still"].items(), key=lambda x: -x[1]) if v > 0)
    hits = ", ".join(f"{k} {v}" for k, v in sorted(t["hits"].items(), key=lambda x: -x[1])[:10]) or "none"
    return (f"<h3>{soak} totals, {name} ({t['roads']} runs x 600 s)</h3><p>ride seconds {t['rideSeconds']:.0f}, stationary {t['stillSeconds']:.0f} s "
            f"({t['stillSeconds'] / secs * 100:.1f}%), trips completed {t['completed']:.0f} of {t['spawned']:.0f} spawned, travel ratio {t['travelRatio']:.2f}, "
            f"collisions vehicle {t['collisionsVehicle']:.0f} static {t['collisionsStatic']:.0f} (brushes {t['brushes']:.0f}/{t['brushesStatic']:.0f}), give-ups {t['giveups']:.0f}, recovery reverses {t['reverses']:.0f}, turns {t['turns']:.0f}, "
            f"wrong-leg samples {t['wrongLeg']:.0f}, locate failures {t['locateFails']:.0f}, conflicts {t['conflicts']:.0f} ({t['conflictSeconds']:.1f} s), "
            f"unheld opposing-lane seconds {t['exposureUnheld']:.1f}, grant lapses {t['grantExpiries']:.0f}, ride seconds held at a free section with no grant: "
            f"{t['starvedStuck']:.0f} as a stuck blocker, {t['starvedBoth']:.0f} with both ways waiting, {t['starvedOther']:.0f} other. "
            f"Deadlock rings {t['mutuals']:.0f} ({t['mutualSeconds']:.0f} s), hold swings {t['holdSwings']:.0f}. "
            f"Step {t['stepMean']:.1f} us mean / {t['stepP99']:.0f} us worst road p99 / {t['stepMax']:.0f} us max, Drive {t['driveMean']:.1f} us mean / {t['driveMax']:.0f} us max. "
            f"Statics hit most: {hits}</p><table border=1><tr><th>stationary reason</th><th>seconds</th><th>share of ride time</th></tr>{reasons}</table>")


def report(results, skipped, notes):
    parts = ["<!DOCTYPE html><html lang='en'><head><meta charset='utf-8'><title>lanesim report</title>",
             "<style>body{font:13px sans-serif} table{border-collapse:collapse} td,th{border:1px solid #bbb;padding:2px 4px;vertical-align:top}</style></head><body>",
             "<h2>Lane traffic offline simulator</h2>"]
    for note in notes:
        parts.append(f"<p>{html.escape(note)}</p>")
    for set_name in SETS:
        rows = [r for r in results if r["set"] == set_name]
        rows.sort(key=lambda r: r["tag"])
        passed = sum(1 for r in rows if not r["failures"])
        parts.append(f"<h3>{set_name}: {passed}/{len(rows)} passed</h3><table><tr>" + "".join(f"<th>{h}</th>" for h in HEADER) + "</tr>")
        parts.extend(row_html(r) for r in rows)
        parts.append("</table>")
        for soak in SOAKS:
            parts.append(soak_html(set_name, soak_totals(rows, soak), soak))
    parts.append("<h3>baked 7 column against rebaked 8 column</h3><table><tr><th>scenario</th><th>baked7</th><th>rebake8</th><th>still share</th><th>collisions v/s</th><th>give-ups</th></tr>")
    by = {}
    for r in results:
        by.setdefault(r["tag"].split("@")[0], {})[r["set"]] = r
    for tag in sorted(by):
        a, b = by[tag].get("baked7"), by[tag].get("rebake8")
        res = lambda r: "-" if not r else ("PASS" if not r["failures"] else "FAIL")
        share = lambda r: "-" if not r else f'{r["metrics"]["stillShare"] * 100:.1f}%'
        coll = lambda r: "-" if not r else f'{r["metrics"]["collisionsVehicle"]}/{r["metrics"]["collisionsStatic"]}'
        gu = lambda r: "-" if not r else str(r["metrics"]["giveups"])
        parts.append(f"<tr><td>{html.escape(tag)}</td><td>{res(a)}</td><td>{res(b)}</td><td>{share(a)} / {share(b)}</td><td>{coll(a)} / {coll(b)}</td><td>{gu(a)} / {gu(b)}</td></tr>")
    parts.append("</table>")
    if skipped:
        parts.append("<h3>not run</h3><ul>" + "".join(f"<li>{html.escape(s)}</li>" for s in skipped) + "</ul>")
    parts.append("</body></html>")
    with open(os.path.join(OUT, "report.html"), "w") as f:
        f.write("\n".join(parts))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--only", nargs="*", help="scenario name prefixes")
    parser.add_argument("--sets", nargs="*", default=list(SETS))
    parser.add_argument("--set-dir", action="append", default=[], help="name=path, a further road set to run")
    parser.add_argument("--no-build", action="store_true")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    args = parser.parse_args()
    for spec in args.set_dir:
        name, path = spec.split("=", 1)
        SETS[name] = os.path.abspath(path)
    if not args.no_build:
        build()
    extract_baked()
    notes = []
    if not os.path.isdir(STATICS):
        notes.append("no statics folder, every scenario ran without statics")
    jobs, skipped = [], []
    for path in sorted(glob.glob(os.path.join(HERE, "scenarios", "*.json"))):
        with open(path) as f:
            scenario = json.load(f)
        name = scenario["name"]
        if args.only and not any(name.startswith(p) for p in args.only):
            continue
        for set_name in args.sets:
            os.makedirs(os.path.join(OUT, set_name), exist_ok=True)
            picked = pick_roads(scenario, set_name)
            if not picked:
                skipped.append(f"{name} on {set_name}: no road has the feature it needs")
            for road in picked:
                for road_name in (road if isinstance(road, tuple) else (road,)):
                    if not os.path.exists(os.path.join(STATICS, road_name + ".json")):
                        notes.append(f"{road_name}: no statics file, ran without statics")
                for hz in scenario.get("hz", [60]):
                    tag = name + ("@" + road if scenario.get("road") == "*" else "") + ("" if hz == 60 else f"-{hz}hz")
                    jobs.append((path, set_name, road, hz, half_width(scenario), tag))
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for job, metrics, error in pool.map(run_one, jobs):
            path, set_name, road, hz, w, tag = job
            if metrics is None:
                skipped.append(f"{tag} on {set_name}: {error}")
                continue
            with open(path) as f:
                expect = json.load(f).get("expect", [])
            failures = check(metrics, expect)
            results.append({"set": set_name, "tag": tag, "metrics": metrics, "failures": failures, "link": f"{set_name}/{tag}.html"})
            print(f"{set_name:8} {tag:40} {'PASS' if not failures else 'FAIL'} {'; '.join(failures)}")
    report(results, skipped, sorted(set(notes)))
    with open(os.path.join(OUT, "results.json"), "w") as f:
        json.dump([{k: v for k, v in r.items()} for r in results], f)
    print("report:", os.path.join(OUT, "report.html"))


if __name__ == "__main__":
    main()
