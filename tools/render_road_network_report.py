#!/usr/bin/env python3
import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def render(source, destination):
    evidence = json.loads(source.read_text())
    gaps = source.with_name(source.stem.replace("road-network-", "road-network-gaps-") + ".json")
    if gaps != source and gaps.exists():
        checks = json.loads(gaps.read_text())
        if checks["source_sha256"] != hashlib.sha256(source.read_bytes()).hexdigest():
            raise ValueError("Gap audit is stale; rerun audit_road_network_gaps.py")
        evidence["gap_checks"] = checks
    #large forensic lists stay in the evidence file; the report is fully self-contained for viewing.
    for key in ("meshes",):
        evidence.pop(key)
    template = (ROOT / "tools/road_network/report.html").read_text()
    packed = json.dumps(evidence, separators=(",", ":")).replace("<", "\\u003c").replace("&", "\\u0026")
    destination.write_text(template.replace("__EVIDENCE__", packed), encoding="utf-8")
    print(destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=ROOT / "docs/evidence/road-network-20261016.json")
    parser.add_argument("--output", type=Path, default=ROOT / "docs/AUTOMATIC_ROADS_20261016.html")
    args = parser.parse_args()
    render(args.source, args.output)
