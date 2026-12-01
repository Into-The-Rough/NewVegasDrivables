"""Build the hoverbike's rough jet loops from local Transportation recordings."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import wave

import numpy as np
from scipy.signal import butter, resample_poly, sosfiltfilt

ROOT = Path(__file__).resolve().parents[1]
RATE = 44100
TARMAC = 'NP01 0204 Trans jet tarmac loop.wav'
TAKEOFF = 'NP01 0201 Trans jet takeoff runway v1.wav'
OUTPUT = ROOT / 'mod/sound/fx/drivables/hoverbike'


def decode(path, start, duration, filters='anull'):
    raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-ss', str(start),
        '-t', str(duration), '-i', str(path), '-af', filters,
        '-ac', '1', '-ar', str(RATE), '-f', 'f32le', '-'])
    return np.frombuffer(raw, dtype='<f4').astype(float)


def filtered(samples, low, high):
    return sosfiltfilt(butter(3, [low, high], btype='bandpass', fs=RATE, output='sos'), samples)


def rms_match(samples):
    return samples / np.sqrt(np.mean(samples * samples))


def loop(samples):
    overlap = RATE
    assert len(samples) >= 9 * RATE
    samples = samples[:9 * RATE]
    angle = np.linspace(0, np.pi / 2, overlap)
    seam = samples[-overlap:] * np.cos(angle) + samples[:overlap] * np.sin(angle)
    return np.concatenate([samples[overlap:-overlap], seam])


def write(path, samples):
    assert np.isfinite(samples).all() and np.max(np.abs(samples)) < 1
    pcm = np.rint(samples * 32767).astype('<i2')
    with wave.open(str(path), 'wb') as out:
        out.setparams((1, 2, RATE, 0, 'NONE', 'not compressed'))
        out.writeframes(pcm.tobytes())


def measure(path):
    result = subprocess.run(['ffmpeg', '-hide_banner', '-i', str(path),
        '-af', 'ebur128=peak=true', '-f', 'null', '-'], capture_output=True, check=True)
    summary = result.stderr.decode().split('Summary:')[-1]
    return tuple(float(re.search(pattern, summary)[1]) for pattern in
        [r'I:\s+(-?[\d.]+) LUFS', r'Peak:\s+(-?[\d.]+) dBFS'])


def build(sources):
    files = {name: next(sources.rglob(name)) for name in (TARMAC, TAKEOFF)}
    work = ROOT / 'build/hoverbike-audio'
    work.mkdir(parents=True, exist_ok=True)
    OUTPUT.mkdir(parents=True, exist_ok=True)
    #steady exterior jet bed, pitched down a little for the exposed thruster housing
    bed = resample_poly(decode(files[TARMAC], 30, 9), 20, 17)[:9 * RATE]
    bed = rms_match(filtered(bed, 65, 6500))
    coast = resample_poly(decode(files[TARMAC], 55, 9), 20, 17)[:9 * RATE]
    coast = rms_match(filtered(coast, 75, 7500))
    #remove subsonic runway rumble before mixing the close takeoff roar
    blast = decode(files[TAKEOFF], 18, 9)
    blast = rms_match(filtered(blast, 120, 9000))
    ignition = decode(files[TAKEOFF], 10, 7, 'atempo=1.75,atempo=2')
    shutdown = decode(files[TAKEOFF], 30, 10, 'atempo=2,atempo=2,atempo=1.25')
    cues = {}
    for name, samples, high in [('ignition.wav', ignition, 8000), ('disengage.wav', shutdown, 5500)]:
        samples = filtered(samples, 90, high)[:2 * RATE]
        samples = np.pad(samples, (0, max(0, 2 * RATE - len(samples))))
        attack = round(.06 * RATE)
        release = round((.12 if name == 'ignition.wav' else .7) * RATE)
        samples[:attack] *= np.linspace(0, 1, attack)
        samples[-release:] *= np.linspace(1, 0, release)
        cues[name] = samples
    specs = [
        ('field_idle.wav', loop(filtered(bed, 65, 3500)), -25, 'tarmac 30–39s, pitch 0.85, 65–3500 Hz'),
        ('field_coast.wav', loop(coast + .12 * blast), -24, 'tarmac 55–64s pitch 0.85 + 12% takeoff 18–27s'),
        ('thrust_low.wav', loop(.8 * bed + .45 * blast), -23, '80% tarmac 30–39s pitch 0.85 + 45% takeoff 18–27s'),
        ('thrust_high.wav', loop(.3 * bed + blast), -21, '30% tarmac 30–39s pitch 0.85 + takeoff 18–27s'),
        ('field_strain.wav', loop(filtered(.3 * coast + blast, 180, 6500)), -24, '30% tarmac 55–64s pitch 0.85 + takeoff 18–27s, 180–6500 Hz'),
        ('ignition.wav', cues['ignition.wav'], -21, 'takeoff 10–17s compressed to 2s, 90–8000 Hz, 60/120ms edge fades'),
        ('disengage.wav', cues['disengage.wav'], -23, 'takeoff 30–40s compressed to 2s, 90–5500 Hz, 60/700ms edge fades'),
    ]
    report = {'library': 'BOOM Transportation, local source archive',
              'format': 'mono 44100 Hz 16-bit PCM',
              'processing': 'real jet recordings; static gain; no synthesized oscillator, clipping or limiter; 1s equal-power wrap on 8s loops',
              'sources': [{'file': name, 'sha256': hashlib.sha256(path.read_bytes()).hexdigest()}
                          for name, path in files.items()], 'outputs': []}
    rendered = {}
    for name, samples, target, edit in specs:
        samples = samples - samples.mean() if name not in cues else samples
        samples *= .7 / np.max(np.abs(samples))
        temporary = work / 'premaster.wav'
        write(temporary, samples)
        loudness, peak = measure(temporary)
        gain = min(target - loudness, -3 - peak)
        samples *= 10 ** (gain / 20)
        output = OUTPUT / name
        write(output, samples)
        loudness, peak = measure(output)
        assert peak <= -2.9 and abs(loudness - target) < .25
        if name in cues:
            assert samples[0] == samples[-1] == 0
        rendered[name] = samples
        report['outputs'].append({'file': name, 'seconds': len(samples) / RATE,
            'lufs': loudness, 'true_peak_dbfs': peak, 'edit': edit,
            'seam_delta': float(abs(samples[0] - samples[-1])),
            'sha256': hashlib.sha256(output.read_bytes()).hexdigest()})
    #a compact audition follows startup, idle, throttle, full thrust, coast and shutdown
    order = [('ignition.wav', 2), ('field_idle.wav', 3), ('thrust_low.wav', 3),
             ('thrust_high.wav', 4), ('field_coast.wav', 3), ('disengage.wav', 2)]
    preview = rendered[order[0][0]].copy()
    fade = round(.18 * RATE)
    ramp = np.linspace(0, 1, fade)
    for name, seconds in order[1:]:
        samples = rendered[name][:seconds * RATE]
        preview[-fade:] = preview[-fade:] * (1 - ramp) + samples[:fade] * ramp
        preview = np.concatenate([preview, samples[fade:]])
    write(work / 'hoverbike-thruster-preview.wav', preview * 10 ** (-6 / 20))
    (ROOT / 'docs/audio/hoverbike_thruster_manifest.json').write_text(json.dumps(report, indent=2) + '\n')
    for item in report['outputs']:
        print(f"{item['file']}: {item['seconds']:.1f}s, {item['lufs']:.1f} LUFS, {item['true_peak_dbfs']:.1f} dBTP")


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--sources', type=Path, default=ROOT / 'build/hoverbike-audio/sources')
    build(parser.parse_args().sources)
