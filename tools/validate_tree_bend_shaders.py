"""Verify production tree shaders against all installed packages without launching FNV."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
from validate_highwayman_grass_shader import D3DX, parse_package

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/wasteland_shrub_trial/shaders'
WINDOWS_PYTHON=Path('/mnt/c/Program Files/Blender Foundation/Blender 5.2/5.2/python/bin/python.exe')


def windows(path):
    text=str(path.resolve())
    if text.startswith('/mnt/'):
        return text[5].upper()+':'+text[6:].replace('/','\\')
    return text


def extract():
    compiler=D3DX()
    packages=Path(r'D:\SteamLibrary\steamapps\common\Fallout New Vegas\Data\Shaders')
    WORK.mkdir(parents=True,exist_ok=True)
    report={}
    for package in sorted(packages.glob('*.sdp')):
        for name,blob in parse_package(package).items():
            if not name.upper().startswith(('STB1','STB2','STLEAF')) or not name.lower().endswith('.vso'):
                continue
            digest=hashlib.sha256(blob).hexdigest()
            if digest not in report:
                stem=name+'.'+digest[:10]
                (WORK/(stem+'.original.asm')).write_text(compiler.disassemble(blob))
                report[digest]={'stem':stem,'uses':[]}
            report[digest]['uses'].append(package.name+':'+name)
    if len(report)!=37:
        raise RuntimeError(f'expected 37 installed native tree programs, found {len(report)}')
    overrides=Path(r'D:\Modding\VNV\mods\LOD Flicker Fix - NVSE\Shaders\Loose')
    count=0
    for path in sorted(overrides.glob('*.vso')):
        if not path.name.upper().startswith(('STB1','STB2','STLEAF')):
            continue
        blob=path.read_bytes()
        digest=hashlib.sha256(blob).hexdigest()
        if digest not in report:
            stem=path.name+'.'+digest[:10]
            (WORK/(stem+'.original.asm')).write_text(compiler.disassemble(blob))
            report[digest]={'stem':stem,'uses':[]}
        report[digest]['uses'].append('LOD Flicker Fix - NVSE:'+path.name)
        count+=1
    if count!=11:
        raise RuntimeError(f'expected 11 installed LOD Flicker Fix tree programs, found {count}')
    (WORK/'sources.json').write_text(json.dumps(report,indent=2)+'\n')


def assemble():
    compiler=D3DX()
    sources=json.loads((WORK/'sources.json').read_text())
    report={}
    for digest,entry in sources.items():
        path=WORK/(entry['stem']+'.production.asm')
        blob=compiler.assemble(path.read_text())
        text=compiler.disassemble(blob)
        assert 'def c92, 0, 1, 0, 0' in text and 'mul r9.w, r10.z, r10.z' in text
        path.with_suffix('.checked.asm').write_text(text)
        report[digest]={'bytes':len(blob),'sha256':hashlib.sha256(blob).hexdigest()}
    (WORK/'results.json').write_text(json.dumps(report,indent=2)+'\n')
    print(f'PASS: {len(report)} production branch/leaf programs assembled, including all 11 LOD Flicker Fix overrides')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',choices=['extract','assemble'])
    args=parser.parse_args()
    if args.stage:
        if os.name!='nt':
            raise RuntimeError('D3DX stages require Windows Python')
        return extract() if args.stage=='extract' else assemble()
    WORK.mkdir(parents=True,exist_ok=True)
    executable=WORK/'shader_harness'
    subprocess.run(['g++','-std=c++17','-O2','-I',str(ROOT),str(ROOT/'tests/TreeBendShaderHarness.cpp'),'-o',str(executable)],check=True)
    subprocess.run([str(executable)],check=True)
    script=windows(Path(__file__))
    subprocess.run([str(WINDOWS_PYTHON),script,'--stage','extract'],check=True)
    sources=json.loads((WORK/'sources.json').read_text())
    for entry in sources.values():
        source=WORK/(entry['stem']+'.original.asm')
        output=subprocess.run([str(executable),str(source)],check=True,capture_output=True).stdout
        (WORK/(entry['stem']+'.production.asm')).write_bytes(output)
    subprocess.run([str(WINDOWS_PYTHON),script,'--stage','assemble'],check=True)


if __name__=='__main__':
    main()
