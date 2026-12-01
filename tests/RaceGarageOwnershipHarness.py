"""Execute race loan/retirement and acquisition code at explicit engine boundaries."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
racing = (ROOT / 'drivables/Racing.cpp').read_text()
access = (ROOT / 'drivables/VehicleAccess.cpp').read_text()


def function(source, signature):
    start = source.index(signature)
    opening = source.index('{', start)
    depth = 1
    for end in range(opening + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1]
    raise AssertionError(signature)


def declaration(pattern):
    found = re.search(pattern, racing)
    assert found, pattern
    return found[0]


reset = function(racing, 'void Reset()')
reset_prefix = reset[reset.index('{') + 1:reset.index('RaceParkedVehicles::Reset()')]
assert '++s_loanEpoch;' in reset_prefix and 's_retiringCount = 0;' in reset_prefix
production = (ROOT / 'tests/RaceGarageOwnershipHarness.cpp').read_text()
production = production.replace('/*declarations*/', '\n'.join(declaration(pattern) for pattern in [
    r'constexpr unsigned kOwnedRaceRefs\s*=.*?;',
    r'constexpr UInt32 kSetRefPersists\s*=.*?;',
    r'struct Owned\s*\{.*?\};',
    r'static Racer s_racers\[.*?\];',
    r'static Owned s_loadCleanup\[.*?;',
    r'static unsigned s_beforeLoanCount\s*=.*?;',
    r'static bool s_loanLoadPending\s*=.*?;',
    r'static unsigned s_cleanupCount\s*=.*?;',
    r'static UInt32 s_retiringLoans\[.*?\];',
    r'static unsigned s_retiringCount\s*=.*?;',
]))
production = production.replace('/*race_functions*/', '\n'.join(function(racing, signature) for signature in [
    'bool IsLoanVehicle(', 'static void RetireCar(', 'static void CleanupLoans(',
    'static unsigned CollectLoans(', 'void OnWorldReset(', 'void OnPostLoad(',
    'void Save(NVSESerializationInterface*', 'void Load(NVSESerializationInterface*',
]))
production = production.replace('/*retire_function*/', function(racing, 'static void Retire(Owned&'))
production = production.replace('/*reset_prefix*/', reset_prefix)
production = production.replace('/*access_functions*/', '\n'.join(function(access, signature) for signature in [
    'static bool Acquire(', 'void Mounted(',
]))
assert '@' not in production
with TemporaryDirectory(prefix='race-garage-ownership-') as directory:
    cpp = Path(directory) / 'test.cpp'
    cpp.write_text(production)
    for name, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-multichar', '-I', str(ROOT), *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

# lifecycle wiring complements the executable engine-boundary tests above
core = (ROOT / 'Drivables.cpp').read_text()
for signature, call in [
    ('void OnWorldReset(bool loadingSave)', 'VehicleGarage::OnWorldReset(loadingSave)'),
    ('void SerSave(', 'VehicleGarage::Save(ser)'),
    ('void SerLoad(', 'VehicleGarage::PrepareLoad()'),
    ('void ClearPersist(', 'VehicleGarage::ClearPersistent(loadingSave)'),
    ('void OnPostLoad(bool succeeded)', 'VehicleGarage::OnPostLoad(succeeded)'),
]:
    assert call in function(core, signature), (signature, call)
loaded = function(core, 'void OnPostLoad(bool succeeded)')
assert loaded.index('Racing::OnPostLoad(succeeded)') < loaded.index('VehicleAccess::OnPostLoad(succeeded)')
assert 'Racing::OnWorldReset(loadingSave)' in function(core, 'void OnWorldReset(bool loadingSave)')
assert 'type == VehicleGarage::kRecordType' in function(core, 'void SerLoad(')
assert 'VehicleGarage::Load(ser, version, length)' in function(core, 'void SerLoad(')
assert 'VehicleGarage::Forget(refID)' in function(access, 'void Forget(')
assert 'CleanupLoans()' in function(racing, 'void Update(float dt)')
project = (ROOT / 'DrivablesNVSE.vcxproj').read_text()
for source in ('VehicleGarage.cpp', 'VehicleGarageDelivery.cpp'):
    assert source in project
print('PASS garage lifecycle, race failed-load ordering, cleanup update and project integration')
