import hashlib
import json
from pathlib import Path
import wave

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
TARGET = ROOT / 'mod/sound/fx/drivables/street_cleaner'
RATE = 44100


def noise(seconds, low, high, seed):
    length = round(seconds * RATE)
    freq = np.fft.rfftfreq(length, 1 / RATE)
    rng = np.random.default_rng(seed)
    spectrum = rng.normal(size=len(freq)) + 1j * rng.normal(size=len(freq))
    spectrum *= np.exp(-(freq / high) ** 4) * (1 - np.exp(-(freq / low) ** 4))
    result = np.fft.irfft(spectrum, length)
    return result / np.sqrt(np.mean(result ** 2))


def main():
    TARGET.mkdir(parents=True, exist_ok=True)
    t = np.arange(RATE * 4) / RATE
    fan = noise(4, 120, 1700, 49)
    rattle = noise(4, 600, 2600, 50) * (0.5 + 0.5 * np.cos(2 * np.pi * 13 * t)) ** 4
    hum = np.sin(2 * np.pi * 120 * t) + 0.3 * np.sin(2 * np.pi * 240 * t)
    idle = 0.32 * hum + 0.16 * fan + 0.06 * rattle + 0.06 * np.sin(2 * np.pi * 540 * t)
    drive = 0.25 * hum + 0.2 * fan + 0.1 * rattle + 0.3 * np.sin(2 * np.pi * 720 * t + 0.2 * np.sin(2 * np.pi * 8 * t))
    sweep = 0.18 * hum + 0.38 * noise(4, 180, 3300, 51) * (0.7 + 0.3 * np.cos(2 * np.pi * 10 * t)) + 0.1 * rattle
    horn_t = np.arange(RATE * 2) / RATE
    horn = np.sin(2 * np.pi * 660 * horn_t) + 0.3 * np.sin(2 * np.pi * 1320 * horn_t) + 0.18 * np.sin(2 * np.pi * 990 * horn_t)
    tap = horn[:round(0.32 * RATE)].copy()
    fade = round(0.015 * RATE)
    tap[:fade] *= np.linspace(0, 1, fade)
    tap[-fade:] *= np.linspace(1, 0, fade)
    sounds = {'engine_idle.wav': (idle, -22, True), 'engine_drive.wav': (drive, -20, True),
        'sweep_loop.wav': (sweep, -22, True), 'horn_loop.wav': (horn, -14, True),
        'horn.wav': (tap, -14, False)}
    report = {'origin': 'procedural synthesis; no third-party recordings', 'auditioned': False, 'files': {}}
    for filename, (signal, db, loop) in sounds.items():
        signal = signal - signal.mean()
        signal *= 10 ** (db / 20) / np.sqrt(np.mean(signal ** 2))
        assert np.max(np.abs(signal)) < 0.95
        pcm = np.round(signal * 32767).astype('<i2')
        path = TARGET / filename
        with wave.open(str(path), 'wb') as output:
            output.setnchannels(1)
            output.setsampwidth(2)
            output.setframerate(RATE)
            output.writeframes(pcm.tobytes())
        report['files'][filename] = {'seconds': len(signal) / RATE, 'loop': loop,
            'rms_dbfs': float(20 * np.log10(np.sqrt(np.mean(signal ** 2)))),
            'peak_dbfs': float(20 * np.log10(np.max(np.abs(signal)))),
            'boundary_delta': float(abs(signal[-1] - signal[0])),
            'maximum_adjacent_delta': float(np.max(np.abs(np.diff(signal)))),
            'sha256': hashlib.sha256(path.read_bytes()).hexdigest()}
        if loop:
            assert abs(signal[-1] - signal[0]) <= np.max(np.abs(np.diff(signal))) * 1.01
    (ROOT / 'assets/work/street_cleaner/audio_report.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
