#!/usr/bin/env python3
"""Horse water cues from the local New Vegas archive: wading hoof steps and a swim loop."""
import argparse
from array import array
import hashlib
import json
import math
from pathlib import Path
import random
import subprocess
import sys
import wave

from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
RATE = 44100
STEPS = [f"sound/fx/fst/water/walk/{side}/fst_water_walk_{index:02d}.wav"
         for index, side in ((1, "left"), (2, "left"), (3, "left"), (4, "right"), (5, "right"), (6, "right"))]
LAPPING = "sound/fx/amb/amb_waterlapping_lp.ogg"
STROKES = [f"sound/fx/npc/human/swim/npc_human_swim_{index:02d}.wav" for index in range(1, 8)]
LOOP_SECONDS = 8.0
STROKE_SPACING = 0.9
STROKE_RATE = 0.78
STEP_SECONDS = 0.7
STEP_PEAK = 0.16
LOOP_PEAK = 0.3


def decode(raw, rate_scale=1.0):
    filters = ["-af", f"asetrate={RATE * rate_scale:.0f},aresample={RATE}"] if rate_scale != 1.0 else []
    result = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", "pipe:0", *filters, "-f", "f32le",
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


def rms(samples):
    return math.sqrt(sum(x * x for x in samples) / len(samples))


def normalise(samples, peak_target):
    peak = max(abs(x) for x in samples)
    gain = peak_target / peak if peak else 1.0
    return [x * gain for x in samples]


def step(samples):
    #the shipped dry hoof step peaks near 0.12, a wet plant sits a little above it
    out = normalise(list(samples[:round(STEP_SECONDS * RATE)]), STEP_PEAK)
    fade_in, fade_out = round(0.004 * RATE), round(0.12 * RATE)
    for i in range(len(out)):
        out[i] *= min(1.0, i / fade_in, (len(out) - 1 - i) / fade_out)
    return out


def swim_loop(lapping, strokes):
    count = round(LOOP_SECONDS * RATE)
    cross = round(0.5 * RATE)
    if len(lapping) < 2 * cross:
        raise ValueError("lapping source too short to tile")
    bed = list(lapping)
    while len(bed) < count + cross:
        start = len(bed) - cross
        for i in range(cross):
            mix = i / cross
            bed[start + i] = bed[start + i] * (1 - mix) + lapping[i] * mix
        bed.extend(lapping[cross:])
    tail = bed[count:count + cross]
    bed = bed[:count]
    for i in range(cross):
        mix = i / cross
        bed[i] = bed[i] * mix + tail[i] * (1 - mix)
    bed_gain = 0.02 / rms(bed)
    out = [x * bed_gain for x in bed]
    rng = random.Random(7)
    at = 0.0
    while at < LOOP_SECONDS:
        stroke = strokes[rng.randrange(len(strokes))]
        gain = 0.4 + rng.random() * 0.15
        start = round(at * RATE)
        for i, value in enumerate(stroke):
            out[(start + i) % count] += value * gain
        at += STROKE_SPACING * (0.85 + rng.random() * 0.3)
    return normalise(out, LOOP_PEAK)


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
    parser.add_argument("--output", type=Path, default=ROOT / "mod/sound/fx/drivables/hap_horse/water")
    args = parser.parse_args()
    archive = BSAReader(str(args.archive))

    def pull(member):
        raw = archive.extract(member)
        if not raw:
            raise FileNotFoundError(member)
        return raw

    records = []
    for index, member in enumerate(STEPS, start=1):
        raw = pull(member)
        samples = step(decode(raw))
        output = args.output / "step" / f"step_{index:02d}.wav"
        write_wave(output, samples)
        records.append({"file": f"step/step_{index:02d}.wav", "source": member,
                        "source_sha256": hashlib.sha256(raw).hexdigest(),
                        "sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
                        "seconds": len(samples) / RATE})
    lapping_raw = pull(LAPPING)
    stroke_raws = [pull(member) for member in STROKES]
    samples = swim_loop(decode(lapping_raw), [decode(raw, STROKE_RATE) for raw in stroke_raws])
    output = args.output / "swim" / "swim_lp.wav"
    write_wave(output, samples)
    records.append({"file": "swim/swim_lp.wav", "source": [LAPPING, *STROKES],
                    "source_sha256": [hashlib.sha256(lapping_raw).hexdigest(),
                                      *(hashlib.sha256(raw).hexdigest() for raw in stroke_raws)],
                    "sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
                    "seconds": len(samples) / RATE, "stroke_rate": STROKE_RATE})
    manifest = {
        "version": 1, "sample_rate": RATE, "channels": 1, "sample_bits": 16,
        "provenance": "Local New Vegas water footsteps, lapping ambience and swim strokes, strokes slowed for a horse.",
        "files": records,
    }
    (args.output.parent / "water_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Generated and verified {len(records)} mono PCM water cues.")


if __name__ == "__main__":
    main()
