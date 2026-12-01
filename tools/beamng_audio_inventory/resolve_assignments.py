#!/usr/bin/env python3

import argparse
import hashlib
import json
from pathlib import Path


def load(path):
    return json.loads(Path(path).read_text(encoding="utf-8"))


def resolve(assignments, inventory):
    sets = {item["id"]: item for item in inventory["engine_sets"]}
    resolved = []
    for assignment in assignments["assignments"]:
        result = {
            "vehicle_profile": assignment["vehicle_profile"],
            "vehicle_name": assignment["vehicle_name"],
            "form": assignment["form"],
            "decision": assignment["decision"],
            "engine_set_id": assignment.get("engine_set_id"),
        }
        set_id = assignment.get("engine_set_id")
        if not set_id:
            result["profiles"] = []
            resolved.append(result)
            continue
        if set_id not in sets:
            raise ValueError(f"unknown engine set: {set_id}")
        engine_set = sets[set_id]
        result["source_vehicle_or_engine_name"] = engine_set["source_vehicle_or_engine_name"]
        result["reference_jbeam"] = assignment["reference_jbeam"]
        result["idle_rpm"] = assignment["idle_rpm"]
        result["start"] = assignment.get("start")
        result["shutdown"] = assignment.get("shutdown")
        result["second_best"] = assignment.get("second_best")
        result["profiles"] = []
        for key in ("engine_profile", "exhaust_profile"):
            name = assignment.get(key)
            if not name:
                continue
            matches = [profile for profile in engine_set["blend_profiles"] if profile["sample_name"] == name]
            if len(matches) != 1:
                raise ValueError(f"{set_id} does not contain exactly one {name!r}")
            profile = matches[0]
            result["profiles"].append(
                {
                    "sample_name": profile["sample_name"],
                    "layer": profile["layer"],
                    "configuration": profile["configuration"],
                    "banks": profile["banks"],
                }
            )
        resolved.append(result)
    return resolved


def main():
    root = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description="Resolve vehicle donor decisions to exact source paths and RPM nodes")
    parser.add_argument("--assignments", default=str(root / "vehicle_assignments.json"))
    parser.add_argument("--engine-sets", default=str(root / "engine_sets.json"))
    parser.add_argument("--output", default=str(root / "selected_sources.json"))
    args = parser.parse_args()
    assignments_bytes = Path(args.assignments).read_bytes()
    inventory_bytes = Path(args.engine_sets).read_bytes()
    output = {
        "schema_version": 1,
        "assignment_sha256": hashlib.sha256(assignments_bytes).hexdigest(),
        "engine_sets_sha256": hashlib.sha256(inventory_bytes).hexdigest(),
        "vehicles": resolve(json.loads(assignments_bytes), json.loads(inventory_bytes)),
    }
    Path(args.output).write_text(json.dumps(output, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"output": str(Path(args.output).resolve()), "vehicles": len(output["vehicles"])}, indent=2))


if __name__ == "__main__":
    main()
