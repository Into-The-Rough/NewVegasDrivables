#!/usr/bin/env python3
"""Stage the converted runtime WAVs and the runtime profile INI outside the repository.

The working set stays read-only. Only files a profile actually references are copied, under
their content-addressed names, so shared nodes keep one physical copy.
"""

import argparse
import hashlib
import json
import math
import io
import shutil
import sys
import tempfile
import wave
from pathlib import Path, PureWindowsPath

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np
from scipy.signal import resample_poly

from fractions import Fraction

from profile_model import ProfileError, RpmNode, check_runtime_path, parse_profiles

RUNTIME_SUBDIR = PureWindowsPath("Sound") / "fx" / "drivables" / "profiles"
RUNTIME_PREFIX = PureWindowsPath("Data") / RUNTIME_SUBDIR

BANKS = ("engine.off", "engine.on", "exhaust.off", "exhaust.on", "transmission", "chain")
SHOTS = ("limiter", "upshift", "downshift", "reversal", "turboRelease", "backfire")
SAMPLES = ("idle", "start", "shutdown")

CARRIED_SETTINGS = (
    "fPitchMinimum",
    "fPitchMaximum",
    "fRpmSmoothingSeconds",
    "fLoadSmoothingSeconds",
    "fShiftMinimumGain",
    "fShiftAttackFraction",
    "fShiftReleaseFraction",
    "fShiftRpmGlideStartFraction",
    "fShiftRpmGlideEndFraction",
    "fShiftNodeFadeScale",
    "fEngineMainGainDb",
    "fExhaustMainGainDb",
    "fEngineOffLoadGain",
    "fEngineOnLoadGain",
    "fExhaustOffLoadGain",
    "fExhaustOnLoadGain",
)

BANK_GAIN_SETTINGS = {
    "engine.off": "fEngineOffLoadGain",
    "engine.on": "fEngineOnLoadGain",
    "exhaust.off": "fExhaustOffLoadGain",
    "exhaust.on": "fExhaustOnLoadGain",
}


#the runtime physics model is one universal curve for every motor vehicle
#a steady RPM parked mid-interval must not sustain two detuned copies of the same engine
LOAD_CROSSFADE_WIDTH = 0.35
#no bank should have to stretch far past its top node, the engine resamples by linear interpolation
MAX_TOP_STRETCH = 1.08
EXTENSION_STEP = 1.15
LIMITER_RPM = 6804.0
#a bank whose top nodes carry high frequencies the rest of the bank does not has a rotating
#component, supercharger or turbo whine, which resamples badly and reads as hiss
EMERGENT_HF_RATIO = 20.0
EMERGENT_HF_FLOOR = 0.05
#several donor oggs carry a corrupt granule position, so ffmpeg pads them to a bogus length
SILENCE_FLOOR = 1e-4
SILENCE_TAIL_SECONDS = 0.05
LOWPASS_START_HZ = 6000.0
LOWPASS_STOP_HZ = 9000.0
HF_THRESHOLD = 0.03
HF_NODE_RATIO = 1.2
CROSSFADE_WIDTH = 0.35
PHYSICAL_IDLE_RPM = 800.0
PHYSICAL_REDLINE_RPM = 6300.0


class DeployError(RuntimeError):
    pass


def drop_silent_nodes(profile, outputs, report):
    """BeamNG banks start with a silent sub-idle placeholder, which would crossfade real audio into nothing."""
    for bank, nodes in list(profile.banks.items()):
        kept = [node for node in nodes if not outputs[node.path].get("silent_placeholder")]
        if len(kept) == len(nodes):
            continue
        if len(kept) < 2:
            raise DeployError(f"{profile.identifier} {bank} has no usable nodes once silence is dropped")
        report.append(f"{profile.identifier} {bank}: dropped {len(nodes) - len(kept)} silent placeholder node(s)")
        profile.banks[bank] = kept


def source_rpm_span(profile):
    rpms = [node.rpm for bank in ("engine.off", "engine.on") for node in profile.banks.get(bank, [])]
    return (min(rpms), max(rpms)) if rpms else (0.0, 0.0)


def file_sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def load_manifest(working_set):
    path = working_set / "conversion_manifest.json"
    if not path.is_file():
        raise DeployError(f"no conversion manifest at {path}")
    manifest = json.loads(path.read_text(encoding="utf-8"))
    outputs = {}
    for entry in manifest.get("outputs", []):
        outputs[entry["output_path"]] = entry
    if not outputs:
        raise DeployError("conversion manifest lists no outputs")
    return manifest, outputs


def load_calibrations(path):
    if path is None or not path.is_file():
        return {}
    data = json.loads(path.read_text(encoding="utf-8"))
    if data.get("schema_version") != 1 or not isinstance(data.get("profiles", {}), dict):
        raise DeployError(f"invalid runtime calibration file: {path}")
    return data.get("profiles", {})


def calibrated_node_gains(profile, calibration):
    configured = calibration.get("node_gain_db", {})
    if not isinstance(configured, dict):
        raise DeployError(f"{profile.identifier} node_gain_db must be an object")
    gains = {}
    for bank, values in configured.items():
        if bank not in ("engine.off", "engine.on") or not isinstance(values, dict):
            raise DeployError(f"{profile.identifier} has invalid calibrated bank {bank}")
        available = {round(node.rpm, 2) for node in profile.banks.get(bank, [])}
        for raw_rpm, raw_gain in values.items():
            try:
                rpm = round(float(raw_rpm), 2)
                gain = float(raw_gain)
            except (TypeError, ValueError) as error:
                raise DeployError(
                    f"{profile.identifier} {bank} has a non-numeric node calibration") from error
            if not math.isfinite(gain):
                raise DeployError(f"{profile.identifier} {bank} {rpm:g} has invalid gain {raw_gain}")
            if rpm not in available:
                raise DeployError(
                    f"{profile.identifier} {bank} calibration names absent runtime node {rpm:g}")
            gains[(bank, rpm)] = gain
    return gains


def calibrated_node_peak_limits(profile, calibration):
    configured = calibration.get("node_peak_limit_dbfs", {})
    if not isinstance(configured, dict):
        raise DeployError(f"{profile.identifier} node_peak_limit_dbfs must be an object")
    limits = {}
    for bank, values in configured.items():
        if bank not in ("engine.off", "engine.on") or not isinstance(values, dict):
            raise DeployError(f"{profile.identifier} has invalid peak-limit bank {bank}")
        available = {round(node.rpm, 2) for node in profile.banks.get(bank, [])}
        for raw_rpm, raw_limit in values.items():
            try:
                rpm = round(float(raw_rpm), 2)
                limit = float(raw_limit)
            except (TypeError, ValueError) as error:
                raise DeployError(
                    f"{profile.identifier} {bank} has a non-numeric peak limit") from error
            if not math.isfinite(limit) or limit < -30 or limit >= 0:
                raise DeployError(
                    f"{profile.identifier} {bank} {rpm:g} has invalid peak limit {raw_limit}")
            if rpm not in available:
                raise DeployError(
                    f"{profile.identifier} {bank} peak limit names absent runtime node {rpm:g}")
            limits[(bank, rpm)] = limit
    return limits


def calibrated_idle(profile, calibration, physical_idle):
    configured = calibration.get("idle")
    if configured is None:
        return None
    if not isinstance(configured, dict):
        raise DeployError(f"{profile.identifier} idle calibration must be an object")
    try:
        boost = float(configured["boost_db"])
        start = float(configured.get("start_rpm", physical_idle))
        end = float(configured["end_rpm"])
    except (KeyError, TypeError, ValueError) as error:
        raise DeployError(f"{profile.identifier} has an invalid idle calibration") from error
    if not all(math.isfinite(value) for value in (boost, start, end)) \
            or not 0 <= boost <= 30 or not 0 < start < end:
        raise DeployError(f"{profile.identifier} has an invalid idle calibration")
    return {"boost_db": boost, "start_rpm": start, "end_rpm": end}


def calibrated_bank_gains(profile, calibration):
    configured = calibration.get("bank_gain", {})
    if not isinstance(configured, dict):
        raise DeployError(f"{profile.identifier} bank_gain must be an object")
    gains = {}
    for bank, raw_gain in configured.items():
        setting = BANK_GAIN_SETTINGS.get(bank)
        if setting is None or not profile.banks.get(bank):
            raise DeployError(f"{profile.identifier} has invalid calibrated bank gain {bank}")
        try:
            gain = float(raw_gain)
        except (TypeError, ValueError) as error:
            raise DeployError(
                f"{profile.identifier} {bank} has a non-numeric bank gain") from error
        if not math.isfinite(gain) or not 0 <= gain <= 1:
            raise DeployError(f"{profile.identifier} {bank} has invalid bank gain {raw_gain}")
        gains[setting] = gain
    return gains


def calibrated_lifecycle_gain(profile, calibration, name):
    configured = calibration.get(name)
    if configured is None:
        return 0.0
    if not isinstance(configured, dict):
        raise DeployError(f"{profile.identifier} {name} calibration must be an object")
    try:
        gain = float(configured["gain_db"])
    except (KeyError, TypeError, ValueError) as error:
        raise DeployError(f"{profile.identifier} has an invalid {name} calibration") from error
    if not math.isfinite(gain) or gain < -30 or gain > 30:
        raise DeployError(f"{profile.identifier} has an invalid {name} calibration")
    return gain


def calibrated_lifecycle_peak_limit(profile, calibration, name):
    configured = calibration.get(name)
    if configured is None or "peak_limit_dbfs" not in configured:
        return None
    try:
        limit = float(configured["peak_limit_dbfs"])
    except (TypeError, ValueError) as error:
        raise DeployError(f"{profile.identifier} has an invalid {name} peak limit") from error
    if not math.isfinite(limit) or limit < -30 or limit >= 0:
        raise DeployError(f"{profile.identifier} has an invalid {name} peak limit")
    return limit


def referenced_paths(profile):
    for nodes in profile.banks.values():
        for node in nodes:
            yield node.path
    for group in profile.one_shots.values():
        for shot in group:
            yield shot.path
    for value in profile.samples.values():
        yield value


def vehicle_sections(config_path):
    """Map a vehicle sForm spec to its [VehicleN] section, for provenance only."""
    sections = {}
    section = None
    for line in config_path.read_text(encoding="utf-8", errors="ignore").splitlines():
        line = line.strip()
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
            continue
        if not section or not section.startswith("Vehicle") or "=" not in line:
            continue
        key, value = (part.strip() for part in line.split("=", 1))
        if key == "sForm":
            sections[value.lower()] = section
    return sections


def audio_profile_bindings(config_path):
    bindings = {}
    section = None
    for line in config_path.read_text(encoding="utf-8", errors="ignore").splitlines():
        line = line.strip()
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
            continue
        if not section or "=" not in line:
            continue
        key, value = (part.strip() for part in line.split("=", 1))
        if key == "sAudioProfile" and value:
            bindings[section] = value
    return bindings


def drivetrain_rpm_ranges(config_path):
    values = {}
    section = None
    for line in config_path.read_text(encoding="utf-8", errors="ignore").splitlines():
        line = line.strip()
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
            continue
        if not section or not section.startswith("Vehicle") or "=" not in line:
            continue
        key, value = (part.strip() for part in line.split("=", 1))
        if key not in ("fEngineIdleRPM", "fEngineRedlineRPM"):
            continue
        try:
            values.setdefault(section, {})[key] = float(value)
        except ValueError as error:
            raise DeployError(f"{section}:{key} is not numeric") from error
    ranges = {}
    for name, entry in values.items():
        idle = entry.get("fEngineIdleRPM")
        redline = entry.get("fEngineRedlineRPM")
        if idle is None or redline is None or idle < 0 or redline <= idle:
            raise DeployError(f"{name} has no valid authored engine RPM range")
        ranges[name] = (idle, redline)
    return ranges


def check_output_entry(entry, relative):
    if entry is None:
        raise DeployError(f"{relative} is not in the conversion manifest")
    if not entry["output_path"].lower().endswith(".wav"):
        raise DeployError(f"{relative} is not a WAV runtime asset")
    if entry.get("sample_rate_hz") != 44100 or entry.get("channel_count") != 1 or entry.get("bit_depth") != 16:
        raise DeployError(
            f"{relative} is not mono 44.1 kHz 16-bit: "
            f"{entry.get('channel_count')}ch {entry.get('sample_rate_hz')}Hz {entry.get('bit_depth')}bit")


def stage_file(working_set, destination_dir, relative, entry, dry_run, force, report, gain_db, staged,
               speed=1.0, lowpass=False, trim=False, durations=None, startup=None,
               peak_limit_dbfs=None):
    source = working_set / relative
    if not source.is_file():
        raise DeployError(f"converted file missing from the working set: {relative}")
    digest = file_sha256(source)
    if digest != entry["output_sha256"]:
        raise DeployError(f"hash mismatch for {relative}: manifest {entry['output_sha256']} file {digest}")
    stem = Path(relative).name
    if startup:
        blend_relative = startup["blend_path"]
        blend_source = working_set / blend_relative
        blend_entry = startup["blend_entry"]
        if not blend_source.is_file() or file_sha256(blend_source) != blend_entry["output_sha256"]:
            raise DeployError(f"startup blend source is missing or changed: {blend_relative}")
        payload, baked_digest, seconds = render_startup_derivative(
            source, blend_source, gain_db, startup["blend_gain_db"],
            startup["duration_seconds"], startup["blend_start_seconds"], peak_limit_dbfs)
        name = stem.replace(".wav", gain_suffix(baked_digest) + ".wav")
        expected = baked_digest
        if durations is not None:
            durations[relative] = seconds
    elif abs(gain_db) > 0.005 or abs(speed - 1.0) > 0.001 or lowpass or trim \
            or peak_limit_dbfs is not None:
        payload, baked_digest, seconds = render_derivative(
            source, gain_db, speed, lowpass, trim, peak_limit_dbfs)
        name = stem.replace(".wav", gain_suffix(baked_digest) + ".wav")
        expected = baked_digest
        if durations is not None:
            durations[relative] = seconds
    else:
        payload = None
        name = stem
        expected = digest
    destination = destination_dir / name
    #identity is always the destination's own hash, never its size
    if destination.is_file():
        if file_sha256(destination) == expected:
            report["skipped"] += 1
            staged[name] = expected
            return name
        if not force:
            raise DeployError(
                f"{destination} exists with different content, refusing to overwrite without --force")
    if not dry_run:
        destination_dir.mkdir(parents=True, exist_ok=True)
        if payload is None:
            shutil.copy2(source, destination)
        else:
            destination.write_bytes(payload)
    report["baked" if payload is not None else "copied"] += 1
    staged[name] = expected
    return name


BAKE_MARGIN_DB = 0.5


def high_frequency_fraction(path, cache):
    """Share of energy above 8 kHz, the content that a linear resampler turns into artefacts."""
    key = str(path)
    if key in cache:
        return cache[key]
    with wave.open(str(path), "rb") as stream:
        rate = stream.getframerate()
        frames = stream.readframes(min(stream.getnframes(), rate * 4))
    samples = np.frombuffer(frames, dtype="<i2").astype(np.float64)
    if samples.size < 1024:
        cache[key] = 0.0
        return 0.0
    spectrum = np.abs(np.fft.rfft(samples * np.hanning(samples.size))) ** 2
    freqs = np.fft.rfftfreq(samples.size, 1.0 / rate)
    total = spectrum.sum()
    cache[key] = float(spectrum[freqs > 8000].sum() / total) if total > 0 else 0.0
    return cache[key]


def bank_ratio(profile, bank, working_set, ratio, cache):
    """Banks carrying strong high frequencies keep more nodes, so playback stays near unity speed.

    The engine resamples by linear interpolation, which smears tonal HF into broadband artefacts
    as soon as a node is pitched far from its reference.
    """
    worst = 0.0
    for node in profile.banks.get(bank, []):
        worst = max(worst, high_frequency_fraction(working_set / node.path, cache))
    return (HF_NODE_RATIO, worst) if worst > HF_THRESHOLD else (ratio, worst)


def thin_banks(profile, ratio, report, working_set=None, cache=None):
    """Adjacent nodes closer than the pitch range needs only add loop restarts, which stutter."""
    for bank, nodes in list(profile.banks.items()):
        if len(nodes) < 3:
            continue
        effective = ratio
        if working_set is not None:
            effective, worst = bank_ratio(profile, bank, working_set, ratio, cache)
            if effective != ratio:
                report.append(f"{profile.identifier} {bank}: {worst * 100:.1f}% energy above 8 kHz, "
                              f"thinning at {effective:g} to keep playback near unity speed")
        low, high = nodes[0].rpm, nodes[-1].rpm
        if low <= 0 or high <= low:
            continue
        #pick the nodes nearest a geometric ladder so every adjacent ratio is close to the target
        steps = max(1, round(math.log(high / low) / math.log(effective)))
        ladder = [low * (high / low) ** (index / steps) for index in range(steps + 1)]
        chosen = []
        for target in ladder:
            best = min(nodes, key=lambda node: abs(math.log(node.rpm / target)))
            if best not in chosen:
                chosen.append(best)
        chosen.sort(key=lambda node: node.rpm)
        if len(chosen) < len(nodes):
            ratios = [b.rpm / a.rpm for a, b in zip(chosen, chosen[1:])]
            report.append(f"{profile.identifier} {bank}: {len(nodes)} nodes thinned to {len(chosen)}, "
                          f"ratios {min(ratios):.2f}-{max(ratios):.2f}")
            profile.banks[bank] = chosen


def extend_banks(profile, needed_rpm, report):
    """Add pre-pitched nodes above the top of a bank so the runtime never stretches far past it."""
    speeds = {}
    for bank, nodes in list(profile.banks.items()):
        if not nodes:
            continue
        top = nodes[-1]
        if top.rpm <= 0:
            continue
        added = []
        rpm = top.rpm
        while rpm * MAX_TOP_STRETCH < needed_rpm and len(added) < 4:
            rpm *= EXTENSION_STEP
            added.append(RpmNode(rpm, top.path, top.gain))
            speeds[(bank, round(rpm, 2))] = rpm / top.rpm
        if added:
            profile.banks[bank] = nodes + added
            report.append(f"{profile.identifier} {bank}: top node {top.rpm:.0f} would stretch "
                          f"{needed_rpm / top.rpm:.2f}x, added {len(added)} pre-pitched node(s)")
    return speeds


def engine_paths(profile):
    """Only the engine loops are covered by the level solve, so only they may be re-gained."""
    return {node.path for bank in ("engine.off", "engine.on") for node in profile.banks.get(bank, [])}


def bakeable_gain(profile, outputs, wanted):
    """A sample can only absorb its own headroom, which is a tighter budget than the mixer's."""
    headroom = None
    for relative in sorted(engine_paths(profile)):
        if relative not in wanted:
            continue
        try:
            peak = float(outputs[relative].get("peak_after_dbfs"))
        except (TypeError, ValueError):
            return 0.0
        room = -BAKE_MARGIN_DB - peak
        headroom = room if headroom is None else min(headroom, room)
    return max(0.0, headroom if headroom is not None else 0.0)


def gain_suffix(digest):
    """A derivative is named by its own content, so no two gains can ever collide."""
    return f".g{digest[:16]}"


def emergent_hf_nodes(profile, bank, working_set, cache):
    """Nodes whose high-frequency content stands far above the rest of their own bank."""
    nodes = profile.banks.get(bank, [])
    if len(nodes) < 3:
        return set()
    values = [high_frequency_fraction(working_set / node.path, cache) for node in nodes]
    median = float(np.median(values))
    top = max(values)
    if top < EMERGENT_HF_FLOOR or top < median * EMERGENT_HF_RATIO:
        return set()
    limit = max(median * 4.0, EMERGENT_HF_FLOOR * 0.25)
    return {node.path for node, value in zip(nodes, values) if value > limit}


def lifecycle_paths(profile):
    return {value for name, value in profile.samples.items() if name in ("start", "shutdown")}


def preserved_sections(path):
    blocks = {}
    paths = set()
    if path is None:
        return blocks, paths
    text = path.read_text(encoding="utf-8")
    for chunk in text.split("[AudioProfile."):
        if "]" not in chunk:
            continue
        name = chunk.split("]", 1)[0]
        block = "[AudioProfile." + chunk.rstrip() + "\n"
        blocks[name] = block
        for line in block.splitlines():
            for field in line.replace("=", "|").split("|"):
                if field.startswith("Data\\Sound\\"):
                    paths.add(field)
    return blocks, paths


def soft_limit(data, ceiling_dbfs):
    if ceiling_dbfs is None:
        return data
    if not math.isfinite(ceiling_dbfs) or ceiling_dbfs < -30 or ceiling_dbfs >= 0:
        raise DeployError(f"invalid soft peak limit {ceiling_dbfs}")
    limit = 32767.0 * (10.0 ** (ceiling_dbfs / 20.0))
    return limit * np.tanh(data / limit)


def render_derivative(source, gain_db, speed, lowpass=False, trim=False,
                      peak_limit_dbfs=None):
    """Re-gained and optionally pitched WAV bytes plus their hash, so derivatives are content-addressed.

    Pitching here uses a polyphase resampler. Doing it offline is the whole point: the engine's own
    resampler is linear interpolation, which smears tonal high frequencies into broadband artefacts.
    """
    with wave.open(str(source), "rb") as stream:
        if stream.getsampwidth() != 2:
            raise DeployError(f"{source} is not 16-bit, refusing to render a derivative")
        params = stream.getparams()
        samples = np.frombuffer(stream.readframes(stream.getnframes()), dtype="<i2")
    data = samples.astype(np.float64)
    if trim:
        loud = np.flatnonzero(np.abs(data) > SILENCE_FLOOR * 32768.0)
        if loud.size:
            end = min(data.size, loud[-1] + int(SILENCE_TAIL_SECONDS * params[2]))
            data = data[:end]
    if abs(speed - 1.0) > 0.001:
        #playing faster means fewer samples for the same content, so resample down by the speed
        ratio = Fraction(1.0 / speed).limit_denominator(200)
        data = resample_poly(data, ratio.numerator, ratio.denominator)
    if lowpass:
        #circular FFT rolloff, so the loop point survives the filter
        spectrum = np.fft.rfft(data)
        freqs = np.fft.rfftfreq(data.size, 1.0 / params[2])
        band = np.clip((freqs - LOWPASS_START_HZ) / (LOWPASS_STOP_HZ - LOWPASS_START_HZ), 0.0, 1.0)
        data = np.fft.irfft(spectrum * (0.5 * (1.0 + np.cos(np.pi * band))), n=data.size)
    scaled = soft_limit(data * (10.0 ** (gain_db / 20.0)), peak_limit_dbfs)
    peak = float(np.max(np.abs(scaled))) if scaled.size else 0.0
    if peak > 32767.0:
        raise DeployError(
            f"{source.name} would clip at {gain_db:+.2f} dB (peak {peak:.0f}), the level solve is wrong")
    buffer = io.BytesIO()
    with wave.open(buffer, "wb") as out:
        out.setparams((params[0], params[1], params[2], len(scaled), params[4], params[5]))
        out.writeframes(np.rint(scaled).astype("<i2").tobytes())
    payload = buffer.getvalue()
    return payload, hashlib.sha256(payload).hexdigest(), len(scaled) / float(params[2])


def render_startup_derivative(source, blend_source, gain_db, blend_gain_db, duration, blend_start,
                              peak_limit_dbfs=None):
    if not math.isfinite(duration) or not math.isfinite(blend_start) or not 0 < blend_start < duration:
        raise DeployError("startup calibration requires 0 < blend_start_seconds < duration_seconds")

    def read(path):
        with wave.open(str(path), "rb") as stream:
            if stream.getnchannels() != 1 or stream.getsampwidth() != 2:
                raise DeployError(f"{path} is not mono 16-bit")
            params = stream.getparams()
            data = np.frombuffer(stream.readframes(stream.getnframes()), dtype="<i2").astype(np.float64)
        return params, data

    params, data = read(source)
    blend_params, blend = read(blend_source)
    if params[2] != blend_params[2]:
        raise DeployError("startup and blend samples use different sample rates")
    frame_count = int(round(duration * params[2]))
    blend_frame = int(round(blend_start * params[2]))
    if data.size < frame_count or blend.size < frame_count - blend_frame:
        raise DeployError("startup calibration source is shorter than its requested render")
    data = data[:frame_count] * (10.0 ** (gain_db / 20.0))
    blend = blend[:frame_count - blend_frame] * (10.0 ** (blend_gain_db / 20.0))
    position = np.linspace(0.0, 1.0, blend.size, endpoint=True)
    fade = 0.5 - 0.5 * np.cos(np.pi * position)
    #the donor changes timbre into the real idle while the runtime loop fades in underneath
    data[blend_frame:] = (data[blend_frame:] * (1.0 - fade) + blend * fade) * (1.0 - fade)
    data = soft_limit(data, peak_limit_dbfs)
    peak = float(np.max(np.abs(data))) if data.size else 0.0
    if peak > 32767.0:
        raise DeployError(
            f"{source.name} startup calibration clips (peak {peak:.0f}), lower its gain")
    buffer = io.BytesIO()
    with wave.open(buffer, "wb") as out:
        out.setparams((params[0], params[1], params[2], len(data), params[4], params[5]))
        out.writeframes(np.rint(data).astype("<i2").tobytes())
    payload = buffer.getvalue()
    return payload, hashlib.sha256(payload).hexdigest(), len(data) / float(params[2])


def runtime_path(name):
    value = str(RUNTIME_PREFIX / name)
    code = check_runtime_path(value)
    if code:
        raise DeployError(f"generated runtime path rejected as {code}: {value}")
    return value


def duration_of(entry):
    try:
        return float(entry.get("duration_seconds", 0) or 0)
    except (TypeError, ValueError):
        return 0.0


def resolve(mapping, path, gain, speed=1.0, cut=False, peak_limit_dbfs=None):
    """A sample can double as an engine node, in which case only the baked variant was staged."""
    limit = round(peak_limit_dbfs, 3) if peak_limit_dbfs is not None else None
    for key in ((path, round(gain, 3), round(speed, 4), cut, False, limit),
                (path, round(gain, 3), 1.0, cut, False, limit),
                (path, round(gain, 3), 1.0, False, False, limit),
                (path, 0.0, 1.0, False, True, None),
                (path, 0.0, 1.0, False, False, None)):
        if key in mapping:
            return mapping[key]
    raise DeployError(f"{path} was never staged")


def emit_profile(profile, mapping, entries, bus_trim, vehicle_section, max_lifecycle, warnings,
                 gain, node_gains, node_peak_limits, speeds, span, physical_span, lowpass,
                 idle_calibration, bank_gains, sample_mapping, sample_durations):
    lines = [f"[AudioProfile.{profile.identifier}]"]
    if vehicle_section:
        lines.append(f"sVehicleProfile={vehicle_section}")
    lines.append("sNodeBlend=switch")
    lines.append("sCrossfadeCurve=linear")
    lines.append("sLoadCrossfadeCurve=linear")
    lines.append(f"fCrossfadeWidth={CROSSFADE_WIDTH:g}")
    lines.append(f"fLoadCrossfadeWidth={LOAD_CROSSFADE_WIDTH:g}")
    fallback = "use-on-load" if not profile.banks.get("engine.off") else "omit"
    lines.append(f"sMissingOffLoadFallback={fallback}")
    lines.append(f"fProfileBusTrimDb={bus_trim:g}")
    if idle_calibration:
        lines.append(f"fIdleBoostDb={idle_calibration['boost_db']:g}")
        lines.append(f"fIdleBoostStartRPM={idle_calibration['start_rpm']:g}")
        lines.append(f"fIdleBoostEndRPM={idle_calibration['end_rpm']:g}")
    source_min, source_max, mapped = span
    physical_idle, physical_redline = physical_span
    #a donor bank that cannot reach the physical redline within the pitch ceiling is mapped onto it
    if mapped:
        warnings.append(
            f"{profile.identifier} tops out at {source_max:.0f} donor RPM, mapping the "
            f"{physical_idle:.0f}-{physical_redline:.0f} physical range onto it")
        lines.append(f"fSourceIdleRPM={source_min:g}")
        lines.append(f"fSourceRedlineRPM={source_max:g}")
        lines.append(f"fPhysicalIdleRPM={physical_idle:g}")
        lines.append(f"fPhysicalRedlineRPM={physical_redline:g}")
    for key in CARRIED_SETTINGS:
        if key in bank_gains:
            lines.append(f"{key}={bank_gains[key]:g}")
        elif key in profile.settings:
            lines.append(f"{key}={profile.settings[key]:g}")
    for name in SAMPLES:
        value = profile.samples.get(name)
        if not value:
            continue
        seconds = sample_durations.get(
            (profile.identifier, name), duration_of(entries[value]))
        #a lifecycle transient this long is a mis-mapped donor asset, not a start or shutdown
        if name in ("start", "shutdown") and seconds > max_lifecycle:
            warnings.append(
                f"{profile.identifier} sSample.{name} is {seconds:.1f}s, omitted as an implausible transient")
            continue
        runtime = sample_mapping.get((profile.identifier, name))
        lines.append(f"sSample.{name}={runtime or resolve(mapping, value, 0.0)}")
        if name in ("start", "shutdown"):
            lines.append(f"f{name.capitalize()}Seconds={seconds:.3f}")
    for bank in BANKS:
        nodes = profile.banks.get(bank, [])
        lines.append(f"{bank}.count={len(nodes)}")
        for index, node in enumerate(nodes):
            calibrated = node_gains.get((bank, round(node.rpm, 2)), 0.0)
            applied = round(gain + calibrated, 3) if bank.startswith("engine.") else 0.0
            speed = speeds.get((bank, round(node.rpm, 2)), 1.0)
            peak_limit = node_peak_limits.get((bank, round(node.rpm, 2)))
            reference = resolve(
                mapping, node.path, applied, speed, node.path in lowpass, peak_limit)
            lines.append(f"{bank}.{index}={node.rpm:g}|{reference}|{node.gain:g}")
    for group in SHOTS:
        shots = profile.one_shots.get(group, [])
        lines.append(f"{group}.count={len(shots)}")
        for index, shot in enumerate(shots):
            lines.append(f"{group}.{index}={resolve(mapping, shot.path, 0.0)}|{shot.gain:g}|{shot.weight:g}")
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--working-set", required=True, type=Path)
    parser.add_argument("--output-root", required=True, type=Path)
    parser.add_argument("--vehicle-config", type=Path,
                        default=Path(__file__).resolve().parents[2] / "config" / "NewVegasDrivables.ini")
    parser.add_argument("--bus-trim-db", type=float, default=-6.0)
    parser.add_argument("--trims-json", type=Path,
                        help="per-profile trims solved by check_levels.py, overrides --bus-trim-db")
    parser.add_argument("--calibration-json", type=Path,
                        default=Path(__file__).resolve().parents[1]
                        / "beamng_audio_inventory" / "runtime_calibrations.json",
                        help="measured donor-specific node and lifecycle corrections")
    parser.add_argument("--min-node-ratio", type=float, default=1.5,
                        help="minimum RPM ratio between adjacent nodes, thins dense donor banks")
    parser.add_argument("--keep-emergent-hf", action="store_true",
                        help="keep supercharger or turbo whine that only appears at the top of a bank")
    parser.add_argument("--bake-unreachable-gain", action="store_true",
                        help="apply each profile's unreachable gain to its staged engine loops")
    parser.add_argument("--max-lifecycle-seconds", type=float, default=30.0,
                        help="reject a start or shutdown sample longer than this")
    parser.add_argument("--preserved-sections", type=Path,
                        help="ini whose [AudioProfile.*] sections are emitted verbatim in place of "
                             "regeneration, for profiles authored by tooling this deployer cannot reproduce")
    parser.add_argument("--emit-only", action="store_true",
                        help="stage assets and write the prepared profile with a zero trim, for solving")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--force", action="store_true",
                        help="replace a staged file whose content differs from the manifest")
    arguments = parser.parse_args()

    working_set = arguments.working_set
    master = working_set / "NewVegasDrivablesAudio.fnv.ini"
    if not master.is_file():
        raise DeployError(f"no converted profile at {master}")
    manifest, outputs = load_manifest(working_set)
    profiles = parse_profiles(master)
    calibrations = load_calibrations(arguments.calibration_json)
    preserved_blocks, preserved_paths = preserved_sections(arguments.preserved_sections)
    unknown_calibrations = sorted(set(calibrations) - {profile.identifier for profile in profiles})
    if unknown_calibrations:
        raise DeployError(f"calibrations name absent profiles: {', '.join(unknown_calibrations)}")

    trims = {}
    residuals = {}
    if arguments.trims_json:
        solved = json.loads(arguments.trims_json.read_text(encoding="utf-8"))
        if solved.get("failures"):
            raise DeployError("level report lists failures, resolve them before deploying")
        for name, entry in solved.get("profiles", {}).items():
            trims[name] = float(entry["bus_trim_db"])
            residuals[name] = float(entry.get("unreachable_gain_db", 0.0))

    sections = vehicle_sections(arguments.vehicle_config) if arguments.vehicle_config.is_file() else {}
    bindings = audio_profile_bindings(arguments.vehicle_config) if arguments.vehicle_config.is_file() else {}
    rpm_ranges = drivetrain_rpm_ranges(arguments.vehicle_config) if arguments.vehicle_config.is_file() else {}

    identifiers = {profile.identifier.lower() for profile in profiles}
    identifiers.update(name.lower() for name in preserved_blocks)
    early_dangling = sorted(
        f"{section}={value}" for section, value in bindings.items() if value.lower() not in identifiers)
    if early_dangling:
        raise DeployError(
            f"vehicle bindings name profiles this working set does not contain: {', '.join(early_dangling)}")

    destination_dir = arguments.output_root / RUNTIME_SUBDIR
    report = {"copied": 0, "skipped": 0, "baked": 0}
    warnings = []
    hf_cache = {}
    trimmed = {}
    node_speeds = {}
    node_lowpass = {}
    node_gains = {}
    node_peak_limits = {}
    idle_calibrations = {}
    bank_gains = {}
    lifecycle_gains = {}
    lifecycle_peak_limits = {}
    source_spans = {}
    physical_spans = {}
    for profile in profiles:
        for relative in referenced_paths(profile):
            check_output_entry(outputs.get(relative), relative)
        drop_silent_nodes(profile, outputs, warnings)
        thin_banks(profile, arguments.min_node_ratio, warnings, working_set, hf_cache)
        #the span has to be captured before extension, it decides both the map and the reach
        low, high = source_rpm_span(profile)
        pitch_max = profile.settings.get("fPitchMaximum", 1.35)
        section = sections.get(profile.form.lower(), "")
        physical_idle, physical_redline = rpm_ranges.get(
            section, (PHYSICAL_IDLE_RPM, PHYSICAL_REDLINE_RPM))
        physical_spans[profile.identifier] = (physical_idle, physical_redline)
        calibration = calibrations.get(profile.identifier, {})
        idle_calibrations[profile.identifier] = calibrated_idle(
            profile, calibration, physical_idle)
        bank_gains[profile.identifier] = calibrated_bank_gains(profile, calibration)
        lifecycle_gains[profile.identifier] = {
            name: calibrated_lifecycle_gain(profile, calibration, name)
            for name in ("start", "shutdown")
        }
        lifecycle_peak_limits[profile.identifier] = {
            name: calibrated_lifecycle_peak_limit(profile, calibration, name)
            for name in ("start", "shutdown")
        }
        mapped = high > 0 and high * pitch_max < physical_redline
        source_spans[profile.identifier] = (low, high, mapped)
        limiter_rpm = physical_redline * (LIMITER_RPM / PHYSICAL_REDLINE_RPM)
        needed = high * (limiter_rpm / physical_redline) if mapped else limiter_rpm
        node_speeds[profile.identifier] = extend_banks(profile, needed, warnings)
        node_gains[profile.identifier] = calibrated_node_gains(
            profile, calibrations.get(profile.identifier, {}))
        node_peak_limits[profile.identifier] = calibrated_node_peak_limits(
            profile, calibrations.get(profile.identifier, {}))
    mapping = {}
    sample_mapping = {}
    sample_durations = {}
    staged = {}
    profile_gain = {}
    entries = {}
    wanted = set()
    for profile in profiles:
        for relative in referenced_paths(profile):
            entry = outputs.get(relative)
            check_output_entry(entry, relative)
            entries[relative] = entry
            #lifecycle samples are judged after trimming, the declared duration cannot be trusted
            wanted.add(relative)
    #a profile that cannot reach its solved level at runtime carries the remainder in its samples
    for profile in profiles:
        #the solve pass must measure unbaked assets, otherwise the next bake would not compose
        gain = (residuals.get(profile.identifier, 0.0)
                if arguments.bake_unreachable_gain and not arguments.emit_only else 0.0)
        room = bakeable_gain(profile, outputs, wanted)
        if gain > room:
            warnings.append(
                f"{profile.identifier} wants {gain:.2f} dB baked but its samples only hold "
                f"{room:.2f} dB, the remaining {gain - room:.2f} dB needs a louder re-render")
            gain = room
        engine_set = engine_paths(profile)
        speeds = node_speeds.get(profile.identifier, {})
        filtered = set()
        if not arguments.keep_emergent_hf:
            for bank in profile.banks:
                found = emergent_hf_nodes(profile, bank, working_set, hf_cache)
                if found:
                    warnings.append(f"{profile.identifier} {bank}: {len(found)} node(s) carry a "
                                    f"rotating-component whine, rolled off above "
                                    f"{LOWPASS_START_HZ / 1000:.0f} kHz")
                filtered |= found
        node_lowpass[profile.identifier] = filtered
        for bank, nodes in profile.banks.items():
            for node in nodes:
                if node.path not in wanted:
                    continue
                #only engine loops carry baked gain, exhaust and transients stay as converted
                calibrated = node_gains[profile.identifier].get((bank, round(node.rpm, 2)), 0.0)
                applied = gain + calibrated if node.path in engine_set else 0.0
                speed = speeds.get((bank, round(node.rpm, 2)), 1.0)
                cut = node.path in filtered
                peak_limit = node_peak_limits[profile.identifier].get(
                    (bank, round(node.rpm, 2)))
                limit_key = round(peak_limit, 3) if peak_limit is not None else None
                key = (node.path, round(applied, 3), round(speed, 4), cut, False, limit_key)
                if key in mapping:
                    continue
                mapping[key] = runtime_path(
                    stage_file(working_set, destination_dir, node.path, entries[node.path],
                               arguments.dry_run, arguments.force, report, applied, staged, speed, cut,
                               peak_limit_dbfs=peak_limit))
        lifecycle = lifecycle_paths(profile)
        for relative in referenced_paths(profile):
            if relative not in wanted:
                continue
            #lifecycle one-shots get their padding trimmed, several donors declare a bogus length
            cut_tail = relative in lifecycle
            startup = None
            start_calibration = calibrations.get(profile.identifier, {}).get("start")
            lifecycle_name = "start" if relative == profile.samples.get("start") else (
                "shutdown" if relative == profile.samples.get("shutdown") else None)
            if relative == profile.samples.get("start") and start_calibration:
                try:
                    blend_bank = start_calibration["blend_bank"]
                    blend_rpm = round(float(start_calibration["blend_rpm"]), 2)
                    blend_node = next(
                        node for node in profile.banks.get(blend_bank, [])
                        if round(node.rpm, 2) == blend_rpm)
                    startup = {
                        "blend_path": blend_node.path,
                        "blend_entry": entries[blend_node.path],
                        "blend_gain_db": float(start_calibration["blend_gain_db"]),
                        "duration_seconds": float(start_calibration["duration_seconds"]),
                        "blend_start_seconds": float(start_calibration["blend_start_seconds"]),
                    }
                    lifecycle_gain = lifecycle_gains[profile.identifier]["start"]
                except (KeyError, StopIteration, TypeError, ValueError) as error:
                    raise DeployError(
                        f"{profile.identifier} has an invalid startup calibration") from error
                cut_tail = False
            elif lifecycle_name:
                lifecycle_gain = lifecycle_gains[profile.identifier][lifecycle_name]
            else:
                lifecycle_gain = 0.0
            peak_limit = lifecycle_peak_limits[profile.identifier].get(lifecycle_name)
            limit_key = round(peak_limit, 3) if peak_limit is not None else None
            key = (relative, round(lifecycle_gain, 3), 1.0, False, cut_tail, limit_key)
            if key in mapping:
                if lifecycle_name:
                    sample_mapping[(profile.identifier, lifecycle_name)] = mapping[key]
                    sample_durations[(profile.identifier, lifecycle_name)] = trimmed.get(
                        relative, duration_of(entries[relative]))
                continue
            mapping[key] = runtime_path(
                stage_file(working_set, destination_dir, relative, entries[relative],
                           arguments.dry_run, arguments.force, report, lifecycle_gain, staged,
                           1.0, False, cut_tail, trimmed, startup, peak_limit))
            if lifecycle_name:
                sample_mapping[(profile.identifier, lifecycle_name)] = mapping[key]
                sample_durations[(profile.identifier, lifecycle_name)] = trimmed.get(
                    relative, duration_of(entries[relative]))
        profile_gain[profile.identifier] = gain
    deployed = list(profiles)
    deployed = [profile for profile in deployed if profile.identifier not in preserved_blocks]
    for path in sorted(preserved_paths):
        if not (arguments.output_root / Path(*PureWindowsPath(path).parts[1:])).is_file():
            warnings.append(f"preserved sections reference missing file {path}")

    lines = [
        ";generated, do not edit by hand",
        "",
    ]
    provenance = []
    for profile in deployed:
        section = sections.get(profile.form.lower(), "")
        trim = 0.0 if arguments.emit_only else trims.get(profile.identifier, arguments.bus_trim_db)
        residual = residuals.get(profile.identifier, 0.0)
        if residual > 0.01 and not arguments.bake_unreachable_gain:
            warnings.append(
                f"{profile.identifier} still wants {residual:.2f} dB that the runtime cannot apply, "
                "the samples themselves must carry it")
        elif profile_gain[profile.identifier] > 0.01:
            warnings.append(
                f"{profile.identifier} carries {profile_gain[profile.identifier]:.2f} dB "
                "baked into its staged samples")
        lines.extend(emit_profile(profile, mapping, entries, trim, section,
                                  arguments.max_lifecycle_seconds, warnings,
                                  profile_gain[profile.identifier],
                                  node_gains[profile.identifier],
                                  node_peak_limits[profile.identifier],
                                  node_speeds.get(profile.identifier, {}),
                                  source_spans[profile.identifier],
                                  physical_spans[profile.identifier],
                                  node_lowpass.get(profile.identifier, set()),
                                  idle_calibrations[profile.identifier],
                                  bank_gains[profile.identifier], sample_mapping,
                                  sample_durations))
        lines.append("")
        provenance.append({
            "profile": profile.identifier,
            "bus_trim_db": trim,
            "vehicle_section": section,
            "source_form": profile.form,
            "baked_gain_db": round(profile_gain[profile.identifier], 2),
            "calibrated_nodes": {
                f"{bank}@{rpm:g}": round(value, 2)
                for (bank, rpm), value in sorted(node_gains[profile.identifier].items())
            },
            "calibrated_node_peak_limits": {
                f"{bank}@{rpm:g}": round(value, 2)
                for (bank, rpm), value in sorted(
                    node_peak_limits[profile.identifier].items())
            },
            "calibrated_lifecycle_peak_limits": {
                name: round(value, 2)
                for name, value in lifecycle_peak_limits[profile.identifier].items()
                if value is not None
            },
            "calibrated_start": bool(calibrations.get(profile.identifier, {}).get("start")),
            "calibrated_shutdown": bool(calibrations.get(profile.identifier, {}).get("shutdown")),
            "calibrated_idle": idle_calibrations[profile.identifier],
            "calibrated_bank_gains": {
                key: round(value, 3)
                for key, value in sorted(bank_gains[profile.identifier].items())
            },
            "referenced_files": sorted({name for key, name in mapping.items()
                                        if key[0] in set(referenced_paths(profile))}),
        })
    for name in sorted(preserved_blocks):
        lines.append(preserved_blocks[name])
    text = "\n".join(lines)

    config_dir = arguments.output_root / "config"
    ini_path = config_dir / "NewVegasDrivablesAudio.ini"
    if not arguments.dry_run:
        config_dir.mkdir(parents=True, exist_ok=True)
        ini_path.write_text(text, encoding="utf-8", newline="\n")
        validated = parse_profiles(ini_path, runtime=True)
    else:
        #the working set stays read-only, even for the preview parse
        with tempfile.TemporaryDirectory() as scratch_dir:
            scratch = Path(scratch_dir) / "NewVegasDrivablesAudio.ini"
            scratch.write_text(text, encoding="utf-8", newline="\n")
            validated = parse_profiles(scratch, runtime=True)

    identifiers = {profile.identifier.lower() for profile in validated}
    unbound = sorted(identifiers - {value.lower() for value in bindings.values()})
    dangling = sorted(
        f"{section}={value}" for section, value in bindings.items() if value.lower() not in identifiers)

    deployment = {
        "schema_version": 1,
        "source_working_set": str(working_set),
        "source_manifest": manifest.get("converted_profile"),
        "runtime_calibration": str(arguments.calibration_json) if calibrations else None,
        "output_root": str(arguments.output_root),
        "runtime_directory": str(RUNTIME_PREFIX),
        "default_bus_trim_db": arguments.bus_trim_db,
        "solved_bus_trims": trims,
        "files_copied": report["copied"],
        "files_already_current": report["skipped"],
        "warnings": warnings,
        "staged_sha256": staged,
        "profiles": provenance,
        "preserved_profiles": sorted(preserved_blocks),
        "unbound_profiles": unbound,
        "dangling_bindings": dangling,
    }
    if not arguments.dry_run:
        (config_dir / "NewVegasDrivablesAudio.deployment.json").write_text(
            json.dumps(deployment, indent=2) + "\n", encoding="utf-8")

    stale = []
    if destination_dir.is_dir():
        wanted = set(mapping.values()) | preserved_paths
        for existing in sorted(destination_dir.iterdir()):
            if str(RUNTIME_PREFIX / existing.name) not in wanted:
                stale.append(existing.name)

    print(f"profiles: {len(validated)}")
    print(f"files referenced: {len(mapping)} copied {report['copied']} "
          f"baked {report['baked']} already current {report['skipped']}")
    print(f"runtime ini: {ini_path}{' (dry run, not written)' if arguments.dry_run else ''}")
    for warning in warnings:
        print(f"warning: {warning}")
    if unbound:
        print(f"profiles with no sAudioProfile binding: {', '.join(unbound)}")
    if dangling:
        print(f"bindings with no deployed profile: {', '.join(dangling)}")
    if stale:
        print(f"stale files already staged and no longer referenced: {len(stale)}")
    if dangling:
        raise DeployError(f"vehicle bindings name profiles that were not deployed: {', '.join(dangling)}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (DeployError, ProfileError) as error:
        print(f"deploy failed: {error}", file=sys.stderr)
        sys.exit(2)
