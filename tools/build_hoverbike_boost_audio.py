"""A short ignition punch cut from the existing authored jet roar."""
import hashlib
import json
from pathlib import Path
import numpy as np
from build_hoverbike_thruster_audio import OUTPUT, RATE, decode, filtered, measure, write

source = OUTPUT / 'thrust_high.wav'
output = OUTPUT / 'boost_blast.wav'
samples = filtered(decode(source, 2.1, .65), 100, 9000)
time = np.arange(len(samples)) / RATE
envelope = np.minimum(time / .025, 1) * np.exp(-time * 2.7)
envelope *= np.minimum((.65 - time) / .12, 1).clip(0)
samples *= envelope
samples[0] = samples[-1] = 0
samples *= .5 / np.max(np.abs(samples))
write(output, samples)
loudness, peak = measure(output)
assert peak < -3 and len(samples) == round(.65 * RATE)
manifest = {'source': str(source.relative_to(OUTPUT.parent.parent.parent.parent)),
            'source_sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
            'file': output.name, 'seconds': .65, 'lufs': loudness,
            'true_peak_dbfs': peak,
            'processing': '2.1s jet-roar cut; 100–9000 Hz; 25ms attack, exponential fall, 120ms tail; static peak gain',
            'sha256': hashlib.sha256(output.read_bytes()).hexdigest()}
Path('docs/audio/hoverbike_boost_manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
print(f'boost blast: {loudness} LUFS, {peak} dBTP, 650ms, silent edges')
