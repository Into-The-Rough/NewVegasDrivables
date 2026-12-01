from pathlib import Path
import re


root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/Racing.cpp').read_text()


def function(name):
    match = re.search(r'\b'+name+r'\([^;{}]*\)\s*\{', source)
    assert match, name
    start = match.end()
    depth = 1
    for pos in range(start, len(source)):
        if source[pos] == '{': depth += 1
        if source[pos] == '}': depth -= 1
        if depth == 0:
            return re.sub(r'//[^\n]*', '', source[start:pos])
    raise AssertionError(name)


reset = function('Reset')
for mutation in ('Retire', 'RetireCar', 'StopRideByVehicle', 'SafeDeleteSpawnedRef',
                 'DeleteTemporaryReference', 'StopDriving', 'ThisCall', 'OneBody::'):
    assert mutation not in reset, f'world reset must leave reference teardown to the engine: {mutation}'
for state in ('s_gate = {}', 's_flash = {}', 'r = Racer()', 's_cleanupCount = 0', 's_resetGraphics = true'):
    assert state in reset, f'old-world identity survives reset: {state}'

retire = function('Retire')
unlink = retire.index('ThisCall<void>(kSetRefPersists, ref, false)')
destroy = retire.index('SafeDeleteSpawnedRef(ref)')
assert retire.index('owned = {}') < unlink < destroy
assert 'ref = Ref(old.id)' in retire[unlink:destroy], 'must resolve identity after cell removal'
assert 'ref->baseForm->refID == old.base' in retire[unlink:destroy]
assert not re.search(r'flags\s*[|&^]?=', retire), 'persistent flags alone do not unlink engine lists'

update = function('Update')
assert update.index('if (!playing)') < update.index('CleanupLoans()'), 'save cleanup requires the new loaded world'
cleanup = function('CleanupLoans')
assert 'Owned ref = s_loadCleanup[i]' in cleanup
assert cleanup.index('ref.id == GetPlayerVehicle()') < cleanup.index('Retire(ref)')
assert re.search(r'if\s*\(ref.id == GetPlayerVehicle\(\)\)\s*\{\s*\+\+i;\s*continue;', cleanup), 'ridden loans must remain pending'
assert cleanup.index('Retire(ref)') < cleanup.index('--s_cleanupCount')
assert 'if (epoch != s_loanEpoch) return' in cleanup[cleanup.index('Retire(ref)'):cleanup.index('--s_cleanupCount')]
assert 'if (world != SpawnedActorWorld()) return' in retire[unlink:destroy]
for name in ('GateGraphic', 'HideGraphic', 'Gates'):
    body = function(name)
    for mutation in ('Place(', 'Retire(', 'SafeDeleteSpawnedRef', 'DeleteTemporaryReference'):
        assert mutation not in body, f'fixed graphics must retain their references: {name} {mutation}'
assert 's_gate' not in function('Save') and 's_flash' not in function('Save')
assert update.index('if (!playing)') < update.index('s_resetGraphics')

print('race lifetime integration contracts: PASS (source checks; engine execution not tested)')

assert "RetireCar(" not in function("GoRemote")
assert "Spawn(" not in function("Remote") and "Spawn(" not in function("Wake")
assert "ThisCall<void>(kSetRefPersists, veh, true)" in function("Spawn")
assert "ThisCall<void>(kSetRefPersists, driver, true)" in function("Ready")

assert 'RaceParkedVehicles::Reset()' in reset
assert 'RaceParkedVehicles::Save(ser)' in function('Save')
assert 'RaceParkedVehicles::Restore()' in function('Stop')
assert update.index('if (!playing)') < update.index('RaceParkedVehicles::Update()')
traffic = function('ReadForeignTraffic')
assert traffic.index('ReadForeignCar(id, car)') < traffic.index('RaceParkedVehicles::Clear(id)')
assert 'generation != s_kickGeneration || !Active()' in traffic
assert 'parkingGeneration != s_kickGeneration' in update
core = (root/'Drivables.cpp').read_text()
assert "else if (type == 'DRPV') RaceParkedVehicles::Load(ser, version, length)" in core
print('race parking lifecycle and serialization wiring: PASS')
