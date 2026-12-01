"""Cut a short stoppie squeal from the installed motorcycle tyre bank."""
from pathlib import Path
import hashlib
import json
import wave

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'mod/sound/fx/drivables/foley/tyres/motorcycle/hard_skid_a.wav'
OUTPUT = ROOT / 'mod/sound/fx/drivables/motorcycle/stoppie.wav'


def build():
    with wave.open(str(SOURCE), 'rb') as audio:
        assert (audio.getnchannels(), audio.getsampwidth(), audio.getframerate()) == (1, 2, 44100)
        rate = audio.getframerate()
        samples = np.frombuffer(audio.readframes(audio.getnframes()), dtype='<i2').astype(np.float64) / 32768
    samples = samples[round(.75 * rate):round(1.65 * rate)].copy()
    samples -= samples.mean()
    attack = round(.008 * rate)
    release = round(.6 * rate)
    samples[:attack] *= np.linspace(0, 1, attack)
    samples[-release:] *= np.linspace(1, 0, release) ** 1.25
    samples *= .94 / np.max(np.abs(samples))
    pcm = np.rint(samples * 32767).astype('<i2')
    assert pcm[0] == pcm[-1] == 0 and np.max(np.abs(pcm.astype(float))) < 32767
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(OUTPUT), 'wb') as audio:
        audio.setparams((1, 2, rate, 0, 'NONE', 'not compressed'))
        audio.writeframes(pcm.tobytes())
    report = {
        'source': str(SOURCE.relative_to(ROOT)),
        'source_sha256': hashlib.sha256(SOURCE.read_bytes()).hexdigest(),
        'output': str(OUTPUT.relative_to(ROOT)),
        'output_sha256': hashlib.sha256(OUTPUT.read_bytes()).hexdigest(),
        'format': 'mono 44100 Hz 16-bit PCM',
        'duration_seconds': len(pcm) / rate,
        'peak_dbfs': float(20 * np.log10(np.max(np.abs(samples)))),
        'rms_dbfs': float(20 * np.log10(np.sqrt(np.mean(samples * samples)))),
        'edits': '0.75-1.65s crop, DC removal, 8ms attack, 600ms release, peak normalization',
        'licence_status': 'inherits tyre_runtime_manifest.json: local test only; BOOM GRIP redistribution rights not established',
    }
    (ROOT / 'docs/audio/motorcycle_stoppie_manifest.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    build()
