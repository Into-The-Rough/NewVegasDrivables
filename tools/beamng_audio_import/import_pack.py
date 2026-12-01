#!/usr/bin/env python3

import argparse
import hashlib
import json
import os
import posixpath
import sys
import zipfile
from collections import defaultdict
from pathlib import Path, PurePosixPath


def safe_source_path(value):
    value = value.replace("\\", "/")
    path = PurePosixPath(posixpath.normpath(value))
    if path.is_absolute() or ".." in path.parts or not path.parts:
        raise ValueError(f"unsafe source path: {value}")
    return path.as_posix()


def sha256_file(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while True:
            block = stream.read(1024 * 1024)
            if not block:
                break
            digest.update(block)
    return digest.hexdigest()


class Source:
    def __init__(self, path):
        self.path = Path(path).expanduser().resolve()
        self.archive = zipfile.ZipFile(self.path) if zipfile.is_zipfile(self.path) else None
        if self.archive:
            self.members = {safe_source_path(info.filename): info.filename for info in self.archive.infolist() if not info.is_dir()}
        elif self.path.is_dir():
            self.members = None
        else:
            raise ValueError(f"pack is neither a directory nor a readable ZIP: {self.path}")

    def close(self):
        if self.archive:
            self.archive.close()

    def exists(self, relative):
        relative = safe_source_path(relative)
        return relative in self.members if self.archive else (self.path / relative).is_file()

    def copy(self, relative, destination, expected_hash):
        relative = safe_source_path(relative)
        digest = hashlib.sha256()
        if self.archive:
            input_stream = self.archive.open(self.members[relative])
        else:
            input_stream = (self.path / relative).open("rb")
        temporary = destination.with_name(destination.name + ".tmp")
        try:
            with input_stream, temporary.open("wb") as output:
                while True:
                    block = input_stream.read(1024 * 1024)
                    if not block:
                        break
                    digest.update(block)
                    output.write(block)
            actual = digest.hexdigest()
            if actual != expected_hash:
                raise ValueError(f"source changed or inventory hash is stale for {relative}: {actual} != {expected_hash}")
            os.replace(temporary, destination)
        finally:
            temporary.unlink(missing_ok=True)


def load_json(path):
    return json.loads(Path(path).read_text(encoding="utf-8"))


def find_profile(engine_set, name):
    matches = [profile for profile in engine_set["blend_profiles"] if profile["sample_name"] == name]
    if len(matches) != 1:
        raise ValueError(f"engine set {engine_set['id']} does not contain exactly one profile named {name!r}")
    return matches[0]


def validate_bank(profile, bank):
    rpms = [float(node["rpm"]) for node in bank["nodes"]]
    for index in range(1, len(rpms)):
        if rpms[index] <= rpms[index - 1]:
            reason = "duplicate" if rpms[index] == rpms[index - 1] else "unsorted"
            raise ValueError(f"{profile['sample_name']} {bank['state']} has {reason} RPM {rpms[index]}")


def manifest_index(manifest):
    result = defaultdict(list)
    for record in manifest["records"]:
        result[record["relative_source_path"]].append(record)
    return result


def one_manifest_record(records, path):
    matches = records.get(path, [])
    if not matches:
        raise ValueError(f"selected source is absent from inventory manifest: {path}")
    hashes = {record["sha256"] for record in matches}
    if len(hashes) != 1 or "" in hashes:
        raise ValueError(f"selected source has ambiguous or missing inventory hash: {path}")
    return matches[0]


def selected_variant(profile, jbeam, layer=None):
    matches = [variant for variant in profile.get("jbeam_variants", [])
               if variant["jbeam"] == jbeam and (layer is None or variant.get("layer", layer) == layer)]
    if len(matches) != 1:
        raise ValueError(f"{profile['sample_name']} does not have one JBeam variant {jbeam!r}")
    return matches[0]


def first_number(variant, key):
    values = variant.get("parameters", {}).get(key, [])
    return float(values[0]) if values else None


def clean_number(value):
    if float(value).is_integer():
        return str(int(value))
    return f"{float(value):.6f}".rstrip("0").rstrip(".")


def collect_plan(source, manifest, engine_sets, assignments, selected_ids):
    sets_by_id = {engine_set["id"]: engine_set for engine_set in engine_sets["engine_sets"]}
    records = manifest_index(manifest)
    profiles = []
    assets = defaultdict(lambda: {"sources": [], "uses": []})
    for assignment in assignments["assignments"]:
        set_id = assignment.get("engine_set_id")
        if not set_id or (selected_ids and set_id not in selected_ids):
            continue
        if set_id not in sets_by_id:
            raise ValueError(f"assignment uses unknown engine set: {set_id}")
        engine_set = sets_by_id[set_id]
        engine_profile = find_profile(engine_set, assignment["engine_profile"])
        exhaust_profile = find_profile(engine_set, assignment["exhaust_profile"]) if assignment.get("exhaust_profile") else None
        reference_jbeam = assignment["reference_jbeam"]
        engine_variant = selected_variant(engine_profile, reference_jbeam, "engine")
        exhaust_variant = selected_variant(exhaust_profile, reference_jbeam, "exhaust") if exhaust_profile else None
        profile_record = {
            "assignment": assignment,
            "engine_set": engine_set,
            "engine_profile": engine_profile,
            "exhaust_profile": exhaust_profile,
            "engine_variant": engine_variant,
            "exhaust_variant": exhaust_variant,
            "nodes": {},
            "samples": {},
        }
        for layer, profile in (("engine", engine_profile), ("exhaust", exhaust_profile)):
            if not profile:
                continue
            for bank in profile["banks"]:
                validate_bank(profile, bank)
                state = "off" if bank["state"] == "off-load" else "on" if bank["state"] == "on-load" else bank["state"]
                output_nodes = []
                for node in bank["nodes"]:
                    path = safe_source_path(node["path"])
                    if not source.exists(path):
                        raise FileNotFoundError(f"selected mapped sample is missing: {path}")
                    record = one_manifest_record(records, path)
                    suffix = Path(path).suffix.lower()
                    store = f"samples/{record['sha256']}{suffix}"
                    assets[record["sha256"]]["sources"].append({"path": path, "manifest": record, "store": store})
                    assets[record["sha256"]]["uses"].append(
                        {"vehicle": assignment["vehicle_name"], "profile": profile["sample_name"], "layer": layer, "state": state, "rpm": node["rpm"]}
                    )
                    output_nodes.append({"rpm": node["rpm"], "path": store, "source": path})
                profile_record["nodes"][f"{layer}.{state}"] = output_nodes
        idle_rpm = assignment.get("idle_rpm")
        if idle_rpm is not None:
            idle_nodes = [node for node in profile_record["nodes"].get("engine.off", []) if float(node["rpm"]) == float(idle_rpm)]
            if len(idle_nodes) != 1:
                raise ValueError(f"{assignment['vehicle_name']} idle RPM does not select exactly one engine off-load node: {idle_rpm}")
            profile_record["samples"]["idle"] = idle_nodes[0]["path"]
            profile_record["idle_rpm"] = idle_rpm
        for state in ("start", "shutdown"):
            value = assignment.get(state)
            if not value:
                continue
            path = safe_source_path(value)
            if not source.exists(path):
                raise FileNotFoundError(f"selected {state} sample is missing: {path}")
            record = one_manifest_record(records, path)
            suffix = Path(path).suffix.lower()
            store = f"samples/{record['sha256']}{suffix}"
            assets[record["sha256"]]["sources"].append({"path": path, "manifest": record, "store": store})
            assets[record["sha256"]]["uses"].append({"vehicle": assignment["vehicle_name"], "state": state})
            profile_record["samples"][state] = store
        profiles.append(profile_record)
    if selected_ids:
        used = {profile["assignment"]["engine_set_id"] for profile in profiles}
        missing = selected_ids - used
        if missing:
            raise ValueError("requested engine sets are not selected by any assignment: " + ", ".join(sorted(missing)))
    return profiles, assets


def profile_ini(profiles):
    lines = [
        ";generated working-master profiles; not loaded by the current DLL",
        ";all donor paths are content-addressed raw sources and require a separate runtime-format pass",
        "",
    ]
    parameter_map = {
        "mainGain": "MainGainDb",
        "onLoadGain": "OnLoadGain",
        "offLoadGain": "OffLoadGain",
        "minLoadMix": "MinimumLoadMix",
        "maxLoadMix": "MaximumLoadMix",
    }
    for profile in profiles:
        assignment = profile["assignment"]
        identifier = assignment["vehicle_name"].lower().replace(" ", "_")
        lines.extend(
            [
                f"[AudioProfile.{identifier}]",
                f"sForm={assignment['form']}",
                f"sSourceEngineSet={assignment['engine_set_id']}",
                f"sReferenceJBeam={assignment['reference_jbeam']}",
                "sFormatStatus=working-masters-not-runtime-ready",
                "sTuningStatus=initial-unvalidated",
                "bRequiresMonoDerivative=1",
                "sIdleMode=lowest-non-silent-bank-node",
                "sCrossfadeCurve=equal-power",
                "sMissingOffLoadFallback=use-on-load",
                "sMissingLayerFallback=omit",
                "fCrossfadeWidth=1",
                "fPitchMinimum=0.75",
                "fPitchMaximum=1.35",
                "fRpmSmoothingSeconds=0.08",
                "fLoadSmoothingSeconds=0.12",
                "fShiftMinimumGain=0.78",
                "fShiftAttackFraction=0.15",
                "fShiftReleaseFraction=0.45",
                "fShiftRpmGlideStartFraction=0.1",
                "fShiftRpmGlideEndFraction=0.8",
                "fShiftNodeFadeScale=0.2",
                "fLayerEngineGain=1",
                "fLayerExhaustGain=1",
                "fMinimumDistance=0",
                "fMaximumDistance=0",
                "fLoopGainVariationDb=0",
                "fLoopPitchVariationCents=0",
            ]
        )
        for layer, variant in (("Engine", profile["engine_variant"]), ("Exhaust", profile["exhaust_variant"])):
            if not variant:
                continue
            for source_key, output_key in parameter_map.items():
                value = first_number(variant, source_key)
                if value is not None:
                    lines.append(f"f{layer}{output_key}={clean_number(value)}")
        all_rpms = [float(node["rpm"]) for nodes in profile["nodes"].values() for node in nodes]
        lines.append(f"fSourceMinimumRPM={clean_number(min(all_rpms))}")
        lines.append(f"fSourceMaximumRPM={clean_number(max(all_rpms))}")
        if profile.get("idle_rpm") is not None:
            lines.append(f"fIdleReferenceRPM={clean_number(profile['idle_rpm'])}")
        for state, path in profile["samples"].items():
            lines.append(f"sSample.{state}={path}")
        for group in ("limiter", "upshift", "downshift", "reversal", "turboRelease", "backfire"):
            lines.append(f"{group}.count=0")
        for bank_name in ("engine.off", "engine.on", "exhaust.off", "exhaust.on"):
            nodes = profile["nodes"].get(bank_name, [])
            lines.append(f"{bank_name}.count={len(nodes)}")
            for index, node in enumerate(nodes):
                lines.append(f"{bank_name}.{index}={clean_number(node['rpm'])}|{node['path']}|1")
        lines.append("transmission.count=0")
        lines.append("chain.count=0")
        lines.append("")
    return "\n".join(lines)


def provenance(source, profiles, assets):
    outputs = []
    for digest, group in sorted(assets.items()):
        unique_sources = []
        seen = set()
        for item in group["sources"]:
            if item["path"] in seen:
                continue
            seen.add(item["path"])
            record = item["manifest"]
            unique_sources.append(
                {
                    "relative_source_path": item["path"],
                    "absolute_source_path": record["absolute_source_path"],
                    "codec": record["codec"],
                    "sample_rate_hz": record["sample_rate_hz"],
                    "bit_depth": record["bit_depth"],
                    "channel_count": record["channel_count"],
                    "duration_seconds": record["duration_seconds"],
                    "configuration": record["referencing_configuration_file"],
                }
            )
        outputs.append(
            {
                "output": group["sources"][0]["store"],
                "sha256": digest,
                "source_candidates": unique_sources,
                "uses": group["uses"],
            }
        )
    return {
        "schema_version": 1,
        "pack": str(source.path),
        "profile_file": "NewVegasDrivablesAudio.ini",
        "runtime_ready": False,
        "runtime_blockers": [
            "selected pack assets are stereo while positional FNV playback requires mono",
            "the current DLL does not parse the generated profile format or own the required mixer voices",
            "direct OGG support through the current file-handle path has not been established",
        ],
        "assignments": [profile["assignment"] for profile in profiles],
        "outputs": outputs,
    }


def write_plan(source, output, profiles, assets, dry_run):
    prov = provenance(source, profiles, assets)
    total = sum(int(group["sources"][0]["manifest"]["file_size_bytes"]) for group in assets.values())
    summary = {
        "dry_run": dry_run,
        "vehicle_profiles": len(profiles),
        "unique_assets": len(assets),
        "source_references": sum(len(group["uses"]) for group in assets.values()),
        "bytes_to_copy": total,
        "output": str(output),
    }
    if dry_run:
        print(json.dumps(summary, indent=2))
        return summary
    output.mkdir(parents=True, exist_ok=True)
    (output / "samples").mkdir(exist_ok=True)
    for digest, group in sorted(assets.items()):
        selected = group["sources"][0]
        destination = output / selected["store"]
        if destination.exists():
            if sha256_file(destination) != digest:
                raise ValueError(f"existing output does not match provenance hash: {destination}")
            continue
        source.copy(selected["path"], destination, digest)
    (output / "NewVegasDrivablesAudio.ini").write_text(profile_ini(profiles), encoding="utf-8")
    (output / "provenance_manifest.json").write_text(json.dumps(prov, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps(summary, indent=2))
    return summary


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description="Extract only assigned BeamNG audio banks into a deduplicated working set")
    parser.add_argument("--pack", required=True)
    parser.add_argument("--assignments", default=str(root / "beamng_audio_inventory" / "vehicle_assignments.json"))
    parser.add_argument("--inventory", default=str(root / "beamng_audio_inventory" / "engine_sets.json"))
    parser.add_argument("--manifest", default=str(root / "beamng_audio_inventory" / "pack_manifest.json"))
    parser.add_argument("--output", required=True)
    parser.add_argument("--engine-set", action="append")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    selected = {value for item in (args.engine_set or []) for value in item.split(",") if value}
    source = Source(args.pack)
    try:
        profiles, assets = collect_plan(
            source,
            load_json(args.manifest),
            load_json(args.inventory),
            load_json(args.assignments),
            selected,
        )
        if not profiles:
            raise ValueError("selection produced no vehicle profiles")
        write_plan(source, Path(args.output).expanduser().resolve(), profiles, assets, args.dry_run)
    except (ValueError, FileNotFoundError, KeyError, json.JSONDecodeError, zipfile.BadZipFile) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    finally:
        source.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
