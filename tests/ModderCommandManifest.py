#!/usr/bin/env python3
"""check public names, opcodes, reference requirements and return metadata."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
legacy_source = (root / 'commands/DrvCommands.cpp').read_text()
modder = (root / 'commands/ModderCommands.cpp').read_text()
legacy = legacy_source.split('bool RegisterDrvCommands(')[1].split('void DrvCommandsInitEvents')[0]
old = re.findall(r'Register(?:Typed)?Command\(&kCommandInfo_(\w+)', legacy)
expected_old = '''DrvStartRide DrvStartRideTo DrvStartChase DrvStopRide
DrvGetRideState DrvGetRideDriver DrvGetRideTarget DrvSetRideSpeed
DrvSetRideAggression DrvRepairVehicle DrvRefuel DrvGetPlayerVehicle
DrvGetVehicleHealth DrvGetFuel DrvSetFuel DrvSpawnVehicle DrvMount
DrvDismount DrvRecoverVehicle DrvDamageVehicle DrvPopTyre DrvSetVehicleLocked
DrvSetHorseTack DrvAddDriver DrvStartEncounter DrvGetEncounterAlive
DrvSetVehicleFault DrvHasVehicleFault DrvSetVehicleRestoration
DrvRestoreVehicle DrvStartRace DrvEndRace DrvReserved42F8 DrvHorseCrap
IsDriving IsRiding'''.split()
assert old == expected_old, 'existing opcodes changed'

batches = [
    ('RegisterVehicleQueryCommands', '''DrvGetActorVehicle DrvGetVehicleDriver
IsPassenger IsInVehicle IsDrivable DrvGetVehicleType DrvGetPassengerCount
DrvGetPassenger'''.split()),
    ('RegisterVehicleStateCommands', '''DrvGetVehicleSpeed IsEngineRunning
IsVehicleLocked IsVehicleOccupied IsVehicleWrecked DrvGetVehicleCondition
DrvGetFuelCapacity CanUseVehicle DrvGetVehicleUseFailure'''.split()),
    ('RegisterHorseCommands', '''DrvGetActiveHorse IsStabled DrvGetHorseCommand
DrvSetHorseCommand DrvGetHorseBond DrvGetHorseTrait DrvGetHorseStamina
IsHorsePanicking DrvSetHorseName DrvReserved4316 DrvSetHorseBond'''.split()),
]
forms = {'DrvGetActorVehicle', 'DrvGetVehicleDriver', 'DrvGetPassenger', 'DrvGetActiveHorse'}
actions = {'DrvSetHorseCommand', 'DrvSetHorseName', 'DrvReserved4316', 'DrvSetHorseBond'}
#removed commands keep their slot as a no-op so later opcodes never move
reserved = {'DrvReserved42F8': (0x42F8, legacy_source), 'DrvReserved4316': (0x4316, modder)}
new = []
for function, expected in batches:
    registration = modder.split('bool ' + function + '(')[1].split('\n\t}\n')[0]
    names = re.findall(r'Register(?:Typed)?Command\(&kCommandInfo_(\w+)', registration)
    assert names == expected, function
    assert function + '(nvse)' in legacy, function + ' not called'
    for name in names:
        if name in forms:
            assert f'RegisterTypedCommand(&kCommandInfo_{name}, kRetnType_Form)' in registration, name
        macro = re.search(r'(DEFINE_\w+)\(' + name + r',\s*(\d+),\s*(\w+)\)', modder)
        assert macro, name
        kind, parent, params = macro.groups()
        assert int(parent) == (name not in ('DrvGetActiveHorse', 'DrvReserved4316')), name
        if name not in forms | actions:
            assert kind == 'DEFINE_CMD_COND_PLUGIN', name
        if name == 'DrvSetHorseName':
            assert kind == 'DEFINE_COMMAND_PLUGIN_EXP', name
            assert 'kNVSEParamType_String' in modder.split('kParams_Name[]')[1].split(';')[0]
    new.extend(names)

assert len(new) == 28 and len(set(new)) == 28
all_names = old + new
assert len(set(all_names)) == len(all_names)
assert 0x42D8 + len(all_names) - 1 <= 0x4317, 'reserved opcode range exhausted'
assert 0x42D8 + len(old) == 0x42FC
assert 0x42D8 + len(all_names) - 1 == 0x4317
assert 'kParamType_Float' in modder.split('kParams_Bond[]')[1].split(';')[0]
for name, (opcode, text) in reserved.items():
    assert 0x42D8 + all_names.index(name) == opcode, name
    assert f'DEFINE_COMMAND_PLUGIN({name}, 0, nullptr);' in text, name
    assert f'bool Cmd_{name}_Execute(COMMAND_ARGS) {{ *result = 0; return true; }}' in text, name
for removed in ('DrvDeformVehicle', 'DrvDumpHorseCollision', 'DrvHorseCoatPreview'):
    assert f'kCommandInfo_{removed}' not in legacy_source + modder, removed
for index, name in enumerate(all_names):
    if name in new:
        print(f'{0x42D8 + index:#06x} {name}')
print(f'{len(all_names)} of {0x4317 - 0x42D8 + 1} reserved opcodes used; 28 additions verified')
