#!/usr/bin/env python3

import configparser
import json
import struct
from pathlib import Path

from make_esp import build_esp, manifest_records, value_bytes
from retire_workshop_content import REMOVED, RETIRED_ENCOUNTERS, WORKSHOP_QUEST_ID
from validate_route_access import validate as validate_route_access
from add_vehicle_activation_script import SCRIPT_ID as ACTIVATION_SCRIPT, driven_hulls, uncounted

ROOT = Path(__file__).resolve().parents[1]


def validate_fusion_flea(manifest, data):
    plugin = 'New Vegas Drivables.esm'
    named = {r.get('editor_id'): r for r in manifest_records(manifest)}
    def field(record, key):
        return next(value_bytes(s) for s in record['subrecords'] if s['type'] == key)
    folder = ROOT / 'mod/config/NewVegasDrivables/addons/chryslus.flea'
    config = configparser.ConfigParser(interpolation=None)
    config.read([folder / name for name in ('pack.ini', 'vehicle.ini', 'canopy.ini')])
    assert config['Pack']['sRequiredPlugins'].split(',') == ['FalloutNV.esm', plugin]
    assert not (ROOT / 'mod/New Vegas Drivables - Fusion Flea.esp').exists(), 'the flea lives in the main plugin'
    vehicle, door = config['Vehicle restored'], config['Door canopy']
    for editor, key, signature in [('DrvFusionFlea', vehicle['sForm'], 'CONT'),
                                  ('DrvFusionFleaHulk', vehicle['sHulkID'], 'CONT'),
                                  ('DrvFusionFleaCanopy', door['sProp'], 'MSTT')]:
        r = named[editor]
        assert key == plugin + '|' + r['form_id'][2:] and r['signature'] == signature
        mesh = field(r, 'MODL').rstrip(b'\0').decode().replace('\\', '/')
        if editor == 'DrvFusionFleaHulk':
            assert mesh.lower() == 'vehicles/car10hulk.nif'
        else:
            assert (ROOT / 'mod/meshes' / mesh).is_file()
    car = named['DrvFusionFlea']
    assert int.from_bytes(field(car, 'SCRI'), 'little') == ACTIVATION_SCRIPT
    #one stands parked at the Thunderdome arrival, a persistent reference of the car
    at = data.index(b'DrvFusionFleaThunderdomeREF\0') - 30
    assert data[at:at + 4] == b'REFR' and struct.unpack_from('<I', data, at + 8)[0] & 0x400
    name = data.index(b'NAME', at)
    assert struct.unpack_from('<I', data, name + 6)[0] == int(car['form_id'], 16)


def main():
    validate_route_access(ROOT)
    manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
    data = (ROOT / 'dist/New Vegas Drivables.esm').read_bytes()
    validate_fusion_flea(manifest, data)
    assert build_esp(manifest) == data, 'manifest/ESP roundtrip'
    records = list(manifest_records(manifest))
    by_name = {r['editor_id']: r for r in records if r.get('editor_id')}
    for name in ('DrvCrowdSpectator0', 'DrvCrowdSpectator1', 'DrvCrowdSpectator2', 'DrvCrowdSpectator3', 'DrvThermalIS'):
        assert name in by_name, f'unrelated content lost: {name}'
    assert not REMOVED.intersection(by_name), 'workshop content returned'
    assert b'Rafe' not in data and b'Gibson' not in data, 'workshop text returned'
    for record in records:
        if record['signature'] in ('DIAL', 'INFO'):
            assert not any(s['type'] == 'QSTI' and value_bytes(s) == struct.pack('<I', WORKSHOP_QUEST_ID)
                           for s in record['subrecords']), 'workshop dialogue returned'
    own_ids = {int(r['form_id'], 16) for r in records}
    for record in records:
        for sub in record['subrecords']:
            if sub['type'] not in ('SCRO', 'SCRI', 'LNAM', 'QSTI', 'XOWN', 'XLKR'):
                continue
            target, = struct.unpack('<I', value_bytes(sub))
            if target >> 24 == 1:
                assert target in own_ids, f'dangling {sub["type"]} in {record.get("editor_id")}: {target:08X}'
    encounter_ids = {int(by_name[name]['form_id'], 16) for name in RETIRED_ENCOUNTERS}
    for name in RETIRED_ENCOUNTERS:
        data = next(value_bytes(s) for s in by_name[name]['subrecords'] if s['type'] == 'DATA')
        assert data[0] & 0x11 == 0, 'retired encounter must not start or run after reset'
    assert not any(s['type'] == 'LNAM' and struct.unpack('<I', value_bytes(s))[0] in encounter_ids
                   for s in by_name['DrvEncounters']['subrecords']), 'retired encounter returned to spawn registry'
    assert not any(s['type'] == 'LNAM' for s in by_name['DrvRiders']['subrecords']), 'retired riders remain active'
    journey = by_name['DrvBicycleJourney']
    journey_id = int(journey['form_id'], 16)
    assert any(s['type'] == 'LNAM' and value_bytes(s) == struct.pack('<I', journey_id)
               for s in by_name['DrvEncounters']['subrecords']), 'journey not registered with director'
    assert [struct.unpack('<I', value_bytes(s))[0] for s in by_name['DrvJourneyBicycles']['subrecords']
            if s['type'] == 'LNAM'] == [int(by_name['DrvRustyBicycle']['form_id'], 16)], 'pilot pool is bicycle only'
    source = next(s['text'] for s in by_name['DrvBicycleJourneyScript']['subrecords'] if s['type'] == 'SCTX')
    assert 'set rDrivers to DrvTrafficDrivers' in source
    drivers = by_name['DrvTrafficDrivers']
    assert drivers['signature'] == 'LVLN', 'journey uses native leveled NPC selection'
    assert not next(value_bytes(s)[0] for s in drivers['subrecords'] if s['type'] == 'LVLF') & 4, 'journey must select one rider'
    assert all(struct.unpack('<HHIHH', value_bytes(s))[3] == 1 for s in drivers['subrecords'] if s['type'] == 'LVLO')
    for setting in ('set iMaxAlive to 1', 'set iPlacement to 3', 'set iCount to 1'):
        assert setting in source, f'journey encounter missing {setting}'
    assert any(s['type'] == 'CTDA' and value_bytes(s) == struct.pack('<B3xfH2xIIII', 0, 1.0, 310, 0xDA726, 0, 0, 0)
               for s in journey['subrecords']), 'journey missing native Mojave world condition'
    pilot = configparser.ConfigParser(interpolation=None)
    pilot.read(ROOT / 'config/drivables/journeys/novac188.ini')
    assert pilot['Trip']['sQuest'] == f'New Vegas Drivables.esm:{journey_id & 0xFFFFFF:06X}'
    generated = configparser.ConfigParser(interpolation=None)
    generated.read(ROOT / 'config/drivables/journeys/novac188-auto.ini')
    assert generated['Trip']['sQuest'] == pilot['Trip']['sQuest']
    assert generated['Trip'].getint('iRevision') == 4 and generated['Trip'].getint('bApproved') == 0
    persistent = next(r for r in records if int(r['form_id'], 16) == 0x000846EA)['children'][0]['groups'][0]['records']
    for name in ('Novac', '188'):
        for kind in ('Parking', 'Activity'):
            marker = by_name[f'DrvJourney{name}{kind}']
            assert marker in persistent and int(marker['flags'], 16) & 0x400
            assert generated[name]['s'+kind] == f"New Vegas Drivables.esm:{int(marker['form_id'], 16) & 0xFFFFFF:06X}"
    assert 'DrvTrafficAnchor' not in by_name and 'DrvWorkshopMarker' not in by_name
    assert not list((ROOT / 'mod/sound/voice/New Vegas Drivables.esm').rglob('*.wav')), 'custom dialogue audio returned'
    config = configparser.ConfigParser(interpolation=None)
    config.read(ROOT / 'config/NewVegasDrivables.ini')
    driven_tracks = {name for name in config.sections() if name.startswith('Vehicle')
                     and config[name].getint('bTracked', fallback=0) and config[name].getint('bAllWheelDrive', fallback=0)}
    assert driven_tracks == {'Vehicle39', 'Vehicle41', 'Vehicle42', 'Vehicle50'}, 'tracked all-wheel drive assignment changed'
    for name in ('Vehicle39', 'Vehicle41', 'Vehicle42'):
        assert config[name].getint('bTractionControl') == 1, f'{name} needs traction control to share drive across supported track contacts'
    rolling = {name for name in config.sections() if name.startswith('Vehicle') and config[name].getint('bRollingTyreSupport', fallback=0)}
    assert rolling == {'Vehicle1', 'Vehicle2', 'Vehicle7', 'Vehicle9', 'Vehicle10', 'Vehicle11', 'Vehicle13', 'Vehicle14', 'Vehicle16', 'Vehicle34', 'Vehicle43', 'Vehicle44', 'Vehicle55', 'Vehicle56', 'Vehicle57', 'Vehicle58'}, 'rolling car tyre rollout changed'
    compliant = {name for name in config.sections() if name.startswith('Vehicle') and config[name].getint('bCompliantSuspension', fallback=0)}
    assert compliant == {'Vehicle7'}, 'compliant suspension rollout must remain Old Rusty only'
    for axle in ('F', 'R'):
        assert config['Vehicle7'].getfloat('springDroop'+axle) == config['Vehicle7'].getfloat('WheelTravelDown'+axle) == 10
    assert config['Vehicle7'].getfloat('fHkGroundKickMaxDelta') == config['Vehicle7'].getfloat('fHkGroundKickMaxUpSpeed') == 0
    assert config['Vehicle7'].getfloat('fHitchZ') == 35
    for axle in ('F', 'R'):
        assert config['Vehicle7'].getfloat('springCompression'+axle) == config['Vehicle7'].getfloat('WheelTravelUp'+axle)
    assert config["Vehicle7"].getfloat("fDynamicsCGHeight") == 43
    assert config["Vehicle7"].getfloat("fDriverSeatZ") == 20
    assert config["Vehicle7"].getfloat("fSeat1stZ") == 100
    thermal = {name for name in config.sections() if name.startswith('Vehicle') and config[name].getint('bThermalSight', fallback=0)}
    assert thermal == {'Vehicle20', 'Vehicle40', 'Vehicle41', 'Vehicle51'}, 'fleet thermal capability changed'
    from validate_fighter_jet import validate_records
    validate_records(manifest, config)
    cells = {name for name in config.sections() if name.startswith('Vehicle') and config[name].getint('bFuelCells', fallback=0)}
    assert cells == {'Vehicle13', 'Vehicle15', 'Vehicle19', 'Vehicle57'}
    coolant = {name for name in config.sections() if name.startswith('Vehicle') and config[name].getint('bReactorCoolant', fallback=0)}
    mounts = {name for name in config.sections() if name.startswith('Vehicle') and config[name].getint('bLivingMount', fallback=0)}
    horses = {name for name in mounts if config[name].getint('bHorseAppearance', fallback=0)}
    assert horses == {f'Vehicle{i}' for i in range(21, 33)} | {'Vehicle59', 'Vehicle60', 'Vehicle61'}
    assert mounts - horses == {'Vehicle66', 'Vehicle67'}
    creatures = {int(r['form_id'], 16) & 0xFFFFFF: r for r in records if r['signature'] == 'CREA'}
    creature_health = {'Vehicle66': 850, 'Vehicle67': 950}
    for name in mounts:
        creature_id = int(config[name]['sForm'].split('|')[1], 16)
        stats = next(value_bytes(s) for s in creatures[creature_id]['subrecords'] if s['type'] == 'DATA')
        health = struct.unpack_from('<h', stats, 4)[0]
        expected_health = creature_health.get(name, 1050 if config[name].getint('bMountGhoul', fallback=0) else 700)
        assert health == expected_health, name
        assert not config[name].getint('bFuel', fallback=0)
        assert name not in cells and name not in coolant
        assert config[name].getint('bMountSwimSprint') == 1
        assert config[name].getint('bMountMeleeBuffer') == 1
    assert coolant == {'Vehicle10', 'Vehicle14', 'Vehicle20', 'Vehicle44', 'Vehicle49', 'Vehicle50'}
    for name in coolant:
        assert config[name].getint('bFuel') == 1 and config[name].getfloat('fFuelCap') == 100
        assert config[name].getfloat('fFuelBase') == 0
    assert 'DrvReactorCoolant' in by_name
    for name in cells:
        assert config[name].getint('bFuel') == 1 and config[name].getfloat('fFuelCap') == 200
        assert config[name].getfloat('fFuelBase') > 0
    assert config['Vehicle20'].getint('bFuel') == 1 and not config['Vehicle20'].getint('bFuelCells', fallback=0)
    assert config['Vehicle40'].getint('bFuel') == 0 and config['Vehicle40'].getfloat('fFuelBase') == 0
    for variant, donor, section in (('DrvTrailerM8A1NCR', 'DrvTrailerM8A1', 'Vehicle47'),
                                     ('DrvVertibirdBrotherhood', 'DrvVertibird', 'Vehicle20')):
        alt, original = by_name[variant], by_name[donor]
        assert alt['form_id'] != original['form_id'], 'livery replaced its original'
        assert config[section]['sForm'] == f"New Vegas Drivables.esm|{int(original['form_id'], 16) & 0xFFFFFF:06X}"
        assert f"{int(alt['form_id'], 16) & 0xFFFFFF:06X}" in config[section]['sLiveryIDs'].split(',')
        model = lambda r: next(s['text'].rstrip('\0') for s in r['subrecords'] if s['type'] == 'MODL')
        assert model(alt) != model(original), 'livery must have its own mesh'
        assert (ROOT / 'mod/meshes' / model(alt).replace('\\', '/')).is_file()
    for section, editor in (("Vehicle8", "DrvUnicycle"), ("Vehicle12", "DrvWheelchair")):
        assert config[section].getint('bFuel') == 0
        assert config[section].getint('bOneBody') == 1
        assert int(config[section]['sForm'].split('|')[1], 16) == int(by_name[editor]['form_id'], 16) & 0xFFFFFF
    assert config["Vehicle3"].getfloat("fBaseRest") == 0
    chair = config['Vehicle12']
    for key in ("WheelTravelUpF", "WheelTravelUpR", "WheelTravelDownF", "WheelTravelDownR"):
        assert chair.getfloat(key) == 0
    assert abs(chair.getfloat('fDynamicsFrontDistance') - chair.getfloat('fProbeFrontPosX')) < 0.001
    assert abs(chair.getfloat('fDynamicsRearDistance') + chair.getfloat('fProbeRearPosX')) < 0.001
    assert config['Vehicle47'].getint('bTrailer') == 1 and config['Vehicle47'].getint('bFuel') == 0
    for section, title, low in (('Vehicle52', 'Shuriken', 0xDB0), ('Vehicle53', 'Scrambler', 0xDB4)):
        bike = config[section]
        assert bike.getint('bFuel') == 1 and bike.getfloat('fFuelBase') > 0
        assert not bike.getint('bFuelCells', fallback=0) and not bike.getint('bReactorCoolant', fallback=0)
        assert bike.getint('iNumCompanions') == 0 and bike.getfloat('fCargoLimit') == 5
        assert bike.getfloat('fLoadFree') == 350 and bike.getfloat('fMaxRiderLoad') == 0
        assert bike.getfloat('fGripHard') >= 1.7 and bike.getfloat('fGripSoft') >= 1.55
        for axle in ('F', 'R'):
            assert bike.getfloat('springCompression' + axle) == bike.getfloat('WheelTravelUp' + axle) == 14
            assert bike.getfloat('WheelBumpStart' + axle) == 6
        assert bike.getfloat('fRiderFwdOffset') == (-29 if title == 'Shuriken' else -22)
        assert bike.getfloat('fSeat1stFwd') == bike.getfloat('fRiderFwdOffset') + 10
        assert int(by_name['Drv' + title]['form_id'], 16) == 0x1000000 | low
        assert int(by_name['Drv' + title + 'Hulk']['form_id'], 16) == 0x1000000 | (low + 1)
        for suffix in ('', 'Hulk', 'BodyIdle', 'ArmsIdle'):
            record = by_name['Drv' + title + suffix]
            model = next(s['text'].rstrip('\0') for s in record['subrecords'] if s['type'] == 'MODL')
            assert (ROOT / 'mod/meshes' / model.replace('\\', '/').lower()).is_file() or any(
                str(path.relative_to(ROOT / 'mod/meshes')).lower() == model.replace('\\', '/').lower()
                for path in (ROOT / 'mod/meshes').rglob('*.kf')), model
    rusty, charged = config['Vehicle13'], config['Vehicle57']
    assert rusty.get('sLiveryIDs', '') == ''
    assert charged['sForm'] == 'New Vegas Drivables.esm|24BA75'
    assert charged['sPrompt'] == 'Drive Supercharged Highwayman'
    assert charged.getfloat('fEngineTorque') == 2 * rusty.getfloat('fEngineTorque')
    assert rusty['sAudioProfile'] == 'highwayman_standard' and charged['sAudioProfile'] == 'highwayman'
    differences = {'sform', 'sclass', 'stagline', 'sprompt', 'fenginetorque', 'saudioprofile'}
    assert dict(rusty).keys() == dict(charged).keys()
    assert all(charged[key] == rusty[key] for key in rusty if key not in differences), 'preserve Highwayman chassis, gearing, RPM curve and boost ratio'
    for editor, name in (('DrvHighwaymanClean', 'Supercharged Highwayman'),
                         ('DrvHummerNukaCola', 'Nuka-Cola Monster Truck'),
                         ('DrvHummerSunset', 'Sunset Sarsaparilla Monster Truck')):
        record = by_name[editor]
        assert next(s['text'].rstrip('\0') for s in record['subrecords'] if s['type'] == 'FULL') == name
    #a quick loot menu takes the activate key on any unscripted container with cargo, a driven hull answers through its script
    activation = struct.pack('<I', ACTIVATION_SCRIPT).hex()
    hulls = driven_hulls()
    for record in records:
        if record['signature'] != 'CONT':
            continue
        links = [s['hex'] for s in record['subrecords'] if s['type'] == 'SCRI']
        driven = int(record['form_id'], 16) & 0xFFFFFF in hulls
        assert links == ([activation] if driven else []), f"{record['editor_id']} activation script, rerun tools/add_vehicle_activation_script.py"
    #an activation script whose Activate lacks its count word swallows the player's press on every driven hull
    for record in records:
        if record['signature'] != 'SCPT':
            continue
        bare = uncounted(next((value_bytes(s) for s in record['subrecords'] if s['type'] == 'SCDA'), b''))
        assert not bare, f"{record['editor_id']} compiles {sorted(set(bare))} without a parameter count"
    print('world content passed: compatibility refs/migration removed, retired encounters disabled, links resolve, spectators/traffic retained, fuel assignments unchanged')


if __name__ == '__main__':
    main()
