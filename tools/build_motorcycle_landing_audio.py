"""Build a soft rubber touchdown from the existing motorcycle tyre recordings."""
from pathlib import Path
import hashlib
import json
import wave

import numpy as np
from scipy.signal import butter, sosfiltfilt

ROOT = Path(__file__).resolve().parents[1]
RATE = 44100
TYRE = ROOT / 'mod/sound/fx/drivables/foley/tyres/motorcycle/hard_skid_a.wav'
CONTACT = ROOT / 'mod/sound/fx/drivables/foley/tyres/motorcycle/hard_detail.wav'
OUTPUT = ROOT / 'mod/sound/fx/drivables/motorcycle/wheelie_land.wav'


def read(path):
    with wave.open(str(path), 'rb') as audio:
        assert audio.getparams()[:3] == (1, 2, RATE)
        return np.frombuffer(audio.readframes(audio.getnframes()), dtype='<i2').astype(float) / 32768


def envelope(samples, attack, release):
    samples = samples.copy()
    samples -= samples.mean()
    samples[:round(attack * RATE)] *= np.linspace(0, 1, round(attack * RATE))
    samples[-round(release * RATE):] *= np.linspace(1, 0, round(release * RATE))
    samples /= np.max(np.abs(samples))
    return samples


def build():
    tyre = read(TYRE)[round(.75 * RATE):round(.95 * RATE)]
    tyre = sosfiltfilt(butter(3, 3200, fs=RATE, output='sos'), tyre)
    tyre = envelope(tyre, .012, .15)
    contact = read(CONTACT)
    contact = sosfiltfilt(butter(3, [55, 800], btype='bandpass', fs=RATE, output='sos'), contact)
    length = round(.3 * RATE)
    energy = np.convolve(contact * contact, np.ones(round(.04 * RATE)), mode='valid')
    start = min(int(np.argmax(energy)), len(contact) - length)
    thump = contact[start:start + length]
    thump *= np.exp(-np.arange(length) / (RATE * .055))
    thump = envelope(thump, .012, .08)
    mix = .5 * thump
    mix[:len(tyre)] += .22 * tyre
    mix *= min(1, .6 / np.max(np.abs(mix)))
    pcm = np.rint(mix * 32767).astype('<i2')
    assert pcm[0] == pcm[-1] == 0 and np.max(np.abs(pcm.astype(float))) < 32767
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(OUTPUT), 'wb') as audio:
        audio.setparams((1, 2, RATE, 0, 'NONE', 'not compressed'))
        audio.writeframes(pcm.tobytes())
    report = {
        'sources': [{'file': str(p.relative_to(ROOT)), 'sha256': hashlib.sha256(p.read_bytes()).hexdigest()} for p in (TYRE, CONTACT)],
        'output': str(OUTPUT.relative_to(ROOT)),
        'output_sha256': hashlib.sha256(OUTPUT.read_bytes()).hexdigest(),
        'format': 'mono 44100 Hz 16-bit PCM',
        'duration_seconds': len(pcm) / RATE,
        'edits': '200ms tyre chirp low-passed at 3.2kHz; tyre contact band-passed 55-800Hz with 55ms decay; 12ms soft attacks, edge fades; .22/.5 mix, peak capped at .6; no suspension layer',
        'licence_status': 'inherits tyre manifest: local test only, BOOM GRIP redistribution rights not established',
    }
    (ROOT / 'docs/audio/motorcycle_landing_manifest.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    build()
