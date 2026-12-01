#!/usr/bin/env python3
"""Layer the existing HAP hoof impacts with local New Vegas surface textures."""
import argparse
from array import array
import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys
import wave

from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
RATE = 44100
MEMBERS = {
    "hard": (
        "sound/fx/fst/conc_broken/jump/fst_brkn_conc_jump_01.wav",
        "sound/fx/fst/conc_solid/land/fst_conc_solid_land_01.wav",
    ),
    "soil": (
        "sound/fx/fst/grass/jump/fst_grass_jump_01.wav",
        "sound/fx/fst/dirt/land/fst_dirt_land_01.wav",
    ),
    "sand": (
        "sound/fx/fst/gravel/walk/left/fst_gravel_walk_01.wav",
        "sound/fx/fst/gravel/land/fst_gravel_land_01.wav",
    ),
    "wood": (
        "sound/fx/fst/wood/jump/fst_wood_jump_01.wav",
        "sound/fx/fst/wood/land/fst_wood_land_01.wav",
    ),
    "metal": (
        "sound/fx/fst/metal_solid/jump/fst_metal_solid_jump_01.wav",
        "sound/fx/fst/metal_solid/land/fst_metal_solid_land_01.wav",
    ),
}


def decode(raw):
    result = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", "pipe:0", "-f", "f32le",
         "-ar", str(RATE), "-ac", "1", "pipe:1"],
        input=raw, capture_output=True, check=True,
    )
    samples = array("f")
    samples.frombytes(result.stdout)
    if sys.byteorder != "little":
        samples.byteswap()
    if not samples or not all(math.isfinite(x) for x in samples):
        raise ValueError("invalid source samples")
    return samples


def render(base, texture, landing):
    rms = math.sqrt(sum(x*x for x in texture) / len(texture))
    if rms < 0.00001:
        raise ValueError("silent surface texture")
    texture_gain = min(0.115 / rms, 3.0)
    delays = [(0, texture_gain)]
    if landing:
        delays.append((round(0.09 * RATE), texture_gain * 0.4))
    count = max(len(base), len(texture) + delays[-1][0])
    samples = [0.0] * count
    for i, value in enumerate(base):
        samples[i] += value * 0.8
    for delay, gain in delays:
        for i, value in enumerate(texture):
            samples[i + delay] += value * gain
    peak = max(abs(value) for value in samples)
    gain = min(1.0, 0.88 / peak) if peak else 1.0
    fade_in, fade_out = round(0.002 * RATE), round(0.01 * RATE)
    for i in range(count):
        envelope = min(1.0, i / fade_in, (count - 1 - i) / fade_out)
        samples[i] *= gain * envelope
    return samples, texture_gain


def write_wave(path, samples):
    path.parent.mkdir(parents=True, exist_ok=True)
    pcm = array("h", (round(max(-1, min(1, x)) * 32767) for x in samples))
    if sys.byteorder != "little":
        pcm.byteswap()
    with wave.open(str(path), "wb") as output:
        output.setnchannels(1)
        output.setsampwidth(2)
        output.setframerate(RATE)
        output.writeframes(pcm.tobytes())
    with wave.open(str(path), "rb") as output:
        assert (output.getnchannels(), output.getsampwidth(), output.getframerate()) == (1, 2, RATE)
        assert output.getnframes() == len(samples)


def main():
    default_archive = Path(
        "D:/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Sound.bsa"
        if sys.platform == "win32" else
        "/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Sound.bsa"
    )
    parser = argparse.ArgumentParser()
    parser.add_argument("--archive", type=Path, default=default_archive)
    parser.add_argument("--output", type=Path, default=ROOT / "mod/sound/fx/drivables/hap_horse/jump")
    args = parser.parse_args()
    archive = BSAReader(str(args.archive))
    records = []
    for bank, members in MEMBERS.items():
        for index, cue in enumerate(("takeoff", "landing")):
            base_path = ROOT / "mod/sound/fx/drivables/hap_horse/jump" / f"{cue}.wav"
            base_bytes = base_path.read_bytes()
            raw = archive.extract(members[index])
            if not raw:
                raise FileNotFoundError(members[index])
            samples, texture_gain = render(decode(base_bytes), decode(raw), index == 1)
            output = args.output / bank / f"{cue}.wav"
            write_wave(output, samples)
            records.append({
                "file": f"{bank}/{cue}.wav",
                "sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
                "seconds": len(samples) / RATE,
                "peak": max(abs(value) for value in samples),
                "base": str(base_path.relative_to(ROOT)).replace("\\", "/"),
                "base_sha256": hashlib.sha256(base_bytes).hexdigest(),
                "texture": members[index],
                "texture_sha256": hashlib.sha256(raw).hexdigest(),
                "texture_gain": texture_gain,
            })
    manifest = {
        "version": 1, "sample_rate": RATE, "channels": 1, "sample_bits": 16,
        "provenance": "Local New Vegas surface textures mixed with the existing HAP hoof impact assets.",
        "sand_bank": "Authored from gravel textures; no native sand jump or landing clip exists in this archive.",
        "files": records,
    }
    (args.output / "surface_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Generated and verified {len(records)} mono PCM surface impact cues.")


if __name__ == "__main__":
    main()
