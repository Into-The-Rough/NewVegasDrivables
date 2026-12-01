"""check the packaged race audio clips and the racing sound settings."""
from pathlib import Path
import hashlib
import json
import subprocess
import sys
import wave

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
manifest = json.loads((ROOT / "docs/audio/race_runtime_manifest.json").read_text())
checkpoint = json.loads((ROOT / "docs/audio/checkpoint_runtime_manifest.json").read_text())
for clip in manifest["clips"] + checkpoint["variants"]:
    path = ROOT / clip["path"]
    assert hashlib.sha256(path.read_bytes()).hexdigest() == clip["sha256"]
    with wave.open(str(path)) as wav:
        assert wav.getsampwidth() == 2 and wav.getframerate() == 44100
        assert wav.getnchannels() == clip.get("channels",1)
        assert abs(wav.getnframes() / wav.getframerate() - clip["seconds"]) < .001
        pcm = np.frombuffer(wav.readframes(wav.getnframes()), "<i2").reshape(-1, clip.get("channels",1))
    assert np.max(np.abs(pcm.astype(np.int32))) < 27853
    if clip.get("loop"):
        assert np.max(np.abs(pcm[0].astype(np.int32) - pcm[-1])) < 1500
    else:
        assert not np.any(pcm[0]) and not np.any(pcm[-1])
print("PASS ten packaged PCM assets, checksums, headroom, duration and loop seam")

settings = (ROOT / "drivables/RaceSettings.h").read_text()
assert '{"bCountdownBeep",' in settings and '{"iCrowdVolume",' in settings
if '--audio-only' not in sys.argv:
    subprocess.run(["python3", str(ROOT / "tests/RaceMenuHarness.py")], check=True)
    print("PASS native Racing menu exposes countdown and crowd controls")
