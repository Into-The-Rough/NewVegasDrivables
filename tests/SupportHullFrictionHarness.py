"""Run isolated engine instructions and production hooks in a standalone Win32 fixture.

Never starts FalloutNV.exe. The local byte exports are described in
docs/SUPPORT_CONTACT_ADMISSION.md and are not distributed with this test.
"""
import hashlib
import json
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
work = root / 'build/support_hull_friction'
work.mkdir(parents=True, exist_ok=True)
exports = Path(sys.argv[1] if len(sys.argv) > 1 else root.parent / '_tmp/support-contact-solver').resolve()
image = bytearray(0xF00000)
for filename in ('native-slices.json', 'extra-slices.json', 'crt-slices.json', 'table-slices.json'):
    for block in json.loads((exports / filename).read_text()):
        data = bytes.fromhex(block['hex'])
        assert hashlib.sha256(data).hexdigest() == block['sha256']
        offset = int(block['address_hex'], 16) - 0x400000
        assert 0 <= offset <= len(image) - len(data)
        image[offset:offset + len(data)] = data
native = work / 'native.bin'
native.write_bytes(image)


def win(path):
    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


for mode, flags in [('release', ['/O2']), ('rtc', ['/Od', '/RTC1'])]:
    exe = work / (mode + '.exe')
    command = subprocess.list2cmdline([
        'cl', '/nologo', '/std:c++17', '/EHsc', '/W4', '/MD', *flags,
        '/I' + win(root), win(root / 'tests/SupportHullFrictionHarness.cpp'),
        '/Fo:' + win(work / (mode + '.obj')), '/Fe:' + win(exe),
        '/link', '/BASE:0x400000', '/DYNAMICBASE:NO'])
    batch = work / (mode + '.bat')
    batch.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
                     + command + '\nexit /b %errorlevel%\n')
    subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', win(batch)], cwd=work, check=True)
    subprocess.run([str(exe), win(native)], check=True)
    print(mode + ' passed', flush=True)
