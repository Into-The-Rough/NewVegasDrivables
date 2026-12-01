"""Offline positional feasibility probe; does not install shaders or modify the game."""
import argparse
import hashlib
import json
from pathlib import Path
import re
from validate_highwayman_grass_shader import parse_package, D3DX

BLOCK = '''    max r10.x, {p}.z, c92.x
    mul r10.y, r10.x, c90.x
    mov r11.x, c92.y
    mad r10.z, r10.y, c91.x, r11.x
    rcp r10.z, r10.z
    mul r10.z, r10.z, r10.x
    add r10.z, r10.x, -r10.z
    add r10.w, r10.x, c91.z
    rcp r10.w, r10.w
    mul r10.y, r10.y, c91.y
    mul r10.y, r10.y, r10.w
    add r10.y, r10.y, c92.y
    mul r10.w, r10.z, c91.w
    mul {p}.xy, {p}, r10.y
    mad {p}.xy, r10.w, c90.yzzw, {p}
    add {p}.z, {p}.z, -r10.z
'''


def patch(text):
    text = text.rstrip('\0')
    code = '\n'.join(line for line in text.splitlines() if not line.strip().startswith('//'))
    if re.search(r'\br1[01]\b|\bc9[012]\b', code):
        raise ValueError('probe registers already used')
    #the native final blend follows leaf expansion and wind, before projection and fog
    pattern = r'^    (?:mad (r\d+), \1, (?:v\d+\.x, r\d+|r\d+\.x, v0)|lrp (r\d+), v\d+\.x, r\d+, r\d+)[ \t]*$'
    matches = list(re.finditer(pattern, text, re.M))
    if len(matches) != 1:
        raise ValueError('ambiguous or missing final wind blend')
    match = matches[0]
    position = match.group(1) or match.group(2)
    text = text[:match.end()]+'\n'+BLOCK.format(p=position)+text[match.end():]
    text, count = re.subn(r'(    vs_[12]_\d+)',
                         r'\1\n    def c91, 0.08, 0.2, 24, 0.7\n    def c92, 0, 1, 0, 0', text)
    if count != 1:
        raise ValueError('unexpected shader model')
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--packages', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    compiler = D3DX()
    args.output.mkdir(parents=True, exist_ok=True)
    packages, programs = {}, {}
    for package in sorted(args.packages.glob('*.sdp')):
        entries = {n: b for n, b in parse_package(package).items()
                   if n.upper().startswith(('STLEAF', 'STB1', 'STB2')) and n.lower().endswith('.vso')}
        packages[package.name] = {}
        for name, blob in entries.items():
            digest = hashlib.sha256(blob).hexdigest()
            packages[package.name][name] = digest
            if digest in programs:
                continue
            original = compiler.disassemble(blob)
            patched = compiler.assemble(patch(original))
            checked = compiler.disassemble(patched)
            assert 'max r10.x' in checked and 'c90.yzzw' in checked
            stem = name+'.'+digest[:10]
            (args.output/(stem+'.original.asm')).write_text(original)
            (args.output/(stem+'.prototype.asm')).write_text(checked)
            programs[digest] = dict(name=name, patched_sha256=hashlib.sha256(patched).hexdigest(),
                                    bytes=len(patched))
    if not programs:
        raise RuntimeError('no tree shaders found')
    report = dict(packages=packages, programs=programs, scope='offline position-only assembly; no runtime integration')
    (args.output/'report.json').write_text(json.dumps(report, indent=2)+'\n')
    print(f'PASS: {len(programs)} unique branch/leaf programs across {len(packages)} packages assembled')


if __name__ == '__main__':
    main()
