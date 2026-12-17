import configparser
import math
from dataclasses import dataclass, field
from pathlib import Path, PurePosixPath, PureWindowsPath


MAX_NODES = 32
RUNTIME_PREFIX = "data\\sound\\"


class ProfileError(ValueError):
    """Validation failure carrying the stable reason code shared with the C++ parser."""

    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


def _fail(code, message):
    raise ProfileError(code, message)


@dataclass(frozen=True)
class RpmNode:
    rpm: float
    path: str
    gain: float = 1.0


@dataclass(frozen=True)
class OneShot:
    path: str
    gain: float = 1.0
    weight: float = 1.0


@dataclass
class AudioProfile:
    identifier: str
    form: str
    banks: dict[str, list[RpmNode]] = field(default_factory=dict)
    samples: dict[str, str] = field(default_factory=dict)
    one_shots: dict[str, list[OneShot]] = field(default_factory=dict)
    settings: dict[str, float] = field(default_factory=dict)

    def optional_sample(self, name):
        if self.samples.get(name):
            return self.samples[name]
        group = self.one_shots.get(name, [])
        return group[0].path if group else None


@dataclass
class MixerState:
    voices: list[object] = field(default_factory=list)
    one_shots: list[object] = field(default_factory=list)
    shift_elapsed: float = 0.0
    shift_duration: float = 0.0

    def teardown(self, stop):
        for voice in self.voices + self.one_shots:
            stop(voice)
        self.voices.clear()
        self.one_shots.clear()
        self.shift_elapsed = 0.0
        self.shift_duration = 0.0


def check_runtime_path(value):
    """Return the failure code for a deployed runtime path, or None when it is acceptable.

    The check order matches CheckRuntimePath in audio/VehicleAudioProfile.cpp so both
    parsers agree on which single code a golden-corpus file produces.
    """
    if not value:
        return "path-empty"
    if "/" in value:
        return "path-forward-slash"
    if value.startswith("\\") or (len(value) > 1 and value[1] == ":"):
        return "path-absolute"
    if ".." in PureWindowsPath(value).parts:
        return "path-escape"
    if not value.lower().startswith(RUNTIME_PREFIX):
        return "path-not-data-sound"
    if not value.lower().endswith(".wav"):
        return "path-not-wav"
    if len(value) >= 200:
        return "path-too-long"
    return None


def _safe_relative_path(value, runtime=False):
    if runtime:
        code = check_runtime_path(value)
        if code:
            _fail(code, f"runtime sample path rejected as {code}: {value}")
        return value
    path = PurePosixPath(value.replace("\\", "/"))
    if path.is_absolute() or ".." in path.parts:
        _fail("path-escape", f"sample path must be relative and contained: {value}")
    return path.as_posix()


def validate_nodes(nodes, name):
    if not nodes:
        return
    previous = None
    for node in nodes:
        if not math.isfinite(node.rpm) or node.rpm <= 0:
            _fail("rpm-invalid", f"{name} has invalid RPM: {node.rpm}")
        if previous is not None and node.rpm <= previous:
            duplicate = node.rpm == previous
            reason = "duplicate" if duplicate else "unsorted"
            _fail("rpm-duplicate" if duplicate else "rpm-unsorted",
                  f"{name} has {reason} RPM node {node.rpm}")
        previous = node.rpm


def select_nodes(nodes, rpm):
    if not nodes:
        raise ValueError("cannot select from an empty RPM bank")
    if rpm <= nodes[0].rpm:
        return nodes[0], nodes[0], 0.0
    if rpm >= nodes[-1].rpm:
        return nodes[-1], nodes[-1], 0.0
    for index in range(1, len(nodes)):
        upper = nodes[index]
        if rpm <= upper.rpm:
            lower = nodes[index - 1]
            blend = (rpm - lower.rpm) / (upper.rpm - lower.rpm)
            return lower, upper, blend
    raise AssertionError("unreachable RPM selection")


def pitch_ratio(current_rpm, reference_rpm, minimum=0.5, maximum=2.0):
    if reference_rpm <= 0 or minimum <= 0 or maximum < minimum:
        raise ValueError("invalid pitch-ratio inputs")
    return min(max(current_rpm / reference_rpm, minimum), maximum)


def curve_weight(curve, value):
    value = min(max(value, 0.0), 1.0)
    return math.sqrt(value) if curve == "equal-power" else value


def load_bank_blend(load, has_off_load, has_on_load, curve="linear"):
    if not has_off_load and not has_on_load:
        return 0.0, 0.0
    if not has_off_load:
        return 0.0, 1.0
    if not has_on_load:
        return 1.0, 0.0
    value = min(max(load, 0.0), 1.0)
    return curve_weight(curve, 1.0 - value), curve_weight(curve, value)


def compute_load(throttle, torque_normalized, clutch):
    commanded = min(max(abs(throttle), 0.0), 1.0)
    delivered = min(max(torque_normalized, 0.0), 1.0) * min(max(clutch, 0.0), 1.0)
    return min(max(0.6 * commanded + 0.4 * delivered, 0.0), 1.0)


def shift_attenuation(elapsed, duration, minimum_gain=0.55, attack_fraction=0.15, release_fraction=0.45):
    if duration <= 0 or elapsed < 0 or elapsed >= duration:
        return 1.0
    if not 0 <= minimum_gain <= 1:
        raise ValueError("minimum shift gain must be between zero and one")
    attack = duration * attack_fraction
    release = duration * release_fraction
    release_start = duration - release
    if attack > 0 and elapsed < attack:
        return 1.0 + (minimum_gain - 1.0) * (elapsed / attack)
    if release > 0 and elapsed > release_start:
        return minimum_gain + (1.0 - minimum_gain) * ((elapsed - release_start) / release)
    return minimum_gain


def _parse_float(value, code, label):
    try:
        number = float(value)
    except (TypeError, ValueError):
        _fail(code, f"{label} is not a number: {value}")
    if not math.isfinite(number):
        _fail(code, f"{label} is not finite: {value}")
    return number


def _parse_node(value, label, runtime=False):
    parts = [item.strip() for item in value.split("|")]
    if len(parts) not in (2, 3):
        _fail("bad-node-format", f"{label} must be rpm|path or rpm|path|gain")
    rpm = _parse_float(parts[0], "rpm-invalid", label)
    path = _safe_relative_path(parts[1], runtime)
    gain = _parse_float(parts[2], "gain-invalid", label) if len(parts) == 3 else 1.0
    if gain < 0:
        _fail("gain-invalid", f"{label} has invalid gain")
    return RpmNode(rpm, path, gain)


def _parse_one_shot(value, label, runtime=False):
    parts = [item.strip() for item in value.split("|")]
    if len(parts) not in (1, 2, 3):
        _fail("bad-oneshot-format", f"{label} must be path, path|gain or path|gain|weight")
    path = _safe_relative_path(parts[0], runtime)
    gain = _parse_float(parts[1], "gain-invalid", label) if len(parts) >= 2 else 1.0
    weight = _parse_float(parts[2], "weight-invalid", label) if len(parts) >= 3 else 1.0
    if gain < 0:
        _fail("gain-invalid", f"{label} has invalid gain")
    if weight <= 0:
        _fail("weight-invalid", f"{label} has invalid weight")
    return OneShot(path, gain, weight)


def _read_parser(path):
    parser = configparser.ConfigParser(interpolation=None, strict=True)
    parser.optionxform = str
    try:
        with Path(path).open(encoding="utf-8") as stream:
            parser.read_file(stream)
    except configparser.DuplicateOptionError as error:
        _fail("duplicate-key", str(error))
    except configparser.DuplicateSectionError as error:
        _fail("duplicate-id", str(error))
    return parser


def _group_values(section, values, prefix, limit):
    count_key = prefix + ".count"
    raw = values.get(count_key, "0")
    try:
        count = int(raw)
    except (TypeError, ValueError):
        _fail("bad-count", f"{section}.{count_key} is not an integer: {raw}")
    if count < 0:
        _fail("bad-count", f"{section}.{count_key} is negative")
    if count > limit:
        _fail("too-many-nodes", f"{section}.{count_key} exceeds the {limit} node bound")
    entries = []
    for index in range(count):
        key = f"{prefix}.{index}"
        if key not in values:
            _fail("missing-node", f"{section} is missing {key}")
        entries.append((key, values[key]))
    unexpected = [
        key for key in values
        if key.startswith(prefix + ".")
        and key != count_key
        and key[len(prefix) + 1:].isdigit()
        and int(key[len(prefix) + 1:]) >= count
    ]
    if unexpected:
        _fail("extra-node", f"{section} has node keys beyond {count_key}: {unexpected}")
    return entries


def parse_profiles(path, require_files=False, runtime=False):
    path = Path(path)
    parser = _read_parser(path)
    profiles = []
    seen_forms = set()
    seen_identifiers = set()
    for section in parser.sections():
        if not section.startswith("AudioProfile."):
            continue
        identifier = section[len("AudioProfile."):]
        values = parser[section]
        form = values.get("sForm", "").strip()
        if not identifier:
            _fail("bad-section", f"{section} requires an identifier")
        if identifier.lower() in seen_identifiers:
            _fail("duplicate-id", f"duplicate profile identifier: {identifier}")
        seen_identifiers.add(identifier.lower())
        if not runtime:
            if not form:
                _fail("bad-section", f"{section} requires an identifier and sForm")
            if form.lower() in seen_forms:
                _fail("duplicate-assignment", f"duplicate vehicle-to-profile assignment: {form}")
            seen_forms.add(form.lower())
        profile = AudioProfile(identifier, form)
        for bank_name in ("engine.off", "engine.on", "exhaust.off", "exhaust.on", "transmission", "chain"):
            nodes = [
                _parse_node(value, f"{section}.{key}", runtime)
                for key, value in _group_values(section, values, bank_name, MAX_NODES)
            ]
            validate_nodes(nodes, f"{section}.{bank_name}")
            if nodes:
                profile.banks[bank_name] = nodes
        for group_name in ("start", "shutdown", "limiter", "upshift", "downshift", "reversal", "turboRelease", "backfire"):
            group = [
                _parse_one_shot(value, f"{section}.{key}", runtime)
                for key, value in _group_values(section, values, group_name, MAX_NODES)
            ]
            if group:
                profile.one_shots[group_name] = group
        for key, value in values.items():
            if key.startswith("sSample.") and value.strip():
                profile.samples[key[len("sSample."):]] = _safe_relative_path(value.strip(), runtime)
            elif key.startswith("f"):
                profile.settings[key] = _parse_float(value, "setting-not-finite", f"{section}.{key}")
            elif key.startswith("s") and not key.startswith("sSample."):
                #string policy keys drive the runtime model, dropping them silently mis-models it
                profile.settings[key] = value.strip()
        if not profile.banks.get("engine.on") and not profile.banks.get("engine.off"):
            _fail("no-engine-bank", f"{section} requires at least one engine load bank")
        if runtime:
            minimum = profile.settings.get("fPitchMinimum", 0.75)
            maximum = profile.settings.get("fPitchMaximum", 1.35)
            if minimum <= 0 or maximum < minimum:
                _fail("pitch-bounds-invalid", f"{section} has invalid pitch bounds")
            shift_gain = profile.settings.get("fShiftMinimumGain", 0.55)
            if not 0 <= shift_gain <= 1:
                _fail("shift-gain-invalid", f"{section} has an invalid shift minimum gain")
            shift_attack = profile.settings.get("fShiftAttackFraction", 0.15)
            shift_release = profile.settings.get("fShiftReleaseFraction", 0.45)
            if (not 0 < shift_attack <= 1 or not 0 < shift_release <= 1
                    or shift_attack + shift_release > 1):
                _fail("shift-envelope-invalid", f"{section} has an invalid shift envelope")
            glide_start = profile.settings.get("fShiftRpmGlideStartFraction", 0.10)
            glide_end = profile.settings.get("fShiftRpmGlideEndFraction", 0.80)
            if (not 0 <= glide_start <= 0.5 or not 0.2 <= glide_end <= 0.85
                    or glide_end - glide_start < 0.2):
                _fail("shift-glide-invalid", f"{section} has an invalid shift glide")
            fade_scale = profile.settings.get("fShiftNodeFadeScale", 0.45)
            if not 0.2 <= fade_scale <= 0.8:
                _fail("shift-fade-scale-invalid", f"{section} has an invalid shift fade scale")
            blend = values.get("sNodeBlend", "crossfade").strip().lower()
            if blend not in ("switch", "crossfade"):
                _fail("node-blend-invalid", f"{section}.sNodeBlend must be switch or crossfade: {blend}")
            fraction = profile.settings.get("fNodeSwitchFraction", 0)
            if fraction and (blend != "switch" or not .5 < fraction < 1):
                _fail("node-switch-fraction-invalid", f"{section}.fNodeSwitchFraction requires switch mode and a value in (0.5, 1)")
            for width_key in ("fCrossfadeWidth", "fLoadCrossfadeWidth"):
                width = profile.settings.get(width_key, 1.0)
                if not 0 < width <= 1:
                    _fail("crossfade-width-invalid", f"{section}.{width_key} must be within (0, 1]")
            map_keys = ("fSourceIdleRPM", "fSourceRedlineRPM", "fPhysicalIdleRPM", "fPhysicalRedlineRPM")
            present = [key for key in map_keys if profile.settings.get(key, 0) > 0]
            rise, start, end = (profile.settings.get(k, 0) for k in ("fPitchRise", "fPitchRiseStartRPM", "fPitchRiseEndRPM"))
            if not 0 <= rise <= .5 or min(start, end) < 0 or (rise and start >= end):
                _fail("pitch-rise-invalid", f"{section}.fPitchRise needs an ordered RPM range and a rise in [0, 0.5]")
            lift = profile.settings.get("fMidrangeLift", 0)
            if not 0 <= lift <= .2 or (lift and not present):
                _fail("midrange-lift-invalid", f"{section}.fMidrangeLift requires an RPM map and a value in [0, 0.2]")
            if present and len(present) != len(map_keys):
                _fail("rpm-map-incomplete", f"{section} has a partial source-RPM map: {present}")
            if present and (profile.settings["fSourceRedlineRPM"] <= profile.settings["fSourceIdleRPM"]
                            or profile.settings["fPhysicalRedlineRPM"] <= profile.settings["fPhysicalIdleRPM"]):
                _fail("rpm-map-incomplete", f"{section} has a non-increasing source-RPM map")
        if require_files:
            referenced = [node.path for nodes in profile.banks.values() for node in nodes]
            referenced.extend(profile.samples.values())
            referenced.extend(sample.path for group in profile.one_shots.values() for sample in group)
            for relative in referenced:
                if not (path.parent / relative).is_file():
                    raise FileNotFoundError(f"{section} references missing file: {relative}")
        profiles.append(profile)
    if not profiles:
        _fail("no-profiles", "profile file contains no AudioProfile sections")
    return profiles


def profiles_by_form(profiles):
    return {profile.form.lower(): profile for profile in profiles}
