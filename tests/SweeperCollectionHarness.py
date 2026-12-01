"""Exercise collection with the production body resolver, including its output contract."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/HavokPhysics.cpp').read_text()
start = source.index('\tUInt8* HkResolveBody(TESObjectREFR*')
end = source.index('\n\tUInt8* HkResolveBodyByID(', start)

with TemporaryDirectory(prefix='drivables-sweeper-') as directory:
    work = Path(directory)
    resolver = work / 'body_resolver.h'
    resolver.write_text(source[start:end])
    binary = work / 'collection'
    subprocess.run([
        'g++', '-std=c++17', '-Wall', '-Wextra', '-pedantic',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
        '-fno-omit-frame-pointer', f'-DSWEEPER_BODY_RESOLVER="{resolver}"',
        str(ROOT / 'tests/SweeperCollectionHarness.cpp'), '-o', str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
