#!/usr/bin/env python3
"""Author the shared industrial reversing alarm as a seamless mono PCM loop."""
import hashlib
import json
import wave
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
RATE = 44100
PATH = ROOT / 'mod/sound/fx/drivables/industrial/reverse_alarm.wav'


def main():
    t = np.arange(RATE) / RATE
    envelope = np.minimum(t / .008, 1) * np.clip((.45 - t) / .008, 0, 1)
    samples = envelope * (.30 * np.sin(2 * np.pi * 1000 * t) + .06 * np.sin(2 * np.pi * 2000 * t))
    pcm = np.rint(samples * 32767).astype('<i2')
    PATH.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(PATH), 'wb') as f:
        f.setparams((1, 2, RATE, len(pcm), 'NONE', 'not compressed'))
        f.writeframes(pcm.tobytes())
    manifest = {'file': str(PATH.relative_to(ROOT)), 'seconds': 1, 'beep_seconds': .45,
                'frequency_hz': 1000, 'provenance': 'original additive synthesis',
                'sha256': hashlib.sha256(PATH.read_bytes()).hexdigest()}
    (ROOT / 'assets/work/bucket_loader/reverse_alarm.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print('industrial reverse alarm: 1 second loop, 0.45 second beep, mono PCM16/44.1kHz')


if __name__ == '__main__':
    main()
