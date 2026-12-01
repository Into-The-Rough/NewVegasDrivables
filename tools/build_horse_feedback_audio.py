"""Build offline affinity auditions from the locally installed New Vegas UI sounds."""
import hashlib
import json
import subprocess
import wave
from pathlib import Path

import numpy as np
from scipy.signal import butter, resample_poly, sosfilt

from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT/'docs/horse-affinity/feedback-audio'
ARCHIVE = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Sound.bsa')
RATE = 44100
REVISION = 3
MEMBERS = {
    'select': 'sound/fx/ui/pipboy/ui_pipboy_select.wav',
    'mode': 'sound/fx/ui/pipboy/ui_pipboy_mode.wav',
    'tuner': 'sound/fx/ui/pipboy/ui_pipboy_tuner.wav',
    'enter': 'sound/fx/ui/hacking/char/enter/ui_hacking_charenter_01.wav',
    'accepted': 'sound/fx/ui/hacking/ui_hacking_passgood.wav',
    'xp': 'sound/fx/ui/popup/ui_popup_experienceup.wav',
}


def fade(samples, attack=.002, release=.015):
    samples = samples.copy()
    first = min(round(attack*RATE), len(samples))
    last = min(round(release*RATE), len(samples))
    samples[:first] *= np.linspace(0, 1, first)
    samples[-last:] *= np.linspace(1, 0, last)
    return samples


def active_rms(samples):
    windows = [np.mean(chunk*chunk) for chunk in
               np.array_split(samples, max(1, len(samples)//441))]
    energy = np.asarray(windows)
    return float(np.sqrt(np.mean(energy[energy > energy.max()*.01])))


def load_sources():
    archive = BSAReader(str(ARCHIVE))
    sources, records = {}, []
    for key, member in MEMBERS.items():
        raw = archive.extract(member)
        if not raw:
            raise FileNotFoundError(member)
        decoded = subprocess.run(
            ['ffmpeg', '-v', 'error', '-i', 'pipe:0', '-f', 'f32le',
             '-ar', str(RATE), '-ac', '1', 'pipe:1'],
            input=raw, capture_output=True, check=True)
        samples = np.frombuffer(decoded.stdout, dtype='<f4').astype(float)
        sources[key] = samples * (.22/active_rms(samples))
        records.append({'key': key, 'member': member,
                        'sha256': hashlib.sha256(raw).hexdigest(),
                        'seconds': len(samples)/RATE})
    return sources, records


def fragment(sources, key, seconds=None, speed=1, release=.015, lowpass=None):
    samples = sources[key]
    if speed != 1:
        samples = resample_poly(samples, 1000, round(speed*1000))
    if seconds is not None:
        samples = samples[:round(seconds*RATE)]
    if lowpass is not None:
        samples = sosfilt(butter(2, lowpass, fs=RATE, output='sos'), samples)
    return fade(samples, release=release)


def recipe(style, milestone):
    #each milestone starts with its ordinary cue's identity.
    if style == 'pipboy':
        parts = [dict(key='mode', start=0, seconds=.08, gain=.24),
                 dict(key='select', start=.035, gain=.85),
                 dict(key='accepted', start=.15, gain=.30, speed=.92)]
        if milestone:
            parts.append(dict(key='xp', start=.28, seconds=.84, gain=.48, release=.30))
        return (1.20 if milestone else .43), parts
    if style == 'terminal':
        parts = [dict(key='enter', start=0, seconds=.14, gain=.34),
                 dict(key='accepted', start=.065, gain=.78)]
        if milestone:
            parts.append(dict(key='accepted', start=.285, gain=.58, speed=1.19))
        return (.52 if milestone else .33), parts
    if style == 'vault':
        if milestone:
            return 1.52, [dict(key='xp', start=.012, seconds=.24, gain=.56, release=.09),
                          dict(key='xp', start=.225, seconds=1.18, gain=.82,
                               speed=.84, lowpass=3800, release=.42)]
        parts = [dict(key='tuner', start=0, seconds=.09, gain=.25),
                 dict(key='xp', start=.035, seconds=.72, gain=.75, release=.25)]
        return .84, parts
    raise ValueError(style)


def render(sources, style, milestone):
    seconds, parts = recipe(style, milestone)
    samples = np.zeros(round(seconds*RATE))
    for part in parts:
        clip = fragment(sources, part['key'], part.get('seconds'),
                        part.get('speed', 1), part.get('release', .015), part.get('lowpass'))
        start = round(part['start']*RATE)
        count = min(len(clip), len(samples)-start)
        samples[start:start+count] += clip[:count]*part['gain']
    samples = fade(samples)
    samples *= min(.115/active_rms(samples), .46/np.max(np.abs(samples)))
    return samples, parts


def describe(path, parts):
    with wave.open(str(path)) as stream:
        assert (stream.getnchannels(), stream.getsampwidth(), stream.getframerate()) == (1, 2, RATE)
        samples = np.frombuffer(stream.readframes(stream.getnframes()), dtype='<i2').astype(float)/32768
    assert np.isfinite(samples).all() and np.max(np.abs(samples)) < .99
    assert samples[0] == samples[-1] == 0
    return {'file': path.name, 'seconds': len(samples)/RATE,
            'peak_dbfs': float(20*np.log10(np.max(np.abs(samples)))),
            'rms_dbfs': float(20*np.log10(np.sqrt(np.mean(samples*samples)))),
            'active_rms': active_rms(samples), 'parts': parts,
            'sha256': hashlib.sha256(path.read_bytes()).hexdigest()}


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    sources, source_records = load_sources()
    rows = []
    for style in ('pipboy', 'terminal', 'vault'):
        for milestone in (False, True):
            samples, parts = render(sources, style, milestone)
            path = OUT/(style+('-milestone' if milestone else '-gain')+'.wav')
            with wave.open(str(path), 'wb') as stream:
                stream.setparams((1, 2, RATE, len(samples), 'NONE', 'not compressed'))
                stream.writeframes(np.round(samples*32767).astype('<i2').tobytes())
            rows.append(describe(path, parts))
    for kind in ('gain', 'milestone'):
        path = OUT/('clean-reference-'+kind+'.wav')
        rows.append(describe(path, 'Unchanged original procedural Terminal audition from a2f85791.'))
    report = {
        'revision': REVISION,
        'provenance': 'Edits of Bethesda Fallout New Vegas UI recordings from the local installation; not original synthesized recordings. Clean reference retains the original procedural tones.',
        'selection': 'Vault reward selected. Revision 3 keeps its ordinary gain unchanged and replaces milestone clicks with two XP impacts; the second is lower and filtered.',
        'archive_windows': str(ARCHIVE).replace('/mnt/d/', 'D:/').replace('/', chr(92)),
        'format': 'mono PCM16 44100 Hz',
        'status': 'offline auditions; no native mix or sound approval',
        'level_note': 'New variants target active RMS 0.115 with peak capped at 0.46. This permits comparison but does not guarantee equal perceived loudness.',
        'sources': source_records, 'clips': rows,
    }
    (OUT/'manifest.json').write_text(json.dumps(report, indent=2)+'\n')
    for row in rows:
        print(f'{row["file"]}: {row["seconds"]:.2f}s, peak {row["peak_dbfs"]:.1f} dBFS')


if __name__ == '__main__':
    main()
