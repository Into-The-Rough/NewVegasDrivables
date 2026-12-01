#!/usr/bin/env python3

import argparse
import csv
import hashlib
import json
import math
import os
import re
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np


REPORT_FIELDS = [
    "source_sha256",
    "role",
    "source_path",
    "output_path",
    "output_sha256",
    "sample_rate_hz",
    "channel_count",
    "bit_depth",
    "input_frames",
    "output_frames",
    "duration_seconds",
    "headroom_db",
    "crossfade_seconds",
    "crossfade_frames",
    "silent_placeholder",
    "peak_before_dbfs",
    "peak_after_dbfs",
    "clipped_input_fraction",
    "clipped_output_fraction",
    "boundary_amplitude_before",
    "boundary_amplitude_after",
    "notes",
]


def sha256_file(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while True:
            block = stream.read(1024 * 1024)
            if not block:
                break
            digest.update(block)
    return digest.hexdigest()


def decode_mono(path, sample_rate):
    result = subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-i",
            str(path),
            "-map",
            "0:a:0",
            "-ac",
            "1",
            "-ar",
            str(sample_rate),
            "-f",
            "f32le",
            "-",
        ],
        check=True,
        capture_output=True,
    )
    return np.frombuffer(result.stdout, dtype="<f4").astype(np.float64)


def loop_crossfade(samples, frame_count):
    if frame_count <= 0 or len(samples) <= frame_count * 2:
        return samples.copy(), 0
    if float(np.max(np.abs(samples))) < 1e-7:
        return samples.copy(), 0
    head = samples[:frame_count]
    tail = samples[-frame_count:]
    position = np.linspace(0.0, 1.0, frame_count, endpoint=True)
    fade = 0.5 - 0.5 * np.cos(np.pi * position)
    blend = tail * (1.0 - fade) + head * fade
    return np.concatenate((samples[frame_count:-frame_count], blend)), frame_count


def db(value):
    return 20.0 * math.log10(max(float(value), 1e-12))


def write_pcm16(path, samples, sample_rate):
    clipped = np.clip(samples, -1.0, 1.0)
    pcm = np.rint(clipped * 32767.0).astype("<i2")
    temporary = path.with_name(path.name + ".tmp")
    try:
        with wave.open(str(temporary), "wb") as output:
            output.setnchannels(1)
            output.setsampwidth(2)
            output.setframerate(sample_rate)
            output.writeframes(pcm.tobytes())
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


def source_roles(provenance):
    tasks = []
    for record in provenance["outputs"]:
        uses = record.get("uses", [])
        roles = set()
        if any("rpm" in use for use in uses):
            roles.add("loop")
        if any(use.get("state") in ("start", "shutdown", "limiter", "upshift", "downshift", "reversal", "turboRelease", "backfire") for use in uses):
            roles.add("oneshot")
        if not roles:
            raise ValueError(f"cannot determine conversion role for {record['output']}")
        for role in sorted(roles):
            tasks.append((record, role))
    return tasks


def profile_role(key):
    if key == "sSample.idle" or key.startswith(("engine.", "exhaust.", "transmission.", "chain.")):
        return "loop"
    return "oneshot"


def render_profile(source_text, available):
    pattern = re.compile(r"samples/([0-9a-f]{64})\.[A-Za-z0-9]+")
    lines = []
    for line in source_text.splitlines():
        stripped = line.strip()
        key = stripped.split("=", 1)[0] if "=" in stripped else ""
        role = profile_role(key)

        def replace(match):
            source_hash = match.group(1)
            if (source_hash, role) not in available:
                raise ValueError(f"profile requests unavailable {role} derivative for {source_hash}")
            return f"runtime/{source_hash}.{role}.wav"

        lines.append(pattern.sub(replace, line))
    text = "\n".join(lines) + "\n"
    text = text.replace("sFormatStatus=working-masters-not-runtime-ready", "sFormatStatus=fnv-converted-not-deployed")
    text = text.replace("bRequiresMonoDerivative=1", "bRequiresMonoDerivative=0")
    return text


def convert_task(root, record, role, sample_rate, headroom_db, crossfade_seconds):
    source = root / record["output"]
    if not source.is_file():
        raise FileNotFoundError(f"working master is missing: {source}")
    source_hash = record["sha256"]
    if sha256_file(source) != source_hash:
        raise ValueError(f"working master hash does not match provenance: {source}")
    output = root / "runtime" / f"{source_hash}.{role}.wav"
    if output.exists():
        raise FileExistsError(f"refusing to overwrite existing derivative without a matching completed manifest: {output}")
    samples = decode_mono(source, sample_rate)
    if not len(samples):
        raise ValueError(f"decoded audio is empty: {source}")
    before_peak = float(np.max(np.abs(samples)))
    before_boundary = abs(float(samples[0] - samples[-1])) if len(samples) > 1 else 0.0
    input_clipped = float(np.mean(np.abs(samples) >= 0.999))
    requested_frames = int(round(sample_rate * crossfade_seconds)) if role == "loop" else 0
    requested_frames = min(requested_frames, len(samples) // 10)
    processed, used_frames = loop_crossfade(samples, requested_frames)
    processed *= 10.0 ** (-headroom_db / 20.0)
    after_peak = float(np.max(np.abs(processed)))
    after_boundary = abs(float(processed[0] - processed[-1])) if len(processed) > 1 else 0.0
    output_clipped = float(np.mean(np.abs(processed) >= 0.999))
    write_pcm16(output, processed, sample_rate)
    silent = before_peak < 1e-7
    notes = []
    if silent:
        notes.append("fully silent mapped placeholder; duration preserved")
    if role == "loop" and not silent and used_frames == 0:
        notes.append("loop too short for requested circular crossfade")
    return {
        "source_sha256": source_hash,
        "role": role,
        "source_path": record["output"],
        "output_path": output.relative_to(root).as_posix(),
        "output_sha256": sha256_file(output),
        "sample_rate_hz": sample_rate,
        "channel_count": 1,
        "bit_depth": 16,
        "input_frames": len(samples),
        "output_frames": len(processed),
        "duration_seconds": f"{len(processed) / sample_rate:.6f}",
        "headroom_db": headroom_db,
        "crossfade_seconds": f"{used_frames / sample_rate:.6f}",
        "crossfade_frames": used_frames,
        "silent_placeholder": silent,
        "peak_before_dbfs": f"{db(before_peak):.3f}",
        "peak_after_dbfs": f"{db(after_peak):.3f}",
        "clipped_input_fraction": f"{input_clipped:.8f}",
        "clipped_output_fraction": f"{output_clipped:.8f}",
        "boundary_amplitude_before": f"{before_boundary:.8f}",
        "boundary_amplitude_after": f"{after_boundary:.8f}",
        "notes": "; ".join(notes),
    }


def main():
    parser = argparse.ArgumentParser(description="Create explicit Fallout-ready mono PCM derivatives from an imported working set")
    parser.add_argument("--working-set", required=True)
    parser.add_argument("--sample-rate", type=int, default=44100)
    parser.add_argument("--headroom-db", type=float, default=6.0)
    parser.add_argument("--loop-crossfade-ms", type=float, default=50.0)
    args = parser.parse_args()
    root = Path(args.working_set).expanduser().resolve()
    provenance_path = root / "provenance_manifest.json"
    profile_path = root / "NewVegasDrivablesAudio.ini"
    if not provenance_path.is_file() or not profile_path.is_file():
        print("error: working set is missing importer provenance or profile data", file=sys.stderr)
        return 2
    if args.sample_rate <= 0 or args.headroom_db < 0 or args.loop_crossfade_ms < 0:
        print("error: invalid conversion settings", file=sys.stderr)
        return 2
    runtime = root / "runtime"
    report_path = root / "conversion_report.csv"
    manifest_path = root / "conversion_manifest.json"
    converted_profile = root / "NewVegasDrivablesAudio.fnv.ini"
    for path in (report_path, manifest_path, converted_profile):
        if path.exists():
            print(f"error: refusing to overwrite completed conversion output: {path}", file=sys.stderr)
            return 2
    runtime.mkdir(exist_ok=True)
    provenance = json.loads(provenance_path.read_text(encoding="utf-8"))
    tasks = source_roles(provenance)
    rows = []
    try:
        for index, (record, role) in enumerate(tasks, 1):
            rows.append(
                convert_task(
                    root,
                    record,
                    role,
                    args.sample_rate,
                    args.headroom_db,
                    args.loop_crossfade_ms / 1000.0,
                )
            )
            if index % 25 == 0:
                print(f"converted {index}/{len(tasks)}", flush=True)
        available = {(row["source_sha256"], row["role"]) for row in rows}
        converted_profile.write_text(render_profile(profile_path.read_text(encoding="utf-8"), available), encoding="utf-8")
        with report_path.open("w", newline="", encoding="utf-8") as stream:
            writer = csv.DictWriter(stream, fieldnames=REPORT_FIELDS)
            writer.writeheader()
            writer.writerows(rows)
        manifest = {
            "schema_version": 1,
            "source_provenance": "provenance_manifest.json",
            "source_profile": "NewVegasDrivablesAudio.ini",
            "converted_profile": "NewVegasDrivablesAudio.fnv.ini",
            "runtime_ready_asset_format": "mono PCM signed 16-bit little-endian WAV at 44100 Hz",
            "settings": {
                "sample_rate_hz": args.sample_rate,
                "headroom_db": args.headroom_db,
                "loop_crossfade_ms": args.loop_crossfade_ms,
                "downmix": "FFmpeg standard mono downmix",
                "loop_transform": "raised-cosine circular crossfade; source head is moved into the source tail and output is shortened by the crossfade length",
            },
            "outputs": rows,
        }
        manifest_path.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    except (FileNotFoundError, FileExistsError, ValueError, subprocess.CalledProcessError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    summary = {
        "working_set": str(root),
        "converted_files": len(rows),
        "loop_files": sum(row["role"] == "loop" for row in rows),
        "one_shots": sum(row["role"] == "oneshot" for row in rows),
        "silent_placeholders": sum(bool(row["silent_placeholder"]) for row in rows),
        "profile": str(converted_profile),
    }
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
