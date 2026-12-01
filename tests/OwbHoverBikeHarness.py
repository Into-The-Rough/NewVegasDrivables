"""Run the production OWB binding and native-move boundary against hostile callbacks."""
import os
import subprocess
import tempfile
from pathlib import Path
from WorldDistributionHarness import STUBS

ROOT = Path(__file__).resolve().parents[1]

def main():
    stubs = STUBS.replace('return &world;', 'return WorldFor(ref);', 1).replace('UInt32 address, void*)', 'UInt32 address, void* ref)')
    stubs = stubs.replace('static TESWorldSpace world;', 'static TESWorldSpace world;\nTESWorldSpace* WorldFor(void*);')
    with tempfile.TemporaryDirectory(prefix='owb-reward-') as directory:
        temp = Path(directory)
        (temp / 'world_distribution_stubs.h').write_text(stubs)
        (temp / 'nvse').mkdir()
        for name in ('GameAPI', 'GameForms', 'GameObjects'):
            (temp / 'nvse' / (name + '.h')).write_text('#include "world_distribution_stubs.h"\n')
        for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
            binary = temp / 'owb'
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags,
                            '-I', str(temp), '-I', str(ROOT), str(ROOT / 'tests/OwbHoverBikeHarness.cpp'),
                            '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

if __name__ == '__main__':
    main()
