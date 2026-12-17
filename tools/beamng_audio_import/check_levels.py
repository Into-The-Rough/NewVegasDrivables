#!/usr/bin/env python3
"""Offline output-level gate for the runtime mixer.

Worst-case node/load/layer combinations are evaluated from per-file peak and RMS statistics
rather than a full render: peaks are summed coherently, which is the strict upper bound, and
RMS is summed in power, which is the realistic loudness estimate for independent recordings.
The legacy comparison uses RMS difference as the loudness-unit proxy, it is not K-weighted.
"""

import argparse
import json
import sys
import wave
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))

from profile_model import (compute_load, curve_weight, load_bank_blend, parse_profiles,
                           pitch_ratio, select_nodes)

LEGACY_DIR = Path(__file__).resolve().parents[2] / "mod" / "sound" / "fx" / "drivables"
OPERATING_POINTS = (
    ("idle", 800.0, 0.0),
    ("cruise", 2600.0, 0.35),
    ("full", 6300.0, 1.0),
)


def statistics(path, cache):
    key = str(path)
    if key in cache:
        return cache[key]
    with wave.open(str(path), "rb") as stream:
        frames = stream.readframes(stream.getnframes())
        channels = stream.getnchannels()
        width = stream.getsampwidth()
    if width != 2:
        raise ValueError(f"{path} is not 16-bit")
    samples = np.frombuffer(frames, dtype="<i2").astype(np.float32) / 32768.0
    if channels > 1:
        samples = samples.reshape(-1, channels).mean(axis=1)
    peak = float(np.max(np.abs(samples))) if samples.size else 0.0
    rms = float(np.sqrt(np.mean(np.square(samples)))) if samples.size else 0.0
    cache[key] = (peak, rms)
    return cache[key]


def db(value):
    return float(20.0 * np.log10(value)) if value > 1e-9 else -120.0


def linear(value):
    return float(10.0 ** (value / 20.0))


def node_pair(nodes, rpm):
    if rpm <= nodes[0].rpm:
        return [(nodes[0], 1.0)]
    if rpm >= nodes[-1].rpm:
        return [(nodes[-1], 1.0)]
    for index in range(1, len(nodes)):
        if rpm <= nodes[index].rpm:
            lower, upper = nodes[index - 1], nodes[index]
            blend = (rpm - lower.rpm) / (upper.rpm - lower.rpm)
            return [(lower, 1.0 - blend), (upper, blend)]
    return [(nodes[-1], 1.0)]


def drop_silent(profile, outputs):
    for bank, nodes in list(profile.banks.items()):
        kept = [node for node in nodes if not outputs.get(node.path, {}).get("silent_placeholder")]
        if len(kept) >= 2:
            profile.banks[bank] = kept


def layer_voices(profile, layer, rpm, load, curve):
    off = profile.banks.get(f"{layer}.off", [])
    on = profile.banks.get(f"{layer}.on", [])
    off_weight, on_weight = load_bank_blend(load, bool(off), bool(on), curve)
    main = profile.settings.get(f"f{layer.capitalize()}MainGainDb", 0.0)
    voices = []
    for nodes, bank_weight, bank_gain_key in (
        (off, off_weight, f"f{layer.capitalize()}OffLoadGain"),
        (on, on_weight, f"f{layer.capitalize()}OnLoadGain"),
    ):
        if not nodes or bank_weight <= 0:
            continue
        bank_gain = profile.settings.get(bank_gain_key, 1.0)
        for node, weight in node_pair(nodes, rpm):
            gain = node.gain * curve_weight(curve, weight) * bank_weight * bank_gain
            if gain > 0:
                voices.append((node.path, gain))
    return voices


def merge_duplicates(voices):
    """The runtime plays one voice per file, summing the weights of banks that share a node."""
    merged = {}
    for relative, gain in voices:
        merged[relative] = merged.get(relative, 0.0) + gain
    return list(merged.items())


def applied_linear(total_db):
    """The runtime sums the dB values once and clamps the result at unity."""
    return min(1.0, linear(total_db))


def idle_boost_gain(profile, rpm):
    boost = profile.settings.get("fIdleBoostDb", 0.0)
    start = profile.settings.get("fIdleBoostStartRPM", 0.0)
    end = profile.settings.get("fIdleBoostEndRPM", 0.0)
    if not boost > 0 or not end > start:
        return 1.0
    t = min(max((rpm - start) / (end - start), 0.0), 1.0)
    smooth = t * t * (3.0 - 2.0 * t)
    return linear(boost * (1.0 - smooth))


def mix_levels(voices, root, cache, total_db):
    trim = applied_linear(total_db)
    peak = 0.0
    power = 0.0
    for relative, gain in merge_duplicates(voices):
        target = root / deployed_path(relative) if relative.startswith("Data\\") else root / relative
        file_peak, file_rms = statistics(target, cache)
        peak += file_peak * gain * trim
        power += (file_rms * gain * trim) ** 2
    return peak, float(np.sqrt(power))


def inverse_map_rpm(profile, source_rpm):
    """Donor RPM back to physical RPM, the domain the mixer is actually driven in."""
    keys = ("fSourceIdleRPM", "fSourceRedlineRPM", "fPhysicalIdleRPM", "fPhysicalRedlineRPM")
    values = [profile.settings.get(key, 0.0) for key in keys]
    if not all(value > 0 for value in values) or values[1] <= values[0] or values[3] <= values[2]:
        return source_rpm
    source_idle, source_redline, physical_idle, physical_redline = values
    ratio = (source_rpm - source_idle) / (source_redline - source_idle)
    if profile.settings.get("fMidrangeLift", 0) and .2 < ratio < 1:
        low, high = physical_idle, physical_redline
        for _ in range(32):
            mid = (low + high) / 2
            if map_source_rpm(profile, mid) < source_rpm:
                low = mid
            else:
                high = mid
        return (low + high) / 2
    return physical_idle + ratio * (physical_redline - physical_idle)


def sweep_points(profile):
    """Every node breakpoint in physical RPM, plus the crossfade midpoints either side of it."""
    rpms = sorted({inverse_map_rpm(profile, node.rpm)
                   for bank in ("engine.off", "engine.on", "exhaust.off", "exhaust.on")
                   for node in profile.banks.get(bank, [])})
    points = set(rpms)
    for lower, upper in zip(rpms, rpms[1:]):
        points.add((lower + upper) * 0.5)
        points.add(lower + (upper - lower) * 0.25)
        points.add(lower + (upper - lower) * 0.75)
    return sorted(points)


def layer_mix(profile, rpm, load, curve, trim_db, with_exhaust):
    """Voices with each layer's own composite gain applied, which is what the runtime does."""
    voices = []
    engine_gain = applied_linear(profile.settings.get("fEngineMainGainDb", 0.0) + trim_db)
    voices += [(path, weight * engine_gain)
               for path, weight in layer_voices(profile, "engine", rpm, load, curve)]
    if with_exhaust:
        exhaust_gain = applied_linear(profile.settings.get("fExhaustMainGainDb", 0.0) + trim_db)
        voices += [(path, weight * exhaust_gain)
                   for path, weight in layer_voices(profile, "exhaust", rpm, load, curve)]
    return voices


def applied_peak(profile, root, cache, trim_db, curve, with_exhaust):
    worst = 0.0
    worst_at = (0.0, 0.0)
    for rpm in sweep_points(profile):
        for load in (0.0, 0.5, 1.0):
            peak, _ = mix_levels(layer_mix(profile, rpm, load, curve, trim_db, with_exhaust),
                                 root, cache, 0.0)
            if peak > worst:
                worst = peak
                worst_at = (rpm, load)
    return db(worst), worst_at


def solve_trim(profile, root, cache, curve, with_exhaust, ceiling, upper):
    """Largest trim, to a quarter dB, whose worst-case applied peak stays under the ceiling."""
    trim = upper
    while trim > -60.0:
        peak, at = applied_peak(profile, root, cache, trim, curve, with_exhaust)
        if peak <= ceiling + 0.01:
            return trim, peak, at
        trim -= 0.25
    return trim, 0.0, (0.0, 0.0)


def worst_peak(profile, root, cache, trim_db, curve, with_exhaust):
    worst = 0.0
    worst_at = (0.0, 0.0)
    for rpm in sweep_points(profile):
        for load in (0.0, 0.5, 1.0):
            voices = layer_voices(profile, "engine", rpm, load, curve)
            if with_exhaust:
                voices = voices + layer_voices(profile, "exhaust", rpm, load, curve)
            peak, _ = mix_levels(voices, root, cache, trim_db)
            if peak > worst:
                worst = peak
                worst_at = (rpm, load)
    return worst, worst_at


def legacy_levels(rpm, throttle, cache):
    def remap(value, in_a, in_b, out_a, out_b):
        span = in_b - in_a
        t = 0.0 if span == 0 else (value - in_a) / span
        t = min(max(t, 0.0), 1.0)
        return out_a + (out_b - out_a) * t

    idle_db = remap(rpm, 100.0, 1700.0, -13.0, -23.0)
    low_db = remap(rpm, 0.0, 3500.0, -14.6, -6.6)
    if throttle > 0:
        high_db = remap(rpm, 0.0, 1500.0, -12.0, -4.0) if rpm < 4900.0 \
            else remap(rpm, 4900.0, 6300.0, -4.0, -8.0)
    else:
        high_db = -15.0
    peak = 0.0
    power = 0.0
    for name, level in (("eng_idle.wav", idle_db), ("eng_low.wav", low_db), ("eng_high.wav", high_db)):
        path = LEGACY_DIR / name
        if not path.is_file():
            continue
        file_peak, file_rms = statistics(path, cache)
        gain = min(linear(level), 1.0)
        peak += file_peak * gain
        power += (file_rms * gain) ** 2
    return peak, float(np.sqrt(power))


def deployed_path(value):
    return Path(value.replace("Data\\", "", 1).replace("\\", "/"))


def verify_deployed(ini_path, root, ceiling, exhaust_names):
    """Sweep the assets that were actually staged, with the trims that were actually written."""
    profiles = parse_profiles(ini_path, runtime=True)
    cache = {}
    failures = []
    for profile in profiles:
        composite = (profile.settings.get("fEngineMainGainDb", 0.0)
                     + profile.settings.get("fProfileBusTrimDb", 0.0))
        with_exhaust = profile.identifier.lower() in exhaust_names
        trim = profile.settings.get("fProfileBusTrimDb", 0.0)
        applied, at = runtime_peak(profile, root, cache, trim, with_exhaust)
        power = 0.0
        for relative, gain in runtime_voices(profile, 6300.0, 1.0, trim, with_exhaust):
            power += (statistics(root / deployed_path(relative), cache)[1] * gain) ** 2
        loudness = db(float(np.sqrt(power))) if power > 0 else -120.0
        legacy_full = db(legacy_levels(6300.0, 1.0, cache)[1])
        idle_power = 0.0
        for relative, gain in runtime_voices(profile, 800.0, 0.0, trim, with_exhaust):
            idle_power += (statistics(root / deployed_path(relative), cache)[1] * gain) ** 2
        idle_loudness = db(float(np.sqrt(idle_power))) if idle_power > 0 else -120.0
        legacy_idle = db(legacy_levels(800.0, 0.0, cache)[1])
        over_loud = loudness > legacy_full + 2.0
        status = "OVER CEILING" if applied > ceiling + 0.01 else ("OVER LEGACY" if over_loud else "ok")
        print(f"  {profile.identifier:<22} trim {profile.settings.get('fProfileBusTrimDb', 0.0):+7.2f} dB  "
              f"{'engine+exhaust' if with_exhaust else 'engine only  '}  "
              f"worst peak {applied:+7.2f} dBFS at {at[0]:.0f} RPM, "
              f"idle {idle_loudness - legacy_idle:+5.2f} LU, "
              f"full-throttle {loudness - legacy_full:+5.2f} LU vs legacy  {status}")
        if applied > ceiling + 0.01:
            failures.append(f"{profile.identifier} peak {applied:.2f} dBFS")
        if over_loud:
            failures.append(f"{profile.identifier} loudness {loudness - legacy_full:+.2f} LU over legacy")
    return failures



def narrow_blend(t, width):
    """Mirrors NarrowBlend in audio/VehicleAudioMixer.cpp."""
    t = min(max(t, 0.0), 1.0)
    if not width > 0 or width >= 1.0:
        return t
    return min(max((t - 0.5) / width + 0.5, 0.0), 1.0)


def map_source_rpm(profile, rpm):
    """Mirrors MapSourceRPM."""
    keys = ("fSourceIdleRPM", "fSourceRedlineRPM", "fPhysicalIdleRPM", "fPhysicalRedlineRPM")
    values = [profile.settings.get(key, 0.0) for key in keys]
    if not all(value > 0 for value in values) or values[1] <= values[0] or values[3] <= values[2]:
        return rpm
    source_idle, source_redline, physical_idle, physical_redline = values
    ratio = (rpm - physical_idle) / (physical_redline - physical_idle)
    if .2 < ratio < 1:
        x = (ratio - .2) / .8
        ratio += profile.settings.get("fMidrangeLift", 0) * (4 * x * (1 - x)) ** 2
    return source_idle + ratio * (source_redline - source_idle)


def bank_voices(profile, bank, rpm):
    """One bank's voices exactly as the mixer builds them, honouring sNodeBlend."""
    nodes = profile.banks.get(bank, [])
    if not nodes:
        return []
    minimum = profile.settings.get("fPitchMinimum", 0.75)
    maximum = profile.settings.get("fPitchMaximum", 1.35)
    lower, upper, blend = select_nodes(nodes, rpm)
    rise = profile.settings.get("fPitchRise", 0)
    if rise:
        start = profile.settings.get("fPitchRiseStartRPM", 0)
        t = min(1, max(0, (rpm - start) / (profile.settings["fPitchRiseEndRPM"] - start)))
        rpm *= 1 + rise * t * t * (3 - 2*t)
    if lower is upper:
        return [(lower.path, lower.gain, pitch_ratio(rpm, lower.rpm, minimum, maximum))]
    if profile.settings.get("sNodeBlend") == "switch":
        node = lower if blend < 0.5 else upper
        return [(node.path, node.gain, pitch_ratio(rpm, node.rpm, minimum, maximum))]
    curve = profile.settings.get("sCrossfadeCurve", "linear")
    narrowed = narrow_blend(blend, profile.settings.get("fCrossfadeWidth", 1.0))
    return [
        (lower.path, lower.gain * curve_weight(curve, 1.0 - narrowed),
         pitch_ratio(rpm, lower.rpm, minimum, maximum)),
        (upper.path, upper.gain * curve_weight(curve, narrowed),
         pitch_ratio(rpm, upper.rpm, minimum, maximum)),
    ]


def runtime_voices(profile, rpm, load, trim_db, with_exhaust):
    """The mixer's own voice set: mapped RPM, switch or narrow blend, narrow load blend, dedup."""
    mapped = map_source_rpm(profile, rpm)
    width = profile.settings.get("fLoadCrossfadeWidth", 1.0)
    fallback = profile.settings.get("sMissingOffLoadFallback", "use-on-load") == "use-on-load"
    voices = []
    layers = [("engine", "fEngineMainGainDb", "fEngineOffLoadGain", "fEngineOnLoadGain")]
    if with_exhaust:
        layers.append(("exhaust", "fExhaustMainGainDb", "fExhaustOffLoadGain", "fExhaustOnLoadGain"))
    for layer, main_key, off_key, on_key in layers:
        off = profile.banks.get(f"{layer}.off", [])
        on = profile.banks.get(f"{layer}.on", [])
        if not off and not on:
            continue
        if not off:
            off_weight, on_weight = 0.0, (1.0 if fallback else min(max(load, 0.0), 1.0))
        elif not on:
            off_weight, on_weight = 1.0, 0.0
        else:
            narrowed = narrow_blend(load, width)
            curve = profile.settings.get("sLoadCrossfadeCurve", "linear")
            off_weight = curve_weight(curve, 1.0 - narrowed)
            on_weight = curve_weight(curve, narrowed)
        layer_gain = applied_linear(profile.settings.get(main_key, 0.0) + trim_db)
        if layer == "engine":
            layer_gain *= idle_boost_gain(profile, rpm)
        for bank, weight, gain_key in ((f"{layer}.off", off_weight, off_key),
                                       (f"{layer}.on", on_weight, on_key)):
            bank_gain = profile.settings.get(gain_key, 1.0)
            for path, node_gain, speed in bank_voices(profile, bank, mapped):
                voices.append((path, speed, node_gain * weight * bank_gain * layer_gain))
    #mirrors the mixer: each voice clamps first, then merges pairwise within 0.001 of speed
    merged = []
    for path, speed, gain in voices:
        gain = min(max(gain, 0.0), 1.0)
        for entry in merged:
            if entry[0] == path and abs(entry[1] - speed) <= 0.001:
                entry[2] = min(entry[2] + gain, 1.0)
                break
        else:
            merged.append([path, speed, gain])
    return [(entry[0], entry[2]) for entry in merged]


def runtime_peak(profile, root, cache, trim_db, with_exhaust):
    worst = 0.0
    worst_at = (0.0, 0.0)
    for rpm in sweep_points(profile):
        for load in (0.0, 0.25, 0.5, 0.75, 1.0):
            peak = 0.0
            for relative, gain in runtime_voices(profile, rpm, load, trim_db, with_exhaust):
                target = root / deployed_path(relative) if relative.startswith("Data\\") else root / relative
                file_peak, _ = statistics(target, cache)
                peak += file_peak * gain
            if peak > worst:
                worst = peak
                worst_at = (rpm, load)
    return db(worst), worst_at


def exhaust_set(config_path):
    """Profiles whose vehicle section turns the exhaust layer on, so no manual list is needed."""
    names = set()
    section = None
    profile = None
    enabled = False
    for line in Path(config_path).read_text(encoding="utf-8", errors="ignore").splitlines():
        line = line.strip()
        if line.startswith("[") and line.endswith("]"):
            if profile and enabled:
                names.add(profile.lower())
            section, profile, enabled = line[1:-1], None, False
            continue
        if not section or "=" not in line:
            continue
        key, value = (part.strip() for part in line.split("=", 1))
        if key == "sAudioProfile":
            profile = value
        elif key == "bProfileExhaust":
            enabled = value not in ("0", "")
    if profile and enabled:
        names.add(profile.lower())
    return names


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--working-set", type=Path)
    parser.add_argument("--verify-deployed", type=Path,
                        help="deployed config/NewVegasDrivablesAudio.ini to scan instead of solving")
    parser.add_argument("--deployed-root", type=Path, help="mod root the deployed paths resolve against")
    parser.add_argument("--solve-prepared", type=Path,
                        help="prepared runtime INI emitted by deploy_runtime.py --emit-only")
    parser.add_argument("--vehicle-config", type=Path,
                        default=Path(__file__).resolve().parents[2] / "config" / "NewVegasDrivables.ini",
                        help="source of bProfileExhaust, replaces any manual exhaust list")
    parser.add_argument("--peak-ceiling-dbfs", type=float, default=-6.0)
    parser.add_argument("--loudness-tolerance-lu", type=float, default=2.0)
    parser.add_argument("--bus-trim-db", type=float,
                        help="force one trim for every profile instead of solving for it")
    parser.add_argument("--json", type=Path)
    arguments = parser.parse_args()

    if arguments.verify_deployed:
        print(f"post-deployment scan of {arguments.verify_deployed}")
        failures = verify_deployed(
            arguments.verify_deployed, arguments.deployed_root, arguments.peak_ceiling_dbfs,
            exhaust_set(arguments.vehicle_config))
        if failures:
            print(f"\ndeployed package FAILS the peak ceiling: {', '.join(failures)}")
            return 1
        print("\ndeployed package is within the peak ceiling")
        return 0

    if arguments.solve_prepared:
        #solve the exact profile that ships, with the runtime's own voice model
        profiles = parse_profiles(arguments.solve_prepared, runtime=True)
        root = arguments.deployed_root
        cache = {}
        enabled = exhaust_set(arguments.vehicle_config)
        report = {}
        failures = []
        for profile in profiles:
            with_exhaust = profile.identifier.lower() in enabled
            engine_main = profile.settings.get("fEngineMainGainDb", 0.0)

            #past the point where every layer sits at unity, more trim changes nothing
            mains = [engine_main]
            if with_exhaust:
                mains.append(profile.settings.get("fExhaustMainGainDb", 0.0))
            clamp_trim = -min(mains)
            low, high = -40.0, clamp_trim
            legacy_full = db(legacy_levels(6300.0, 1.0, cache)[1])

            def feasible(candidate):
                peak, _ = runtime_peak(profile, root, cache, candidate, with_exhaust)
                if peak > arguments.peak_ceiling_dbfs:
                    return False
                power = 0.0
                for relative, gain in runtime_voices(profile, 6300.0, 1.0, candidate, with_exhaust):
                    power += (statistics(root / deployed_path(relative), cache)[1] * gain) ** 2
                loudness = db(float(np.sqrt(power))) if power > 0 else -120.0
                return loudness <= legacy_full + arguments.loudness_tolerance_lu

            #both constraints rise monotonically with trim, so one bisection satisfies both
            if feasible(clamp_trim):
                trim = clamp_trim
            else:
                for _ in range(20):
                    middle = (low + high) * 0.5
                    if feasible(middle):
                        low = middle
                    else:
                        high = middle
                trim = low

            peak, at = runtime_peak(profile, root, cache, trim, with_exhaust)
            #headroom the samples would have to carry, since the clamp refuses any more gain
            unreachable = max(0.0, arguments.peak_ceiling_dbfs - peak) if trim >= clamp_trim - 0.01 else 0.0
            if peak > arguments.peak_ceiling_dbfs + 0.01:
                failures.append(f"{profile.identifier} {peak:.2f} dBFS")
            report[profile.identifier] = {
                "bus_trim_db": round(trim, 2),
                "unreachable_gain_db": round(unreachable, 2),
                "with_exhaust": with_exhaust,
                "worst_peak_dbfs": round(peak, 2),
                "points": [],
            }
            print(f"[{profile.identifier}] trim {trim:+.2f} dB "
                  f"{'engine+exhaust' if with_exhaust else 'engine only'}, "
                  f"worst peak {peak:+.2f} dBFS at {at[0]:.0f} RPM load {at[1]:.2f}"
                  f"{f', {unreachable:.2f} dB unreachable' if unreachable > 0.01 else ''}")
        if arguments.json:
            arguments.json.write_text(json.dumps({
                "peak_ceiling_dbfs": arguments.peak_ceiling_dbfs,
                "profiles": report,
                "failures": failures,
            }, indent=2) + "\n", encoding="utf-8")
        if failures:
            print(f"\nsolve FAILED: {', '.join(failures)}")
            return 1
        return 0

    if not arguments.working_set:
        parser.error("--working-set is required unless --verify-deployed is given")
    master = arguments.working_set / "NewVegasDrivablesAudio.fnv.ini"
    profiles = parse_profiles(master)
    manifest = json.loads((arguments.working_set / "conversion_manifest.json").read_text(encoding="utf-8"))
    outputs = {entry["output_path"]: entry for entry in manifest.get("outputs", [])}
    for profile in profiles:
        drop_silent(profile, outputs)
    cache = {}
    failures = []
    report = {}

    exhaust_names = exhaust_set(arguments.vehicle_config)
    for profile in profiles:
        curve = "linear"
        if profile.identifier.lower() in exhaust_names:
            engine_main = profile.settings.get("fEngineMainGainDb", 0.0)
            trim, peak, at = solve_trim(profile, arguments.working_set, cache, curve, True,
                                        arguments.peak_ceiling_dbfs, -engine_main)
            report[profile.identifier] = {
                "bus_trim_db": round(trim, 2),
                "with_exhaust": True,
                "unreachable_gain_db": 0.0,
                "worst_peak_dbfs": round(peak, 2),
                "points": [],
            }
            print(f"[{profile.identifier}] STAGE TWO trim {trim:+.2f} dB, "
                  f"worst peak {peak:+.2f} dBFS at {at[0]:.0f} RPM load {at[1]:.2f}")
            continue
        measured = []
        for label, rpm, throttle in OPERATING_POINTS:
            load = compute_load(throttle, throttle, 1.0)
            engine = layer_voices(profile, "engine", rpm, load, curve)
            exhaust = layer_voices(profile, "exhaust", rpm, load, curve)
            engine_main = profile.settings.get("fEngineMainGainDb", 0.0)
            engine_peak, engine_rms = mix_levels(engine, arguments.working_set, cache, engine_main)
            both_peak, _ = mix_levels(engine + exhaust, arguments.working_set, cache, engine_main)
            _, legacy_rms = legacy_levels(rpm, throttle, cache)
            measured.append({
                "point": label,
                "rpm": rpm,
                "load": round(load, 3),
                "engine_voices": len(engine),
                "engine_exhaust_voices": len(engine) + len(exhaust),
                "engine_peak_dbfs": db(engine_peak),
                "engine_rms_dbfs": db(engine_rms),
                "engine_exhaust_peak_dbfs": db(both_peak),
                "legacy_rms_dbfs": db(legacy_rms),
            })

        engine_main = profile.settings.get("fEngineMainGainDb", 0.0)
        #sweep at unity so the composite clamp is applied once, afterwards
        sweep_peak, sweep_at = worst_peak(profile, arguments.working_set, cache, 0.0, curve, False)
        sweep_both, _ = worst_peak(profile, arguments.working_set, cache, 0.0, curve, True)
        loudest = db(sweep_peak)
        loudest_both = db(sweep_both)
        full = next(row for row in measured if row["point"] == "full")
        match_legacy = full["legacy_rms_dbfs"] - full["engine_rms_dbfs"]
        #everything is solved as a composite gain, which is what the runtime clamps at unity
        ceiling = arguments.peak_ceiling_dbfs
        peak_composite = min(0.0, ceiling - loudest)
        desired_composite = engine_main + match_legacy
        if arguments.bus_trim_db is not None:
            trim = float(arguments.bus_trim_db)
            applied_composite = engine_main + trim
        else:
            applied_composite = min(peak_composite, desired_composite)
            trim = applied_composite - engine_main
        #what the clamp swallows must come from the samples, still bounded by the peak ceiling
        unreachable = max(0.0, min(desired_composite - applied_composite,
                                   ceiling - loudest - applied_composite))
        limited = bool(arguments.bus_trim_db is None and peak_composite < desired_composite)
        gain_limited = bool(arguments.bus_trim_db is None and unreachable > 0.01)
        exhaust_trim = float(min(match_legacy, ceiling - loudest_both,
                                 -profile.settings.get("fExhaustMainGainDb", 0.0)))
        applied_peak = loudest + applied_composite

        rows = []
        for row in measured:
            entry = dict(row)
            shift = applied_composite - engine_main
            entry["engine_peak_dbfs"] = round(row["engine_peak_dbfs"] + shift, 2)
            entry["engine_rms_dbfs"] = round(row["engine_rms_dbfs"] + shift, 2)
            entry["engine_exhaust_peak_dbfs"] = round(row["engine_exhaust_peak_dbfs"] + shift, 2)
            entry["legacy_rms_dbfs"] = round(row["legacy_rms_dbfs"], 2)
            entry["delta_lu"] = round(entry["engine_rms_dbfs"] - entry["legacy_rms_dbfs"], 2)
            rows.append(entry)
            pass
        if applied_peak > arguments.peak_ceiling_dbfs + 0.01:
            failures.append(
                f"{profile.identifier} worst-case peak {applied_peak:.2f} dBFS at "
                f"{sweep_at[0]:.0f} RPM load {sweep_at[1]:.2f}")
        #a mix quieter than legacy at part throttle is the donor bank's real dynamic range,
        #only exceeding legacy at full throttle is a level fault
        if rows[-1]["delta_lu"] > arguments.loudness_tolerance_lu:
            failures.append(
                f"{profile.identifier} full throttle {rows[-1]['delta_lu']:+.2f} LU above legacy")

        report[profile.identifier] = {
            "bus_trim_db": round(trim, 2),
            "worst_peak_dbfs_at_unity_gain": round(loudest, 2),
            "engine_only_worst_peak_dbfs_at_unity_gain": round(loudest, 2),
            "worst_peak_rpm": round(sweep_at[0], 1),
            "worst_peak_load": sweep_at[1],
            "sweep_points": len(sweep_points(profile)),
            "stage_two_bus_trim_db": round(exhaust_trim, 2),
            "unreachable_gain_db": round(unreachable, 2),
            "peak_limited": limited,
            "gain_clamp_limited": gain_limited,
            "legacy_match_trim_db": round(match_legacy, 2),
            "points": rows,
        }
        notes = []
        if limited:
            notes.append("peak limited")
        if gain_limited:
            notes.append(f"{unreachable:.2f} dB unreachable, samples must carry it")
        print(f"[{profile.identifier}] trim {trim:+.2f} dB"
              f"{' (' + ', '.join(notes) + ')' if notes else ''}, "
              f"worst peak {applied_peak:+.2f} dBFS at {sweep_at[0]:.0f} RPM load {sweep_at[1]:.2f} "
              f"over {len(sweep_points(profile))} points, stage two would need {exhaust_trim:+.2f} dB")
        for row in rows:
            print("  {point:6s} rpm {rpm:6.0f} load {load:4.2f} engine {engine_voices}v "
                  "peak {engine_peak_dbfs:7.2f} rms {engine_rms_dbfs:7.2f} "
                  "legacy {legacy_rms_dbfs:7.2f} delta {delta_lu:+6.2f} LU "
                  "| with exhaust {engine_exhaust_voices}v peak {engine_exhaust_peak_dbfs:7.2f}".format(**row))

    if arguments.json:
        arguments.json.write_text(json.dumps({
            "peak_ceiling_dbfs": arguments.peak_ceiling_dbfs,
            "loudness_tolerance_lu": arguments.loudness_tolerance_lu,
            "profiles": report,
            "failures": failures,
        }, indent=2) + "\n", encoding="utf-8")

    if failures:
        print(f"\nlevel gate FAILED ({len(failures)})")
        for entry in failures:
            print(f"  {entry}")
        return 1
    print("\nlevel gate passed, per-profile trims solved against the peak ceiling")
    return 0


if __name__ == "__main__":
    sys.exit(main())
