"""Generate native hoof landmarks and reviewed contact opportunities without changing animation keys."""
import argparse, hashlib, json
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
DOC = ROOT/'docs/horse-hoof-research'
OUTPUT = ROOT/'drivables/HorseHoofProfiles.h'

def build():
    rows = json.loads((DOC/'contact-windows.json').read_text())
    rows += json.loads((ROOT/'docs/horse-footwork/contact-windows.json').read_text())
    points = json.loads((DOC/'native-points.json').read_text())
    text = ['#pragma once', '#include "HorseHoofPolicy.h"', '', 'namespace HorseHoofProfiles', '{', '\tinline constexpr HorseHoofPolicy::Profile kProfiles[] = {']
    for r in rows:
        assert hashlib.sha256((ROOT/r['path']).read_bytes()).hexdigest() == r['sha256'], r['path']
        w = ', '.join('{' + ', '.join(f'{v:.6f}f' for v in foot) + '}' for foot in r['windows'])
        text.append(f'\t\t{{ "{r["name"]}", "{r["sequence"]}", "{r["file"]}", {r["duration"]:.8f}f, {str(r["loop"]).lower()}, {{ {w} }} }},'.replace('{ ', '{').replace(' }', '}'))
    text += ['\t};', '\tinline constexpr float kSoles[4][3] = {']
    for n in ('Bip01 Finger0.L','Bip01 Finger0.R','Bip01 Toe0.L','Bip01 Toe0.R'):
        assert points[n]['error'] < .001
        text.append('\t\t{ '+', '.join(f'{v:.8f}f' for v in points[n]['native'])+' },')
    text += ['\t};', '}','']
    return '\n'.join(text)

if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__);p.add_argument('--check',action='store_true');args=p.parse_args()
    result=build()
    if args.check: assert OUTPUT.read_text()==result, 'stale hoof profiles'
    else: OUTPUT.write_text(result)
    print('hoof profiles PASS: source hashes and four native sole points')
