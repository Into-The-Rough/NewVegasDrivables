"""Extract sustained, seamless motor horns from the shipped one-shot recordings."""

import argparse
import configparser
import hashlib
import json
import wave
from pathlib import Path

import numpy as np
from scipy import signal

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "docs/audio/horn_loop_manifest.json"
RATE = 44100
#these horns ship loops cut by their own audio build tools
OWN_LOOP_TOOLS = ("bucket_loader", "street_cleaner")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read(path):
    with wave.open(str(path), "rb") as wav:
        assert wav.getsampwidth() == 2
        data = np.frombuffer(wav.readframes(wav.getnframes()), dtype="<i2")
        data = data.reshape(-1, wav.getnchannels()).astype(float).mean(axis=1) / 32768
        rate = wav.getframerate()
    if rate != RATE:
        from math import gcd
        common = gcd(rate, RATE)
        data = signal.resample_poly(data, RATE // common, rate // common)
    return data


def sustain(data):
    block = int(RATE * .005)
    rms = np.array([np.sqrt(np.mean(data[i:i + block] ** 2))
                    for i in range(0, len(data), block)])
    mask = rms > rms.max() * .35
    edges = np.diff(np.r_[False, mask, False].astype(int))
    runs = list(zip(np.flatnonzero(edges == 1), np.flatnonzero(edges == -1)))
    left, right = max(runs, key=lambda run: run[1] - run[0])
    left, right = left * block, min(right * block, len(data))
    overlap = int(RATE * .012)
    minimum = int(RATE * .045)
    assert right - left > minimum + 2 * overlap, "horn has no sustained body"
    best = None
    for start in range(left + block, min(left + int(RATE * .06), right - minimum - overlap), block):
        a = data[start:start + overlap]
        low = start + minimum
        high = min(right - overlap, start + int(RATE * .35))
        if high <= low:
            continue
        segment = data[low:high + overlap]
        correlation = signal.correlate(segment, a, mode="valid", method="fft")
        power = signal.convolve(segment ** 2, np.ones(overlap), mode="valid")
        error = (power + np.dot(a, a) - 2 * correlation) / (np.dot(a, a) + 1e-12)
        #prefer a longer repeat when several cycle matches are equally good.
        score = error + .025 * RATE / np.arange(low - start, high - start + 1)
        index = int(np.argmin(score))
        candidate = (float(score[index]), start, low + index)
        if best is None or candidate < best:
            best = candidate
    assert best is not None
    _, start, end = best
    clip = data[start + overlap:end + overlap].copy()
    weight = np.linspace(0, 1, overlap)
    clip[-overlap:] = data[end:end + overlap] * (1 - weight) + data[start:start + overlap] * weight
    clip -= clip.mean()
    #start near a zero crossing without changing the cyclic waveform.
    crossing = int(np.argmin(np.abs(clip)))
    clip = np.roll(clip, -crossing)
    if np.max(np.abs(clip)) > .95:
        clip *= .95 / np.max(np.abs(clip))
    pcm = np.rint(clip * 32767).astype("<i2")
    assert np.sqrt(np.mean(clip ** 2)) > .005
    #the seam must behave like an ordinary adjacent sample, not a new attack or silence.
    step = np.abs(np.diff(pcm.astype(float)))
    seam = abs(float(pcm[0]) - float(pcm[-1]))
    assert seam <= max(np.percentile(step, 99.9) * 1.1, 16)
    return pcm, {"source_start_seconds": round(start / RATE, 6),
                 "source_end_seconds": round(end / RATE, 6),
                 "loop_seconds": round(len(pcm) / RATE, 6),
                 "seam_step": int(seam), "peak": round(float(np.max(np.abs(clip))), 6)}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    config = configparser.ConfigParser(strict=False)
    config.read(ROOT / "config/NewVegasDrivables.ini")
    horns = {}
    for section in config.sections():
        source = config[section].get("sSndHorn", "none")
        target = config[section].get("sSndHornLoop", "none")
        if target.lower() == "none":
            assert source.lower() == "none" or source.lower().endswith(("bell.wav", "siren.wav")), section
            continue
        if any(f"\\{folder}\\" in source for folder in OWN_LOOP_TOOLS):
            continue
        horns[source] = target
    entries = []
    for source, target in sorted(horns.items()):
        src = ROOT / "mod" / source.removeprefix("Data\\").replace("\\", "/").lower()
        dst = ROOT / "mod" / target.removeprefix("Data\\").replace("\\", "/").lower()
        pcm, metrics = sustain(read(src))
        if args.check:
            with wave.open(str(dst), "rb") as wav:
                assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) == (1, 2, RATE)
                assert wav.readframes(wav.getnframes()) == pcm.tobytes(), dst
        else:
            with wave.open(str(dst), "wb") as wav:
                wav.setparams((1, 2, RATE, len(pcm), "NONE", "not compressed"))
                wav.writeframes(pcm.tobytes())
        entries.append({"source": source, "runtime": target, "source_sha256": digest(src),
                        "loop_sha256": digest(dst), **metrics})
        print(f"{dst.parent.name}: {metrics['loop_seconds']:.3f}s sustained loop")
    manifest = json.dumps({"source": "existing shipped horn recordings; originals preserved",
                           "sample_rate": RATE, "horns": entries}, indent=2) + "\n"
    if args.check:
        assert MANIFEST.read_text() == manifest
    else:
        MANIFEST.write_text(manifest)


if __name__ == "__main__":
    main()
