"""Stage the six selected Big Room Sound Fight Scene impacts as game PCM WAVs."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import wave

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "mod/sound/fx/drivables/bicycle/kick_impact"
NAMES = [f"BRS_Punch_Body_Cloth_Thud_{i:02}.wav" for i in range(1, 5)] + [
    f"BRS_Punch_Body_Low_Crunch_{i:02}.wav" for i in range(1, 3)]


def build(donor):
    for name in NAMES:
        with wave.open(str(donor / name)) as wav:
            assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) == (1, 3, 44100)
    OUTPUT.mkdir(parents=True, exist_ok=True)
    clips = []
    for name in NAMES:
        source, target = donor / name, OUTPUT / name
        subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-y", "-i", str(source),
                        "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact",
                        "-c:a", "pcm_s16le", str(target)], check=True)
        with wave.open(str(source)) as src, wave.open(str(target)) as dst:
            assert (dst.getnchannels(), dst.getsampwidth(), dst.getframerate()) == (1, 2, 44100)
            assert src.getnframes() == dst.getnframes()
            clips.append({"file": name, "frames": dst.getnframes(),
                          "source_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
                          "output_sha256": hashlib.sha256(target.read_bytes()).hexdigest()})
    manifest = ROOT / "docs/audio/cycle_kick_impacts.json"
    manifest.write_text(json.dumps({"library": "Big Room Sound Fight Scene",
                                   "processing": "24-bit to 16-bit PCM; original mono, 44100 Hz, duration and gain",
                                   "clips": clips}, indent=2) + "\n")
    print(f"Staged {len(clips)} kick impacts in {OUTPUT}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("donor", type=Path)
    build(parser.parse_args().donor)
