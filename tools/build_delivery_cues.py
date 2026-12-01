"""Make short delivery cues from the installed vehicle recordings."""
import argparse
import hashlib
import json
import math
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

ROOT = Path(__file__).resolve().parents[1]
SOUNDS = ROOT / "mod/sound/fx/drivables"
RATE = 44100
HORNS = ("buggy", "hotrod", "motorcycle", "rustycar", "buggy736", "corvega",
    "truck", "highwayman", "golfcart", "shuriken", "scrambler", "hovercraft")
FALLBACKS = {
    "rotor": ("vertibird/rotor_idle_lp.wav", 1.5),
    "plane": ("smallplane/idle_lp.wav", 1.3),
    "b29": ("b29/idle_lp.wav", 1.5),
    "alien": ("alien_craft/theremin/stage1_lp.wav", 1.3),
    "horse": ("hap_horse/reactions/nicker.wav", 3.0),
    "pogo": ("pogo/jump/jump_01.wav", 1.0),
    "hopper": ("hopper/landing_01.wav", 1.0),
    "wheelchair": ("wheelchair/start.wav", 1.0),
    "skateboard": ("skateboard/start/01_start_asphalt_a.wav", 1.0),
    "engine": ("hotrod/ignition.wav", 1.3),
}


def read(path):
    rate, samples = wavfile.read(path)
    scale = float(np.iinfo(samples.dtype).max) if np.issubdtype(samples.dtype, np.integer) else 1.0
    samples = samples.astype(np.float64) / scale
    if samples.ndim == 2:
        samples = samples.mean(axis=1)
    if rate != RATE:
        divisor = math.gcd(rate, RATE)
        samples = resample_poly(samples, RATE // divisor, rate // divisor)
    audible = np.flatnonzero(np.abs(samples) > .003)
    if not len(audible):
        raise ValueError(f"silent source: {path}")
    return samples[max(0, audible[0] - int(.01 * RATE)):]


def fade(samples, attack=.015, release=.04):
    samples = samples.copy()
    a, b = min(len(samples), int(attack * RATE)), min(len(samples), int(release * RATE))
    samples[:a] *= np.linspace(0, 1, a)
    samples[-b:] *= np.linspace(1, 0, b)
    return samples


def build(output):
    output.mkdir(parents=True, exist_ok=True)
    specs = {name: (f"{name}/horn_loop.wav", .20, True) for name in HORNS}
    specs.update(bicycle=("bicycle/bell.wav", .35, True), pershing=("pershing/siren.wav", .35, True))
    specs.update({name: (path, length, False) for name, (path, length) in FALLBACKS.items()})
    report = []
    for name, (relative, length, twice) in specs.items():
        source = SOUNDS / relative
        samples = read(source)
        if twice and name in HORNS:
            samples = np.tile(samples, math.ceil(length * RATE / len(samples)))
        samples = fade(samples[:int(length * RATE)], .01 if twice else .05, .025 if twice else .12)
        gap = int(.14 * RATE)
        if twice:
            samples = np.concatenate((samples, np.zeros(gap), samples))
        peak = np.abs(samples).max()
        samples *= min(1.0, .85 / peak)
        samples = np.concatenate((np.zeros(int(.12 * RATE)), samples, np.zeros(int(.05 * RATE))))
        path = output / (name + ".wav")
        wavfile.write(path, RATE, np.round(samples * 32767).astype(np.int16))
        report.append({"cue": name, "source": str(source.relative_to(ROOT)),
            "source_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
            "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
            "seconds": len(samples) / RATE, "pulses": 2 if twice else 1,
            "peak": float(np.abs(samples).max())})
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, default=SOUNDS / "delivery")
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    report = build(args.output)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + "\n")
    print(f"built {len(report)} delivery cues")
