"""Exercise surface selection and the native sound ABI with engine boundary doubles."""
from pathlib import Path
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import wave

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'audio/HorseHoofAudio.cpp').read_text()
source = re.sub(r'^#include.*\n', '', source, flags=re.M)
source = source.replace('*(uint8_t*)kDispatchCall', 'SiteByte(0x493681)').replace('*(uint8_t*)kFilenameCall', 'SiteByte(0x5F2DD6)')
source = source.replace('(uint32_t)Dispatch', '(uintptr_t)Dispatch').replace('(uint32_t)Filename', '(uintptr_t)Filename')
manifest = json.loads((ROOT / 'docs/horse-hoof-research/audio-banks.json').read_text())
assert len(manifest) == 45
native = json.loads((ROOT / 'docs/horse-hoof-research/material-regression.json').read_text())['footstep_table']
categories = {'stone': 0, 'broken': 1, 'dirt': 7, 'grass': 8, 'sand': 6, 'wood': 5, 'metal': 2, 'hollow': 3, 'sheet': 4}
for asset in manifest:
    path = ROOT / asset['path']
    assert hashlib.sha256(path.read_bytes()).hexdigest() == asset['sha256']
    assert all(native[raw] == categories[path.parent.name] for raw in asset['raw'])
    with wave.open(str(path)) as audio:
        assert (audio.getnchannels(), audio.getsampwidth(), audio.getframerate()) == (1, 2, 44100)
        assert 0 < audio.getnframes() < 44100 * 2
with tempfile.TemporaryDirectory(prefix='hoof-audio-') as directory:
    work = Path(directory)
    (work / 'production.inc').write_text(source)
    for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = work / name
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-pthread', *flags,
                        '-I' + str(ROOT), '-I' + str(work), str(ROOT / 'tests/HorseHoofAudioHarness.cpp'), '-o', str(exe)], check=True)
        for args in [[], ['1'], ['2'], ['3']]:
            subprocess.run([str(exe), *args], check=True)
if '--native' in sys.argv:
    work = ROOT / 'build/hoof-audio-native'
    work.mkdir(parents=True, exist_ok=True)
    (work / 'production.inc').write_text(source)
    def win(path):
        return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
    for name, flags in [('release', ['/O2']), ('rtc', ['/Od', '/RTC1'])]:
        exe = work / (name + '.exe')
        command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
            '/I' + win(ROOT), '/I' + win(work), win(ROOT / 'tests/HorseHoofAudioHarness.cpp'), '/Fe:' + win(exe)])
        bat = work / (name + '.bat')
        bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
        subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', win(bat)], cwd=work, check=True)
        for args in [[], ['1'], ['2'], ['3']]:
            subprocess.run([str(exe), *args], check=True)
print('PASS 45 preview-identical PCM assets and native material table correspondence')
