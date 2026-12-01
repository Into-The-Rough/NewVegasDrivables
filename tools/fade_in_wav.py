"""Give 16-bit PCM wavs that start mid-waveform a short raised-cosine fade-in, in place.

Only the opening samples of the data chunk change, every other byte (format, LIST and any
other chunk) is kept. A file whose first frame is already silent is left alone, so a rerun
changes nothing.

    python3 tools/fade_in_wav.py mod/sound/fx/drivables/buggy/clutch.wav \
        mod/sound/fx/drivables/corvega/clutch.wav mod/sound/fx/drivables/highwayman/clutch.wav
"""
import argparse
import math
import struct
import sys
from pathlib import Path


def chunks(data):
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("not a RIFF WAVE file")
    offset = 12
    while offset + 8 <= len(data):
        tag, size = struct.unpack_from("<4sI", data, offset)
        yield tag, offset + 8, size
        offset += 8 + size + (size & 1)


def fade_in(path, milliseconds):
    data = bytearray(path.read_bytes())
    found = dict((tag, (start, size)) for tag, start, size in chunks(data))
    if b"fmt " not in found or b"data" not in found:
        raise ValueError(f"{path} has no fmt or data chunk")
    fmt_start, _ = found[b"fmt "]
    audio_format, channels, rate, _, block, bits = struct.unpack_from("<HHIIHH", data, fmt_start)
    if audio_format != 1 or bits != 16:
        raise ValueError(f"{path} is not 16-bit PCM")
    start, size = found[b"data"]
    frames = size // block
    first = struct.unpack_from(f"<{channels}h", data, start)
    if all(sample == 0 for sample in first):
        return f"{path}: already starts silent, unchanged"
    length = min(frames, max(1, round(rate * milliseconds / 1000.0)))
    for frame in range(length):
        gain = 0.5 - 0.5 * math.cos(math.pi * frame / length)
        at = start + frame * block
        samples = struct.unpack_from(f"<{channels}h", data, at)
        struct.pack_into(f"<{channels}h", data, at, *(int(round(sample * gain)) for sample in samples))
    path.write_bytes(bytes(data))
    return f"{path}: {length} frames ({milliseconds} ms at {rate} Hz) faded in, first frame was {first}"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--ms", type=float, default=4.0, help="fade length, 2 to 5 ms keeps the attack")
    args = parser.parse_args()
    if not 0 < args.ms <= 50:
        sys.exit("fade length must be within (0, 50] ms")
    for path in args.files:
        print(fade_in(path, args.ms))


if __name__ == "__main__":
    main()
