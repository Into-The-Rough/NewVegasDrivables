#!/usr/bin/env python3

import argparse
import csv
import hashlib
import json
import math
import subprocess
import tempfile
import zipfile
from collections import defaultdict
from pathlib import Path

import numpy as np
from scipy.signal import find_peaks


FIELDS = [
    "engine_set_identifiers",
    "profile_names",
    "layers",
    "states",
    "reference_rpms",
    "relative_source_path",
    "sha256",
    "duplicate_source_paths",
    "codec",
    "sample_rate_hz",
    "bit_depth",
    "channel_count",
    "duration_seconds",
    "peak_dbfs",
    "approx_rms_dbfs",
    "clipped_sample_fraction",
    "leading_silence_seconds",
    "trailing_silence_seconds",
    "boundary_amplitude_delta",
    "boundary_window_rms_delta",
    "boundary_spectral_distance",
    "spectral_flatness",
    "low_band_energy_fraction",
    "high_band_energy_fraction",
    "estimated_cadence_hz",
    "cadence_cv",
    "cadence_drift_fraction",
    "steady_rpm_assessment",
    "environmental_audio_assessment",
    "positional_use_assessment",
    "notes",
]


class Source:
    def __init__(self, path):
        self.path = Path(path).expanduser().resolve()
        self.archive = zipfile.ZipFile(self.path) if zipfile.is_zipfile(self.path) else None
        if not self.archive and not self.path.is_dir():
            raise ValueError(f"pack is neither a directory nor a ZIP: {self.path}")

    def close(self):
        if self.archive:
            self.archive.close()

    def copy_to(self, relative_path, destination):
        if self.archive:
            with self.archive.open(relative_path) as source, destination.open("wb") as output:
                while True:
                    block = source.read(1024 * 1024)
                    if not block:
                        break
                    output.write(block)
            return
        source = self.path / relative_path
        with source.open("rb") as input_stream, destination.open("wb") as output:
            while True:
                block = input_stream.read(1024 * 1024)
                if not block:
                    break
                output.write(block)


def db(value):
    return 20.0 * math.log10(max(float(value), 1e-12))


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


def edge_silence(samples, sample_rate, threshold=10 ** (-50 / 20)):
    active = np.flatnonzero(np.abs(samples) >= threshold)
    if not len(active):
        duration = len(samples) / sample_rate
        return duration, duration
    return active[0] / sample_rate, (len(samples) - 1 - active[-1]) / sample_rate


def spectrum(window, sample_rate):
    if len(window) < 64:
        return np.array([]), np.array([])
    window = window - np.mean(window)
    weighted = window * np.hanning(len(window))
    power = np.abs(np.fft.rfft(weighted)) ** 2
    frequencies = np.fft.rfftfreq(len(weighted), 1.0 / sample_rate)
    return frequencies, power


def spectral_metrics(samples, sample_rate):
    size = min(len(samples), sample_rate * 4)
    if size < 64:
        return 0.0, 0.0, 0.0
    start = max(0, (len(samples) - size) // 2)
    frequencies, power = spectrum(samples[start : start + size], sample_rate)
    power = power[1:]
    frequencies = frequencies[1:]
    total = float(np.sum(power)) + 1e-20
    flatness = float(np.exp(np.mean(np.log(power + 1e-20))) / (np.mean(power) + 1e-20))
    low = float(np.sum(power[frequencies < 100])) / total
    high = float(np.sum(power[frequencies > 5000])) / total
    return flatness, low, high


def seam_metrics(samples, sample_rate):
    if len(samples) < 2:
        return 0.0, 0.0, 0.0
    amplitude = abs(float(samples[0] - samples[-1]))
    size = min(len(samples) // 2, max(128, int(sample_rate * 0.1)))
    first = samples[:size]
    last = samples[-size:]
    rms_delta = math.sqrt(float(np.mean((first - last) ** 2)))
    _, first_power = spectrum(first, sample_rate)
    _, last_power = spectrum(last, sample_rate)
    if not len(first_power) or not len(last_power):
        return amplitude, rms_delta, 0.0
    first_log = np.log1p(first_power)
    last_log = np.log1p(last_power)
    denom = float(np.linalg.norm(first_log) * np.linalg.norm(last_log))
    spectral_distance = 1.0 - float(np.dot(first_log, last_log)) / denom if denom else 0.0
    return amplitude, rms_delta, spectral_distance


def autocorrelation_cadence(window, sample_rate, expected_hz=None):
    window = window - np.mean(window)
    if float(np.sqrt(np.mean(window * window))) < 1e-5:
        return None
    weighted = window * np.hanning(len(window))
    padded = 1 << (2 * len(weighted) - 1).bit_length()
    transform = np.fft.rfft(weighted, padded)
    correlation = np.fft.irfft(transform * np.conj(transform), padded)[: len(weighted)]
    correlation /= max(float(correlation[0]), 1e-20)
    if expected_hz:
        minimum_hz = max(12.0, expected_hz * 0.55)
        maximum_hz = min(700.0, expected_hz * 1.8)
    else:
        minimum_hz, maximum_hz = 12.0, 700.0
    minimum_lag = max(1, int(sample_rate / maximum_hz))
    maximum_lag = min(len(correlation) - 1, int(sample_rate / minimum_hz))
    if maximum_lag <= minimum_lag:
        return None
    region = correlation[minimum_lag : maximum_lag + 1]
    peaks, properties = find_peaks(region, prominence=0.015)
    if not len(peaks):
        lag = minimum_lag + int(np.argmax(region))
        strength = correlation[lag]
    else:
        lags = minimum_lag + peaks
        strengths = correlation[lags]
        if expected_hz:
            frequencies = sample_rate / lags
            score = strengths / (1.0 + np.abs(np.log2(frequencies / expected_hz)))
            choice = int(np.argmax(score))
        else:
            choice = int(np.argmax(strengths))
        lag = int(lags[choice])
        strength = float(strengths[choice])
    return sample_rate / lag if strength >= 0.03 else None


def cadence_metrics(samples, sample_rate, expected_hz=None):
    window_size = min(sample_rate, len(samples) // 4)
    if window_size < sample_rate // 4:
        return None, None, None
    starts = np.linspace(0, len(samples) - window_size, num=min(9, max(4, len(samples) // window_size)), dtype=int)
    values = []
    for start in starts:
        value = autocorrelation_cadence(samples[start : start + window_size], sample_rate, expected_hz)
        if value:
            values.append(value)
    if len(values) < 3:
        return (float(np.median(values)) if values else None), None, None
    median = float(np.median(values))
    cv = float(np.std(values) / median) if median else None
    drift = float(abs(values[-1] - values[0]) / median) if median else None
    return median, cv, drift


def expected_cylinder_counts(engine_sets):
    result = defaultdict(set)
    for engine_set in engine_sets:
        for profile in engine_set["blend_profiles"]:
            for variant in profile.get("jbeam_variants", []):
                values = variant.get("parameters", {}).get("fundamentalFrequencyCylinderCount", [])
                for value in values:
                    try:
                        result[profile["sample_name"]].add(float(value))
                    except ValueError:
                        pass
    return result


def expected_cadence(groups, cylinder_counts):
    values = []
    for profile in groups["profile_names"]:
        counts = cylinder_counts.get(profile, set())
        for rpm in groups["rpms"]:
            for count in counts:
                values.append(float(rpm) * count / 120.0)
    return float(np.median(values)) if values else None


def fmt(value, digits=6):
    if value is None or not math.isfinite(value):
        return ""
    return f"{value:.{digits}f}"


def assess_cadence(cv, drift):
    if cv is None:
        return "indeterminate"
    if cv > 0.08 or (drift is not None and drift > 0.12):
        return "probable sweep or unstable cadence"
    if cv > 0.04 or (drift is not None and drift > 0.07):
        return "minor cadence movement"
    return "steady by cadence heuristic"


def assess_environment(flatness, low, high):
    if flatness > 0.18 and high > 0.025:
        return "possible baked broadband wind/road noise; spectral inference"
    if low > 0.65:
        return "strong low-frequency bed; engine/exhaust or environmental source cannot be separated automatically"
    return "no strong broadband-noise signature; spectral inference only"


def build_groups(records, selected):
    groups = {}
    for record in records:
        identifiers = set(record["engine_set_identifier"].split(";"))
        matched = identifiers & selected
        if not matched or not record["codec"]:
            continue
        path = record["relative_source_path"]
        group = groups.setdefault(
            path,
            {
                "sets": set(),
                "profile_names": set(),
                "layers": set(),
                "states": set(),
                "rpms": set(),
                "record": record,
            },
        )
        group["sets"].update(matched)
        config = Path(record["referencing_configuration_file"]).name
        if config.lower().endswith(".sfxblend2d.json"):
            group["profile_names"].add(config[: -len(".sfxBlend2D.json")])
        if record["layer"]:
            group["layers"].add(record["layer"])
        if record["state"]:
            group["states"].add(record["state"])
        if record["reference_rpm"] != "":
            group["rpms"].add(float(record["reference_rpm"]))
    return groups


def analyze(pack_path, manifest_path, engine_sets_path, selected, output_path):
    manifest = json.loads(Path(manifest_path).read_text(encoding="utf-8"))
    engine_data = json.loads(Path(engine_sets_path).read_text(encoding="utf-8"))
    known = {item["id"] for item in engine_data["engine_sets"]}
    missing = selected - known
    if missing:
        raise ValueError("unknown engine set identifiers: " + ", ".join(sorted(missing)))
    groups = build_groups(manifest["records"], selected)
    hashes = defaultdict(list)
    for path, group in groups.items():
        hashes[group["record"]["sha256"]].append(path)
    cylinders = expected_cylinder_counts(engine_data["engine_sets"])
    source = Source(pack_path)
    rows = []
    try:
        with tempfile.TemporaryDirectory(prefix="beamng_quality_") as temp_dir:
            temp_root = Path(temp_dir)
            for index, (relative_path, group) in enumerate(sorted(groups.items()), 1):
                record = group["record"]
                suffix = Path(relative_path).suffix
                target = temp_root / (hashlib.sha1(relative_path.encode()).hexdigest() + suffix)
                source.copy_to(relative_path, target)
                sample_rate = min(int(record["sample_rate_hz"] or 22050), 22050)
                samples = decode_mono(target, sample_rate)
                target.unlink(missing_ok=True)
                peak = float(np.max(np.abs(samples))) if len(samples) else 0.0
                rms = math.sqrt(float(np.mean(samples * samples))) if len(samples) else 0.0
                clipped = float(np.mean(np.abs(samples) >= 0.999)) if len(samples) else 0.0
                leading, trailing = edge_silence(samples, sample_rate)
                amplitude, seam_rms, seam_spectral = seam_metrics(samples, sample_rate)
                flatness, low, high = spectral_metrics(samples, sample_rate)
                expected = expected_cadence(group, cylinders)
                cadence, cadence_cv, cadence_drift = cadence_metrics(samples, sample_rate, expected)
                notes = []
                fully_silent = peak < 10 ** (-50 / 20)
                if clipped > 0.0001:
                    notes.append("obvious clipping threshold exceeded")
                if fully_silent:
                    notes.append("fully silent placeholder")
                elif leading > 0.05 or trailing > 0.05:
                    notes.append("material edge silence")
                if seam_rms > 0.1 or seam_spectral > 0.2:
                    notes.append("large raw loop-boundary discontinuity")
                duplicates = sorted(path for path in hashes[record["sha256"]] if path != relative_path)
                if duplicates:
                    notes.append("byte-identical selected source exists")
                row = {
                    "engine_set_identifiers": ";".join(sorted(group["sets"])),
                    "profile_names": ";".join(sorted(group["profile_names"])),
                    "layers": ";".join(sorted(group["layers"])),
                    "states": ";".join(sorted(group["states"])),
                    "reference_rpms": ";".join(fmt(value, 3).rstrip("0").rstrip(".") for value in sorted(group["rpms"])),
                    "relative_source_path": relative_path,
                    "sha256": record["sha256"],
                    "duplicate_source_paths": ";".join(duplicates),
                    "codec": record["codec"],
                    "sample_rate_hz": record["sample_rate_hz"],
                    "bit_depth": record["bit_depth"],
                    "channel_count": record["channel_count"],
                    "duration_seconds": record["duration_seconds"],
                    "peak_dbfs": fmt(db(peak), 3),
                    "approx_rms_dbfs": fmt(db(rms), 3),
                    "clipped_sample_fraction": fmt(clipped, 8),
                    "leading_silence_seconds": fmt(leading),
                    "trailing_silence_seconds": fmt(trailing),
                    "boundary_amplitude_delta": fmt(amplitude),
                    "boundary_window_rms_delta": fmt(seam_rms),
                    "boundary_spectral_distance": fmt(seam_spectral),
                    "spectral_flatness": fmt(flatness),
                    "low_band_energy_fraction": fmt(low),
                    "high_band_energy_fraction": fmt(high),
                    "estimated_cadence_hz": fmt(cadence, 3),
                    "cadence_cv": fmt(cadence_cv),
                    "cadence_drift_fraction": fmt(cadence_drift),
                    "steady_rpm_assessment": assess_cadence(cadence_cv, cadence_drift),
                    "environmental_audio_assessment": assess_environment(flatness, low, high),
                    "positional_use_assessment": "requires explicit mono derivative" if int(record["channel_count"] or 0) > 1 else "mono source",
                    "notes": "; ".join(notes),
                }
                rows.append(row)
                if index % 25 == 0:
                    print(f"analyzed {index}/{len(groups)}", flush=True)
    finally:
        source.close()
    output_path = Path(output_path)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    with output_path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=FIELDS)
        writer.writeheader()
        writer.writerows(rows)
    return rows


def main():
    parser = argparse.ArgumentParser(description="Analyze shortlisted BeamNG donor samples without modifying them")
    parser.add_argument("--pack", required=True)
    parser.add_argument("--manifest", default=str(Path(__file__).resolve().parent / "pack_manifest.json"))
    parser.add_argument("--engine-sets", default=str(Path(__file__).resolve().parent / "engine_sets.json"))
    parser.add_argument("--engine-set", action="append", required=True)
    parser.add_argument("--output", default=str(Path(__file__).resolve().parent / "quality_report.csv"))
    args = parser.parse_args()
    selected = {value for item in args.engine_set for value in item.split(",") if value}
    rows = analyze(args.pack, args.manifest, args.engine_sets, selected, args.output)
    print(json.dumps({"engine_sets": sorted(selected), "analyzed_files": len(rows), "output": str(Path(args.output).resolve())}, indent=2))


if __name__ == "__main__":
    main()
