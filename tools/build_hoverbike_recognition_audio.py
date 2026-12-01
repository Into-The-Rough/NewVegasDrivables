"""A quiet two-part turbine response from the existing idle recording."""
import hashlib
import json
from pathlib import Path
import numpy as np
from build_hoverbike_thruster_audio import OUTPUT, RATE, decode, filtered, measure, write

source = OUTPUT / 'field_idle.wav'
output = OUTPUT / 'recognition.wav'
samples = filtered(decode(source, 1, .95), 250, 4200)
t = np.arange(len(samples)) / RATE
envelope = np.zeros_like(t)
for start in [0, .35]:
    phase = (t - start) / .45
    envelope += np.sin(np.pi * np.clip(phase, 0, 1)) ** 2
samples *= envelope
samples[0] = samples[-1] = 0
samples *= .22 / np.max(np.abs(samples))
write(output, samples)
loudness, peak = measure(output)
assert peak < -10 and len(samples) == round(.95 * RATE)
manifest = {'source': source.name, 'source_sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
            'file': output.name, 'sha256': hashlib.sha256(output.read_bytes()).hexdigest(),
            'seconds': .95, 'lufs': loudness, 'true_peak_dbfs': peak,
            'processing': '1s idle cut; 250-4200 Hz; two 450ms sine-squared pulses, second delayed 350ms; peak 0.22'}
Path('docs/audio/hoverbike_recognition_manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
print(f'recognition cue: {loudness} LUFS, {peak} dBTP, 950ms, silent edges')
