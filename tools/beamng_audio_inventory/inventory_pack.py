#!/usr/bin/env python3

import argparse
import contextlib
import csv
import hashlib
import json
import os
import posixpath
import re
import shutil
import subprocess
import sys
import tempfile
import wave
import zipfile
from collections import Counter, defaultdict
from pathlib import Path


AUDIO_EXTENSIONS = {".wav", ".flac", ".ogg", ".mp3", ".fsb", ".bank"}
CONFIG_EXTENSIONS = {".json", ".jbeam", ".pc", ".lua"}
MANIFEST_FIELDS = [
    "engine_set_identifier",
    "source_vehicle_or_engine_name",
    "layer",
    "state",
    "reference_rpm",
    "relative_source_path",
    "absolute_source_path",
    "codec",
    "sample_rate_hz",
    "bit_depth",
    "channel_count",
    "duration_seconds",
    "file_size_bytes",
    "sha256",
    "referencing_configuration_file",
    "notes",
    "confidence",
]
PROFILE_FIELDS = [
    "engine_set_identifiers",
    "sample_name",
    "layer",
    "state",
    "bank_index",
    "node_count",
    "minimum_rpm",
    "maximum_rpm",
    "strictly_increasing",
    "duplicate_rpms",
    "ordering_violations",
    "rpm_nodes",
    "sample_paths",
    "referencing_jbeam_files",
    "main_gain_values",
    "on_load_gain_values",
    "off_load_gain_values",
    "minimum_load_mix_values",
    "maximum_load_mix_values",
    "notes",
]


def normalized_path(value):
    value = value.replace("\\", "/")
    while "//" in value:
        value = value.replace("//", "/")
    value = posixpath.normpath(value).lstrip("/")
    return "" if value == "." else value


def slug(value):
    result = re.sub(r"[^a-z0-9]+", "_", value.lower()).strip("_")
    return result or "unnamed"


def unique(values):
    return list(dict.fromkeys(value for value in values if value not in (None, "")))


def parse_json_with_trailing_comma_repair(raw):
    text = raw.decode("utf-8-sig", "replace")
    try:
        return json.loads(text), False
    except json.JSONDecodeError:
        repaired = re.sub(r",(?=\s*[\]}])", "", text)
        return json.loads(repaired), True


def scalar_values(text, key):
    pattern = re.compile(
        r"[\"']?" + re.escape(key) + r"[\"']?\s*:\s*"
        r"(\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*'|[-+]?\d+(?:\.\d+)?|true|false)",
        re.IGNORECASE,
    )
    values = []
    for match in pattern.finditer(text):
        value = match.group(1)
        if value[:1] in ('\"', "'"):
            value = value[1:-1]
        values.append(value)
    return unique(values)


def object_blocks(text, key):
    pattern = re.compile(r"[\"']?" + re.escape(key) + r"[\"']?\s*:\s*\{", re.IGNORECASE)
    blocks = []
    for match in pattern.finditer(text):
        start = text.find("{", match.start())
        depth = 0
        quote = None
        escaped = False
        line_comment = False
        block_comment = False
        index = start
        while index < len(text):
            char = text[index]
            nxt = text[index + 1] if index + 1 < len(text) else ""
            if line_comment:
                if char in "\r\n":
                    line_comment = False
                index += 1
                continue
            if block_comment:
                if char == "*" and nxt == "/":
                    block_comment = False
                    index += 2
                else:
                    index += 1
                continue
            if quote:
                if escaped:
                    escaped = False
                elif char == "\\":
                    escaped = True
                elif char == quote:
                    quote = None
                index += 1
                continue
            if char in ('\"', "'"):
                quote = char
            elif char == "/" and nxt == "/":
                line_comment = True
                index += 2
                continue
            elif char == "/" and nxt == "*":
                block_comment = True
                index += 2
                continue
            elif char == "{":
                depth += 1
            elif char == "}":
                depth -= 1
                if depth == 0:
                    blocks.append(text[start : index + 1])
                    break
            index += 1
    return blocks


class PackSource:
    def __init__(self, source):
        self.path = Path(source).expanduser().resolve()
        if self.path.is_dir():
            self.kind = "directory"
            self.zip = None
            self.entries = {}
            for path in self.path.rglob("*"):
                if path.is_file():
                    rel = normalized_path(path.relative_to(self.path).as_posix())
                    stat = path.stat()
                    self.entries[rel] = {
                        "size": stat.st_size,
                        "compressed_size": stat.st_size,
                        "crc": None,
                        "mtime_ns": stat.st_mtime_ns,
                        "raw_name": rel,
                    }
        elif zipfile.is_zipfile(self.path):
            self.kind = "zip"
            self.zip = zipfile.ZipFile(self.path)
            self.entries = {}
            for info in self.zip.infolist():
                if info.is_dir():
                    continue
                rel = normalized_path(info.filename)
                self.entries[rel] = {
                    "size": info.file_size,
                    "compressed_size": info.compress_size,
                    "crc": info.CRC,
                    "mtime_ns": None,
                    "raw_name": info.filename,
                }
        else:
            raise ValueError(f"pack is neither a directory nor a readable ZIP: {self.path}")

    def close(self):
        if self.zip:
            self.zip.close()

    def open(self, rel):
        rel = normalized_path(rel)
        if rel not in self.entries:
            raise FileNotFoundError(rel)
        if self.kind == "zip":
            return self.zip.open(self.entries[rel]["raw_name"], "r")
        return (self.path / rel).open("rb")

    def read(self, rel):
        with self.open(rel) as stream:
            return stream.read()

    def absolute_member_path(self, rel):
        if self.kind == "zip":
            return f"{self.path}!/{rel}"
        return str((self.path / rel).resolve())

    def identity(self, rel):
        entry = self.entries[rel]
        return {
            "size": entry["size"],
            "crc": entry["crc"],
            "mtime_ns": entry["mtime_ns"],
        }

    def fingerprint(self):
        if self.kind == "zip":
            stat = self.path.stat()
            return {
                "kind": self.kind,
                "path": str(self.path),
                "size": stat.st_size,
                "mtime_ns": stat.st_mtime_ns,
            }
        return {"kind": self.kind, "path": str(self.path), "entries": len(self.entries)}


def parse_blends(pack):
    profiles = {}
    sample_refs = defaultdict(list)
    repairs = []
    for rel in sorted(pack.entries):
        if not rel.lower().endswith(".sfxblend2d.json"):
            continue
        data, repaired = parse_json_with_trailing_comma_repair(pack.read(rel))
        if repaired:
            repairs.append(rel)
        sample_name = re.sub(r"\.sfxblend2d\.json$", "", posixpath.basename(rel), flags=re.IGNORECASE)
        lowered = sample_name.lower()
        if lowered.endswith(" engine"):
            layer = "engine"
        elif lowered.endswith(" exhaust"):
            layer = "exhaust"
        elif lowered.endswith(" intake"):
            layer = "intake"
        else:
            layer = "other"
        banks = []
        for bank_index, bank in enumerate(data.get("samples", [])):
            state = "off-load" if bank_index == 0 else "on-load" if bank_index == 1 else "other"
            nodes = []
            for row in bank:
                if not isinstance(row, list) or len(row) < 2:
                    raise ValueError(f"malformed sample row in {rel}: {row!r}")
                sample_path = normalized_path(str(row[0]))
                rpm = row[1]
                if not isinstance(rpm, (int, float)):
                    raise ValueError(f"non-numeric RPM in {rel}: {row!r}")
                node = {"path": sample_path, "rpm": rpm}
                nodes.append(node)
                sample_refs[sample_path].append(
                    {
                        "sample_name": sample_name,
                        "layer": layer,
                        "state": state,
                        "rpm": rpm,
                        "configuration": rel,
                        "bank_index": bank_index,
                    }
                )
            rpms = [node["rpm"] for node in nodes]
            duplicates = sorted(rpm for rpm, count in Counter(rpms).items() if count > 1)
            violations = [
                {"index": index, "previous_rpm": rpms[index - 1], "rpm": rpms[index]}
                for index in range(1, len(rpms))
                if rpms[index] <= rpms[index - 1]
            ]
            banks.append(
                {
                    "bank_index": bank_index,
                    "state": state,
                    "nodes": nodes,
                    "strictly_increasing": not violations,
                    "duplicate_rpms": duplicates,
                    "ordering_violations": violations,
                }
            )
        profiles[sample_name] = {
            "sample_name": sample_name,
            "layer": layer,
            "configuration": rel,
            "event_name": data.get("eventName"),
            "header": data.get("header", {}),
            "repaired_trailing_comma": repaired,
            "banks": banks,
        }
    return profiles, sample_refs, repairs


def parse_jbeams(pack):
    parameter_keys = [
        "mainGain",
        "onLoadGain",
        "offLoadGain",
        "maxLoadMix",
        "minLoadMix",
        "lowShelfGain",
        "lowShelfFreq",
        "highShelfGain",
        "highShelfFreq",
        "eqLowGain",
        "eqLowFreq",
        "eqLowWidth",
        "eqHighGain",
        "eqHighFreq",
        "eqHighWidth",
        "fundamentalFrequencyCylinderCount",
        "eqFundamentalGain",
    ]
    engine_keys = [
        "idleRPM",
        "maxRPM",
        "maxPhysicalRPM",
        "hasRevLimiter",
        "starterSample",
        "starterSampleExhaust",
        "shutOffSampleEngine",
        "shutOffSampleExhaust",
        "starterVolume",
        "starterVolumeExhaust",
        "shutOffVolumeEngine",
        "shutOffVolumeExhaust",
        "starterThrottleKillTime",
        "idleRPMStartRate",
        "idleRPMStartCoef",
    ]
    auxiliary_keys = {
        "whineLoopEvent": ("forced-induction", "whine-loop"),
        "hissLoopEvent": ("turbo", "hiss-loop"),
        "bovSoundFileName": ("turbo", "release"),
        "flutterSoundFileName": ("turbo", "flutter"),
        "instantAfterFireSound": ("exhaust", "backfire-single"),
        "sustainedAfterFireSound": ("exhaust", "backfire-sustained"),
        "shiftAfterFireSound": ("exhaust", "backfire-shift"),
        "radiatorFanLoopEvent": ("auxiliary", "radiator-fan"),
        "gearWhineInputEvent": ("transmission", "input-whine"),
        "gearWhineOutputEvent": ("transmission", "output-whine"),
    }
    by_sample = defaultdict(list)
    direct_audio_refs = defaultdict(list)
    files = {}
    for rel in sorted(pack.entries):
        if not rel.lower().endswith(".jbeam"):
            continue
        text = pack.read(rel).decode("utf-8-sig", "replace")
        file_record = {key: scalar_values(text, key) for key in engine_keys}
        file_record["path"] = rel
        file_record["sound_profiles"] = []
        file_record["auxiliary_events"] = []
        for key, (layer, state) in auxiliary_keys.items():
            for value in scalar_values(text, key):
                event = {
                    "key": key,
                    "reference": value,
                    "layer": layer,
                    "state": state,
                    "external_event": value.lower().startswith("event:"),
                    "configuration": rel,
                }
                file_record["auxiliary_events"].append(event)
                if not event["external_event"]:
                    direct_audio_refs[normalized_path(value)].append(
                        {"layer": layer, "state": state, "configuration": rel, "key": key}
                    )
        for section, default_layer in (("soundConfig", "engine"), ("soundConfigExhaust", "exhaust")):
            for block in object_blocks(text, section):
                names = scalar_values(block, "sampleName")
                for sample_name in names:
                    parameters = {key: scalar_values(block, key) for key in parameter_keys}
                    record = {
                        "jbeam": rel,
                        "section": section,
                        "layer": default_layer,
                        "sample_name": sample_name,
                        "parameters": parameters,
                        "engine_parameters": {key: file_record[key] for key in engine_keys},
                        "auxiliary_events": file_record["auxiliary_events"],
                    }
                    by_sample[sample_name].append(record)
                    file_record["sound_profiles"].append(record)
        direct_keys = {
            "starterSample": ("engine", "start"),
            "starterSampleExhaust": ("exhaust", "start"),
            "shutOffSampleEngine": ("engine", "stop"),
            "shutOffSampleExhaust": ("exhaust", "stop"),
        }
        for key, (layer, state) in direct_keys.items():
            for value in file_record[key]:
                if value.lower().startswith("event:"):
                    continue
                sample_path = normalized_path(value)
                direct_audio_refs[sample_path].append(
                    {"layer": layer, "state": state, "configuration": rel, "key": key}
                )
        files[rel] = file_record
    return files, by_sample, direct_audio_refs


def engine_folder(rel):
    parts = normalized_path(rel).split("/")
    if len(parts) >= 5 and parts[:3] == ["art", "sound", "engine"]:
        return parts[3]
    return ""


def infer_unmapped_audio(rel):
    upper = posixpath.basename(rel).upper()
    layer = ""
    state = "other"
    evidence = []
    for token, candidate in (
        ("EXH", "exhaust"),
        ("EXHAUST", "exhaust"),
        ("INTAKE", "intake"),
        ("TRANSMISSION", "transmission"),
        ("GEARBOX", "transmission"),
        ("TURBO", "turbo"),
        ("SUPERCHARGER", "supercharger"),
        ("CHARGER", "supercharger"),
        ("CHAIN", "chain"),
        (" ENG ", "engine"),
    ):
        if token in upper:
            layer = candidate
            evidence.append(token.strip())
            break
    for token, candidate in (
        ("IDLE", "idle"),
        ("START", "start"),
        ("SHUTOFF", "stop"),
        ("SHUT OFF", "stop"),
        ("STOP", "stop"),
        ("LIMITER", "limiter"),
        ("SHIFT", "shift"),
        ("BACKFIRE", "backfire"),
        (" OFF ", "off-load"),
        (" ON ", "on-load"),
    ):
        if token in upper:
            state = candidate
            evidence.append(token.strip())
            break
    return layer, state, evidence


def probe_audio(path):
    if path.suffix.lower() == ".wav":
        try:
            with contextlib.closing(wave.open(str(path), "rb")) as stream:
                rate = stream.getframerate()
                frames = stream.getnframes()
                bits = stream.getsampwidth() * 8
                return {
                    "codec": f"pcm_s{bits}le",
                    "sample_rate_hz": rate,
                    "bit_depth": bits,
                    "channel_count": stream.getnchannels(),
                    "duration_seconds": frames / rate if rate else None,
                }
        except (wave.Error, EOFError):
            pass
    command = [
        "ffprobe",
        "-v",
        "error",
        "-select_streams",
        "a:0",
        "-show_entries",
        "stream=codec_name,sample_rate,channels,bits_per_sample,bits_per_raw_sample,duration:format=duration",
        "-of",
        "json",
        str(path),
    ]
    result = subprocess.run(command, check=True, capture_output=True, text=True)
    data = json.loads(result.stdout)
    stream = data.get("streams", [{}])[0]
    duration = stream.get("duration") or data.get("format", {}).get("duration")
    bit_depth = stream.get("bits_per_raw_sample") or stream.get("bits_per_sample")
    return {
        "codec": stream.get("codec_name", ""),
        "sample_rate_hz": int(stream["sample_rate"]) if stream.get("sample_rate") else None,
        "bit_depth": int(bit_depth) if bit_depth not in (None, "", "0") else None,
        "channel_count": int(stream["channels"]) if stream.get("channels") else None,
        "duration_seconds": float(duration) if duration not in (None, "N/A") else None,
    }


def hash_stream(stream, output=None):
    digest = hashlib.sha256()
    while True:
        chunk = stream.read(1024 * 1024)
        if not chunk:
            break
        digest.update(chunk)
        if output:
            output.write(chunk)
    return digest.hexdigest()


def inspect_files(pack, cache_path):
    try:
        cache = json.loads(cache_path.read_text(encoding="utf-8"))
    except (FileNotFoundError, json.JSONDecodeError):
        cache = {}
    if cache.get("pack") != pack.fingerprint():
        cache = {"pack": pack.fingerprint(), "files": {}}
    cached_files = cache.setdefault("files", {})
    results = {}
    file_names = sorted(pack.entries)
    audio_count = sum(Path(name).suffix.lower() in AUDIO_EXTENSIONS for name in file_names)
    print(f"inspecting {len(file_names)} files ({audio_count} audio)", file=sys.stderr)
    with tempfile.TemporaryDirectory(prefix="beamng_audio_inventory_") as temp_dir:
        temp_root = Path(temp_dir)
        for index, rel in enumerate(file_names, 1):
            identity = pack.identity(rel)
            cached = cached_files.get(rel)
            if cached and cached.get("identity") == identity and cached.get("sha256"):
                results[rel] = cached
                continue
            suffix = Path(rel).suffix.lower()
            record = {"identity": identity, "audio": None}
            if suffix in AUDIO_EXTENSIONS:
                target = temp_root / (hashlib.sha1(rel.encode("utf-8")).hexdigest() + suffix)
                with pack.open(rel) as source, target.open("wb") as output:
                    record["sha256"] = hash_stream(source, output)
                try:
                    record["audio"] = probe_audio(target)
                except (subprocess.CalledProcessError, json.JSONDecodeError, OSError, ValueError) as error:
                    record["audio"] = {"probe_error": str(error)}
                target.unlink(missing_ok=True)
            else:
                with pack.open(rel) as source:
                    record["sha256"] = hash_stream(source)
            cached_files[rel] = record
            results[rel] = record
            if index % 100 == 0:
                cache_path.write_text(json.dumps(cache, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
                print(f"inspected {index}/{len(file_names)}", file=sys.stderr)
    cache_path.write_text(json.dumps(cache, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return results


def build_engine_sets(pack, profiles, jbeam_by_sample, direct_audio_refs):
    roots = sorted({engine_folder(rel) for rel in pack.entries if engine_folder(rel)})
    profiles_by_root = defaultdict(set)
    roots_by_profile = defaultdict(set)
    for sample_name, profile in profiles.items():
        for bank in profile["banks"]:
            for node in bank["nodes"]:
                root = engine_folder(node["path"])
                if root:
                    profiles_by_root[root].add(sample_name)
                    roots_by_profile[sample_name].add(root)
    sets = []
    for root in roots:
        set_id = slug(root)
        set_profiles = []
        jbeam_paths = set()
        starts = []
        stops = []
        for sample_name in sorted(profiles_by_root[root]):
            profile = profiles[sample_name]
            record = {
                "sample_name": sample_name,
                "layer": profile["layer"],
                "configuration": profile["configuration"],
                "event_name": profile["event_name"],
                "banks": profile["banks"],
                "jbeam_variants": jbeam_by_sample.get(sample_name, []),
            }
            for variant in record["jbeam_variants"]:
                jbeam_paths.add(variant["jbeam"])
                for key, state, layer in (
                    ("starterSample", "start", "engine"),
                    ("starterSampleExhaust", "start", "exhaust"),
                    ("shutOffSampleEngine", "stop", "engine"),
                    ("shutOffSampleExhaust", "stop", "exhaust"),
                ):
                    for value in variant["engine_parameters"].get(key, []):
                        if value.lower().startswith("event:"):
                            entry = {"reference": value, "layer": layer, "configuration": variant["jbeam"], "external_event": True}
                        else:
                            entry = {"path": normalized_path(value), "layer": layer, "configuration": variant["jbeam"], "external_event": False}
                        (starts if state == "start" else stops).append(entry)
            set_profiles.append(record)
        prefix = f"art/sound/engine/{root}/"
        files = sorted(rel for rel in pack.entries if rel.startswith(prefix))
        mapped = {
            node["path"]
            for profile in set_profiles
            for bank in profile["banks"]
            for node in bank["nodes"]
        }
        auxiliary = []
        auxiliary_events = []
        for rel in files:
            if rel in mapped or Path(rel).suffix.lower() not in AUDIO_EXTENSIONS:
                continue
            layer, state, evidence = infer_unmapped_audio(rel)
            if layer not in ("", "engine", "exhaust") or state in ("limiter", "shift", "backfire"):
                auxiliary.append({"path": rel, "layer": layer or "auxiliary", "state": state, "evidence": evidence})
        for profile in set_profiles:
            for variant in profile["jbeam_variants"]:
                auxiliary_events.extend(variant.get("auxiliary_events", []))
        sets.append(
            {
                "id": set_id,
                "source_vehicle_or_engine_name": root,
                "audio_root": prefix.rstrip("/"),
                "file_count": len(files),
                "blend_profiles": set_profiles,
                "referencing_jbeam_files": sorted(jbeam_paths),
                "startup_assets": unique(json.dumps(x, sort_keys=True) for x in starts),
                "shutdown_assets": unique(json.dumps(x, sort_keys=True) for x in stops),
                "auxiliary_assets": auxiliary,
                "auxiliary_event_references": unique(json.dumps(x, sort_keys=True) for x in auxiliary_events),
            }
        )
    for item in sets:
        item["startup_assets"] = [json.loads(value) for value in item["startup_assets"]]
        item["shutdown_assets"] = [json.loads(value) for value in item["shutdown_assets"]]
        item["auxiliary_event_references"] = [json.loads(value) for value in item["auxiliary_event_references"]]
    return sets, roots_by_profile


def manifest_rows(pack, inspected, sample_refs, direct_audio_refs, roots_by_profile):
    rows = []
    for rel in sorted(pack.entries):
        info = inspected[rel]
        audio = info.get("audio") or {}
        root = engine_folder(rel)
        set_id = slug(root) if root else ""
        mappings = list(sample_refs.get(rel, []))
        direct = direct_audio_refs.get(rel, [])
        if mappings:
            for mapping in mappings:
                mapped_roots = roots_by_profile.get(mapping["sample_name"], set())
                row_set = set_id or ";".join(sorted(slug(value) for value in mapped_roots))
                rows.append(
                    manifest_row(
                        pack,
                        rel,
                        info,
                        audio,
                        row_set,
                        root or ";".join(sorted(mapped_roots)),
                        mapping["layer"],
                        mapping["state"],
                        mapping["rpm"],
                        mapping["configuration"],
                        f"authoritative sfxBlend2D bank {mapping['bank_index']}",
                        "authoritative",
                    )
                )
        elif direct:
            grouped = defaultdict(list)
            for mapping in direct:
                grouped[(mapping["layer"], mapping["state"])].append(mapping["configuration"])
            for (layer, state), configs in grouped.items():
                rows.append(
                    manifest_row(
                        pack,
                        rel,
                        info,
                        audio,
                        set_id,
                        root,
                        layer,
                        state,
                        "",
                        ";".join(sorted(set(configs))),
                        "direct JBeam sample reference",
                        "authoritative",
                    )
                )
        else:
            layer, state, evidence = infer_unmapped_audio(rel) if Path(rel).suffix.lower() in AUDIO_EXTENSIONS else ("", "", [])
            note = ""
            confidence = "unclassified"
            if evidence:
                note = "classification inferred from filename tokens: " + ", ".join(evidence)
                confidence = "inferred-filename"
            if re.search(r"\b\d{3,5}\b", posixpath.basename(rel)) and not mappings:
                note = (note + "; " if note else "") + "numeric filename token not treated as RPM without a configuration mapping"
            rows.append(
                manifest_row(
                    pack,
                    rel,
                    info,
                    audio,
                    set_id,
                    root,
                    layer,
                    state,
                    "",
                    "",
                    note,
                    confidence,
                )
            )
    return rows


def manifest_row(pack, rel, info, audio, set_id, source_name, layer, state, rpm, config, notes, confidence):
    if audio.get("probe_error"):
        notes = (notes + "; " if notes else "") + "ffprobe/audio probe failed: " + audio["probe_error"]
    duration = audio.get("duration_seconds", "")
    if isinstance(duration, float):
        duration = f"{duration:.6f}"
    return {
        "engine_set_identifier": set_id,
        "source_vehicle_or_engine_name": source_name,
        "layer": layer,
        "state": state,
        "reference_rpm": rpm,
        "relative_source_path": rel,
        "absolute_source_path": pack.absolute_member_path(rel),
        "codec": audio.get("codec", ""),
        "sample_rate_hz": audio.get("sample_rate_hz", ""),
        "bit_depth": audio.get("bit_depth", ""),
        "channel_count": audio.get("channel_count", ""),
        "duration_seconds": duration,
        "file_size_bytes": pack.entries[rel]["size"],
        "sha256": info["sha256"],
        "referencing_configuration_file": config,
        "notes": notes,
        "confidence": confidence,
    }


def profile_rows(profiles, jbeam_by_sample, roots_by_profile):
    rows = []
    for sample_name in sorted(profiles):
        profile = profiles[sample_name]
        variants = jbeam_by_sample.get(sample_name, [])
        for bank in profile["banks"]:
            rpms = [node["rpm"] for node in bank["nodes"]]
            paths = [node["path"] for node in bank["nodes"]]
            values = lambda key: unique(
                value
                for variant in variants
                for value in variant["parameters"].get(key, [])
            )
            notes = []
            if profile["repaired_trailing_comma"]:
                notes.append("source JSON had a trailing comma immediately before a closing bracket; parsed with narrow repair")
            if bank["duplicate_rpms"]:
                notes.append("duplicate RPM nodes in source mapping")
            if bank["ordering_violations"]:
                notes.append("source RPM nodes are not strictly increasing")
            rows.append(
                {
                    "engine_set_identifiers": ";".join(sorted(slug(root) for root in roots_by_profile.get(sample_name, set()))),
                    "sample_name": sample_name,
                    "layer": profile["layer"],
                    "state": bank["state"],
                    "bank_index": bank["bank_index"],
                    "node_count": len(bank["nodes"]),
                    "minimum_rpm": min(rpms) if rpms else "",
                    "maximum_rpm": max(rpms) if rpms else "",
                    "strictly_increasing": bank["strictly_increasing"],
                    "duplicate_rpms": json.dumps(bank["duplicate_rpms"], separators=(",", ":")),
                    "ordering_violations": json.dumps(bank["ordering_violations"], separators=(",", ":")),
                    "rpm_nodes": json.dumps(rpms, separators=(",", ":")),
                    "sample_paths": json.dumps(paths, ensure_ascii=False, separators=(",", ":")),
                    "referencing_jbeam_files": ";".join(sorted({variant["jbeam"] for variant in variants})),
                    "main_gain_values": ";".join(values("mainGain")),
                    "on_load_gain_values": ";".join(values("onLoadGain")),
                    "off_load_gain_values": ";".join(values("offLoadGain")),
                    "minimum_load_mix_values": ";".join(values("minLoadMix")),
                    "maximum_load_mix_values": ";".join(values("maxLoadMix")),
                    "notes": "; ".join(notes),
                }
            )
    return rows


def write_csv(path, fields, rows):
    with path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields, extrasaction="ignore")
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description="Inventory a BeamNG audio pack without modifying it")
    parser.add_argument("--pack", required=True, help="ZIP archive or extracted pack directory")
    parser.add_argument("--output-dir", default=str(Path(__file__).resolve().parent))
    parser.add_argument("--no-probe", action="store_true", help="parse mappings without hashing or probing source files")
    args = parser.parse_args()
    output = Path(args.output_dir).expanduser().resolve()
    output.mkdir(parents=True, exist_ok=True)
    pack = PackSource(args.pack)
    try:
        profiles, sample_refs, repairs = parse_blends(pack)
        jbeam_files, jbeam_by_sample, direct_audio_refs = parse_jbeams(pack)
        engine_sets, roots_by_profile = build_engine_sets(pack, profiles, jbeam_by_sample, direct_audio_refs)
        mapping_issues = []
        for profile in profiles.values():
            for bank in profile["banks"]:
                if bank["strictly_increasing"]:
                    continue
                mapping_issues.append(
                    {
                        "configuration": profile["configuration"],
                        "sample_name": profile["sample_name"],
                        "state": bank["state"],
                        "duplicate_rpms": bank["duplicate_rpms"],
                        "ordering_violations": bank["ordering_violations"],
                    }
                )
        missing_samples = sorted(path for path in sample_refs if path not in pack.entries)
        missing_direct = sorted(path for path in direct_audio_refs if path not in pack.entries)
        if missing_samples or missing_direct:
            for path in missing_samples:
                print(f"missing mapped sample: {path}", file=sys.stderr)
            for path in missing_direct:
                print(f"missing direct JBeam sample: {path}", file=sys.stderr)
        if args.no_probe:
            inspected = {
                rel: {"sha256": "", "audio": None, "identity": pack.identity(rel)}
                for rel in pack.entries
            }
        else:
            inspected = inspect_files(pack, output / "hash_cache.json")
        rows = manifest_rows(pack, inspected, sample_refs, direct_audio_refs, roots_by_profile)
        summary = {
            "source": str(pack.path),
            "container": pack.kind,
            "file_count": len(pack.entries),
            "uncompressed_bytes": sum(entry["size"] for entry in pack.entries.values()),
            "compressed_bytes": sum(entry["compressed_size"] for entry in pack.entries.values()),
            "extension_counts": dict(sorted(Counter(Path(rel).suffix.lower() or "(none)" for rel in pack.entries).items())),
            "engine_set_count": len(engine_sets),
            "blend_profile_count": len(profiles),
            "jbeam_file_count": len(jbeam_files),
            "trailing_comma_repaired_profiles": repairs,
            "missing_mapped_samples": missing_samples,
            "missing_direct_jbeam_samples": missing_direct,
            "mapping_issues": mapping_issues,
            "readme_or_license_files": sorted(
                rel for rel in pack.entries
                if re.search(r"(?:^|/)(?:readme|license|licence|copying)(?:[._ -]|$)", posixpath.basename(rel), re.IGNORECASE)
            ),
        }
        write_csv(output / "pack_manifest.csv", MANIFEST_FIELDS, rows)
        (output / "pack_manifest.json").write_text(
            json.dumps({"schema_version": 1, "summary": summary, "records": rows}, indent=2, ensure_ascii=False) + "\n",
            encoding="utf-8",
        )
        (output / "engine_sets.json").write_text(
            json.dumps({"schema_version": 1, "summary": summary, "engine_sets": engine_sets}, indent=2, ensure_ascii=False) + "\n",
            encoding="utf-8",
        )
        write_csv(output / "profile_summary.csv", PROFILE_FIELDS, profile_rows(profiles, jbeam_by_sample, roots_by_profile))
        print(json.dumps(summary, indent=2, ensure_ascii=False))
        return 1 if missing_samples or missing_direct else 0
    finally:
        pack.close()


if __name__ == "__main__":
    raise SystemExit(main())
