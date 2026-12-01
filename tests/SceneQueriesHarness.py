"""Run the production query module against verified Win32 engine boundaries."""
from pathlib import Path
import re
import subprocess

root = Path(__file__).resolve().parents[1]
build = root / 'build/scene_queries'
build.mkdir(parents=True, exist_ok=True)
header = (root / 'drivables/SceneQueries.h').read_text()
source = (root / 'drivables/SceneQueries.cpp').read_text()
source = re.sub(r'^#include.*\n', '', source, flags=re.M)
source = re.sub(r'constexpr UInt32 kAddr_(\w+) = 0x[0-9A-Fa-f]+;',
                r'const UInt32 kAddr_\1 = reinterpret_cast<UInt32>(&Fake\1);', source)
source = source.replace('ThisCall<float>(0x45CBC0, tes, &position, cell)',
                        'FakeWaterHeight(tes, &position, cell)')
source = source.replace('ThisCall<TESLandTexture*>(0x457720, tes, &hitPos)', 'FakeLandTexture(tes, &hitPos)')
for native, fake in [('((hkCdBody*)collidable)->GetParentRef()', 'FakeCdBodyParentRef(collidable)'),
                     ('CdeclCall<TESObjectREFR*>(0x56F930, pickedNode)', 'FakeNodeParentRef(pickedNode)')]:
    assert source.count(native) == 1, native
    source = source.replace(native, fake)
for engine, fixture in [('TESObjectREFR', 'FixtureRef'), ('TESObjectCELL', 'FixtureCell'),
                        ('TESForm', 'FixtureForm'), ('TES', 'FixtureTES')]:
    header = re.sub(r'\b' + engine + r'\b', fixture, header)
    source = re.sub(r'\b' + engine + r'\b', fixture, source)
(build / 'SceneQueries.inc').write_text(header + '\n' + source)
bat = r'''@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
cd /d D:\plugins\DrivablesNVSE
cl /nologo /O2 /MD /EHsc /std:c++20 /DNOMINMAX /DWIN32 /DRUNTIME /DRUNTIME_VERSION=0x040020D0 /I. /Iinternal /Invse /Ilib\d3dx9\include /Ibuild\scene_queries tests\SceneQueriesHarness.cpp /Fobuild\scene_queries\queries.obj /Febuild\scene_queries\queries.exe
if errorlevel 1 exit /b 1
build\scene_queries\queries.exe
'''
for flags in ['/O2', '/Od /RTC1']:
    (build / 'run.bat').write_bytes(bat.replace('/O2', flags).replace('\n', '\r\n').encode())
    subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c',
                    r'D:\plugins\DrivablesNVSE\build\scene_queries\run.bat'], check=True, cwd=root)
