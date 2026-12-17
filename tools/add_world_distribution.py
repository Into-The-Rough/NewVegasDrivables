"""Author preference-controlled vehicle placements."""
import json
import math
import struct
import sys
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp, manifest_records, manifest_blob_records, update_metadata, value_bytes, write_atomic

ROOT = Path(__file__).resolve().parents[1]
ESM = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm')
REPCONN_FLEA = 0x01000E1A
VANILLA_HIGHWAYMAN = 0x0015492B
HIGHWAYMAN_PARENT = 0x01000CAB
HIGHWAYMAN_WRECK_BASE = 0x01000CAC
HOTROD_COVER_BASE = 0x01000CB5
HOTROD_COVER = 0x01000CB6
HOTROD_COVER_PARENT = 0x01000CB7
INTERCEPTOR_COVER_BASE = 0x01000CC2
INTERCEPTOR_COVER = 0x01000CC3
INTERCEPTOR_COVER_PARENT = 0x01000CC4
ARMOURED_COVERS = (
    (0x01000CE0, 0x01000CE2, 0x01000CE3, 0x01000CE4, 'MarineAPC', 'Covered Marine APC',
     'covered_apc.nif', (-286, -169, 2, 286, 169, 237)),
    (0x01000CD0, 0x01000CD2, 0x01000CD3, 0x01000CD4, 'CommonwealthTank', 'Covered Commonwealth Tank',
     'covered_commonwealth_tank.nif', (-236, -151, 0, 321, 151, 187)),
    (0x01000CC7, 0x01000CD5, 0x01000CD6, 0x01000CD7, 'Pershing', 'Covered M26 Pershing',
     'covered_pershing.nif', (-257, -151, 0, 399, 151, 283)),
)
#native scenery ref, enable parent, vanilla static base it must still carry
TRUCK_REPLACEMENTS = ((0x0016AF5F, 0x01000CB9, 0x0014128B), (0x001698C7, 0x01000CBB, 0x0014128B),
                      (0x00143E7A, 0x01000D73, 0x0017221B), (0x00143E79, 0x01000D75, 0x0017221B),
                      (0x00145EAB, 0x01000D77, 0x0017221B),
                      (0x0014ED26, 0x01000D79, 0x0014EB51), (0x0014ED25, 0x01000D7B, 0x0014EB51))
#converted trucks turn the source by pi and sit on their tyre floor, this far below the native origin
TRUCK_SWAPS = {
    0x0017221B: (0x01000CF7, -24.349945068359375, {0x00143E7A: (0x01000D72, 'DrvSearchlightArmyTruckAREF'),
                                                   0x00143E79: (0x01000D74, 'DrvSearchlightArmyTruckBREF'),
                                                   0x00145EAB: (0x01000D76, 'DrvSearchlightArmyTruckCREF')}),
    0x0014EB51: (0x01000CFC, -22.742408752441406, {0x0014ED26: (0x01000D78, 'DrvSearchlightFireEngineAREF'),
                                                   0x0014ED25: (0x01000D7A, 'DrvSearchlightFireEngineBREF')}),
}
VANILLA_VERTIBIRD = 0x001546D8
VERTIBIRD_PARENT = 0x01000C60
VANILLA_PLANE = 0x0013DA1A
PLANE_PARENT = 0x01000C44
WORLD_CELLS = {0xDA726: 0x846EA, 0x12D94D: 0x12DA7A, 0x148C05: 0x159B3E,
               0x10BEEA: 0x10D903, 0x13B308: 0x13B310}
PLACEMENT_WORLDS = {0x01000C45: 0x12D94D, 0x01000C47: 0x12D94D,
                    0x01000C4B: 0x148C05, 0x01000C4D: 0x10BEEA,
                    0x01000C55: 0x148C05, 0x01000C57: 0x148C05,
                    0x01000CAD: 0x13B308}
PLACEMENTS = (
    (0x01000C40, 0x01000C41, 'DrvPrimmBicycleREF', 0x01000AE6,
     (-53610.0, -53660.0, 5824.0, math.pi / 2, 0.0, 0.0)),
    (0x01000C42, 0x01000C43, 'DrvGoodspringsMotorbikeREF', 0x01000AE9,
     (-67960.0, 2890.0, 8368.0, math.radians(75), 0.0, 0.0)),
    (0x01000C45, 0x01000C46, 'DrvFreesideNorthSkateboardREF', 0x01000AEF,
     (7798.0, 7308.0, 1034.0, 0.0, 0.0, math.radians(110))),
    (0x01000C47, 0x01000C48, 'DrvFreesideEastSkateboardREF', 0x01000AEF,
     (9880.0, -5860.0, 1034.0, 0.0, 0.0, 0.0)),
    (0x01000C49, 0x01000C4A, 'DrvNellisSchoolSkateboardREF', 0x01000AEF,
     (28690.0, 141550.0, 4275.0, 0.0, 0.0, 0.0)),
    (0x01000C4B, 0x01000C4C, 'DrvWestsidePogoREF', 0x01000B2A,
     (-23110.0, 22670.0, 10024.5, 0.0, math.pi / 2, 0.0)),
    (0x01000C4D, 0x01000C4E, 'DrvFreesideUnicycleREF', 0x01000AF6,
     (-2650.0, 2050.0, 1050.0, math.pi / 2, math.radians(-100), 0.0)),
    (0x01000C4F, 0x01000C50, 'DrvElDoradoRustyCarREF', 0x01000AF3,
     (40810.0, -330.0, 5362.0, 0.0, 0.0, math.radians(150))),
    (0x01000C51, 0x01000C52, 'DrvSearchlightPatrolCarREF', 0x01000B10,
     (29708.68, -95610.68, 7077.86, math.radians(-5.351244), math.radians(-1.046869), 0.0)),
    (0x01000C53, 0x01000C54, 'DrvMedicalClinicWheelchairREF', 0x01000B01,
     (1820.0, 108250.0, 4355.0, 0.0, 0.0, math.pi / 2)),
    (0x01000C55, 0x01000C56, 'DrvMcCarranWheelchairREF', 0x01000B01,
     (6900.0, -17015.0, 10067.5, 0.0, 0.0, math.pi)),
    (0x01000C57, 0x01000C58, 'DrvMcCarranBicycleREF', 0x01000AE6,
     (-1772.3446, -15985.5179, 10077.6438,
      math.radians(-1.368443), math.radians(16.463702), math.radians(240.724830))),
    (0x01000C16, 0x01000C59, 'DrvCottonwoodBoatREF', 0x01000C14,
     (66500.0, -91285.0, -2368.0, 0.0, 0.0, 0.0)),
    (0x01000C5A, 0x01000C5B, 'DrvCampGolfCartREF', 0x01000B14,
     (34650.0, 67600.0, 3716.0, 0.0, 0.0, math.radians(28))),
    (0x01000C5F, VERTIBIRD_PARENT, 'DrvCrashedVertibirdREF', 0x01000B49,
     (5262.94, -122491.94, 7538.0, math.radians(39.981919),
      math.radians(30.315419), math.radians(236.770253))),
    (0x01000C5D, 0x01000C5E, 'DrvHighwayPatrolCarREF', 0x01000B10,
     (-64340.0, -73744.0, 5265.46, math.radians(1.355866),
      math.radians(-2.497254), math.radians(177.498214))),
    (0x01000CA3, 0x01000CA4, 'DrvJunction15CorvegaREF', 0x01000AFB,
     (-20150.0, 27350.0, 4345.8848, -0.016426673, 0.030701363, 3.683189631)),
    (0x01000C3B, 0x01000CA5, 'DrvNellisB29REF', 0x01000C39,
     (37935.5, 133281.3, 4350.0, 0.0, 0.0, math.radians(25) - math.pi / 2)),
    (0x01000CA6, 0x01000CA7, 'DrvBonnieSpringsBuggyREF', 0x01000ADB,
     (-58130.0, 40010.0, 4263.974054935, -0.062946932, 0.010586338, -0.150000000)),
    (0x01000CAA, HIGHWAYMAN_PARENT, 'DrvWreckedHighwaymanREF', 0x01000B03,
     (28000.0, -58000.0, 6067.0, 0.0, 0.0, 0.0)),
    (0x01000CA8, 0x01000CA9, 'DrvBrooksType736REF', 0x01000AF8,
     (-59168.85, 139981.75, 4316.95, 0.039713068, 0.046322347, math.radians(96.42))),
    (0x01000CAD, 0x01000CAE, 'DrvVault21HopperREF', 0x01000B26,
     (-1560.0, -3450.0, 1025.0, 0.0, 0.0, 0.0)),
    (0x01000CAF, 0x01000CB0, 'DrvNovacHopperREF', 0x01000B26,
     (25040.0, -32110.0, 6986.990917968751, 0.0, 0.0, 0.0)),
    (0x01000CB3, 0x01000CB4, 'DrvRaulsHotrodREF', 0x01000ADF,
     (28250.000000000, 103725.000000000, 5077.452634670, -0.009190219, 0.070392707, 3.141592654)),
    (0x01000CB8, 0x01000CB9, 'DrvJunction15TruckREF', 0x01000AFE,
     (-17247.974609375000, 25295.464843750000, 4918.227006491344, 0.059666524350, 0.043363750159, 4.570796283084)),
    (0x01000CBA, 0x01000CBB, 'DrvPowderCampTruckREF', 0x01000AFE,
     (-55509.359848704371, -22577.120615603329, 6127.163894688045, 0.023566593242, -0.048567187951, 2.041595307989)),
    (0x01000CBC, 0x01000CBD, 'DrvPrimmDeathCarREF', 0x01000B17,
     (-53240.0, -51900.0, 5797.124736095475, 0.0014792569915465, 0.04516585431206553, 4.71238898038469)),
    (0x01000CC0, 0x01000CC1, 'DrvGypsumInterceptorREF', 0x01000C8A,
     (38050.0, 87555.0, 4054.2790517459166, 0.0009302913472327023, -0.04479836346896006, 0.0)),
    (0x01000CC5, 0x01000CC6, 'DrvHorowitzDeSotoREF', 0x01000C8C,
     (-47720.0, 128650.0, 4251.968438891749, -0.13632553051976176, 0.13328118405108777, 1.5707963267948966)),
    (0x01000CC7, 0x01000CC8, 'DrvNuclearTestPershingREF', 0x01000C66,
     (-9024.472557971967, -119274.91787138836, 9865.01419644364, -0.0002173890054330482, -0.00021779539907938183, -2.356194490192345)),
    (0x01000CC9, 0x01000CCA, 'DrvAlienReconCraftREF', 0x01000C6A,
     (-44500, 140650, 4932.158850632198, 0.013132556072708298, 0.022390039418819004, 0.0)),
    (0x01000CD0, 0x01000CD1, 'DrvHeliosCommonwealthTankREF', 0x01000C6F,
     (19936.64, -8131.46, 5459.81, 0.0, 0.0, math.radians(163.41 - 90))),
    (0x01000CE0, 0x01000CE1, 'DrvQuarryMarineAPCREF', 0x01000C72,
     (-41653.36, 18031.71, 5744.22, 0.059180027140990785, -0.007438251997539194, 3.141592653589793)),
    (0x01000CE6, 0x01000CE7, 'DrvCottonwoodChariotREF', 0x01000BAD,
     (62180, -87300, -1727.0275955696534, -7.973461894275701e-08, -0.000389295883648237, 0)),
    #dormant storage; native reward moves this ref to Big MT before enabling it
    (0x01000CB1, 0x01000CB2, 'DrvOwbHoverBikeREF', 0x01000B2D,
     (0.0, 0.0, -30000.0, 0.0, 0.0, math.pi / 2)),
    #wooden carts beside the 188 water brahmin and at grub n' gulp, m8a1 trailers at the ncr camps
    (0x01000D20, 0x01000D21, 'Drv188WoodenCartREF', 0x01000D11,
     (31949.0, 31829.0, 5490.0, 0.0, 0.0, math.radians(8.42))),
    (0x01000D22, 0x01000D23, 'DrvGrubGulpWoodenCartREF', 0x01000D11,
     (8100.0, 59220.0, 4216.0, 0.0, 0.0, math.radians(95))),
    (0x01000D24, 0x01000D25, 'DrvForlornHopeTrailerREF', 0x01000D10,
     (59950.0, -12250.0, 5435.0, 0.0, 0.0, 0.0)),
    (0x01000D26, 0x01000D27, 'DrvCampGolfTrailerREF', 0x01000D10,
     (31350.0, 64250.0, 3342.0, 0.0, 0.0, math.pi / 2)),
)


def sub(kind, data):
    return {'type': kind, 'hex': data.hex()}


def reference(fid, name, base, pose, parent=None):
    result = {'signature': 'REFR', 'form_id': f'{fid:08X}', 'editor_id': name,
              'flags': '00000400', 'revision': '00000000', 'version': 15, 'unknown': 0,
              'subrecords': [{'type': 'EDID', 'text': name + '\0'},
                             sub('NAME', struct.pack('<I', base))]}
    if parent:
        result['subrecords'].append(sub('XESP', struct.pack('<II', parent, 0)))
    else:
        result['flags'] = '00000C00'
    result['subrecords'].append(sub('DATA', struct.pack('<6f', *pose)))
    return result


def apply(manifest, esm):
    records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    blob_ids = {fid for _, fid in manifest_blob_records(manifest)}
    assert not blob_ids.intersection((0x01000CAD, 0x01000CAE, 0x01000CAF, 0x01000CB0)), 'occupied Hopper form id'
    assert not blob_ids.intersection((0x01000CB1, 0x01000CB2)), 'occupied OWB reward form id'
    assert not blob_ids.intersection((0x01000CB3, 0x01000CB4)), 'occupied Hotrod form id'
    assert not blob_ids.intersection((HOTROD_COVER_BASE, HOTROD_COVER, HOTROD_COVER_PARENT)), 'occupied Hotrod cover id'
    assert not blob_ids.intersection(range(0x01000CB8, 0x01000CBC)), 'occupied Flatbed Truck form id'
    assert not blob_ids.intersection(range(0x01000CC0, 0x01000CC5)), 'occupied Interceptor form id'
    assert not blob_ids.intersection((0x01000CC5, 0x01000CC6)), 'occupied DeSoto form id'
    assert not blob_ids.intersection((0x01000CC7, 0x01000CC8)), 'occupied Pershing form id'
    assert not blob_ids.intersection(range(0x01000CC9, 0x01000CD0)), 'occupied alien recovery form id'
    assert not blob_ids.intersection(range(0x01000CD0, 0x01000CDA)), 'occupied covered tank form id'
    assert not blob_ids.intersection(range(0x01000CE0, 0x01000CE9)), 'occupied quarry/cove form id'
    assert not blob_ids.intersection(range(0x01000D72, 0x01000D7C)), 'occupied Searchlight truck form id'
    worlds = next(g for g in manifest['groups'] if g['signature'] == 'WRLD')['records']

    def clone_native(fid):
        native, subs = esm.read_record(fid)
        result = {'signature': native.type, 'form_id': f'{fid:08X}',
                  'flags': f'{native.flags & ~0x40000:08X}', 'revision': '00000000',
                  'version': 15, 'unknown': 0,
                  'subrecords': [sub(s.type, s.data) for s in subs if s.type != 'OFST']}
        if native.edid:
            result['editor_id'] = native.edid
        records[fid] = result
        return result

    def group(fid, kind, **children):
        return {'header_hex': struct.pack('<4I', fid, kind, 0, 0).hex(), **children}

    for world, cell in WORLD_CELLS.items():
        if world in records:
            #master-file offset tables cannot be reused in this plugin
            records[world]['subrecords'] = [s for s in records[world]['subrecords'] if s['type'] != 'OFST']
            continue
        native_world = clone_native(world)
        native_cell = clone_native(cell)
        native_cell['children'] = [group(cell, 6, records=[], groups=[group(cell, 8, records=[])])]
        native_world['children'] = [group(world, 1, records=[native_cell])]
        worlds.append(native_world)

    persistent = {world: records[cell]['children'][0]['groups'][0]['records']
                  for world, cell in WORLD_CELLS.items()}

    def put(record, world=0xDA726):
        fid = int(record['form_id'], 16)
        target = persistent[world]
        old = records.get(fid)
        if old and old.get('editor_id') != record.get('editor_id'):
            raise ValueError(f'occupied form id {fid:08X}')
        if old and old not in target:
            raise ValueError(f'unexpected group for {fid:08X}')
        if old:
            target[target.index(old)] = record
        else:
            target.append(record)
        records[fid] = record

    assert REPCONN_FLEA not in blob_ids, 'occupied REPCONN Flea form id'
    flea = reference(REPCONN_FLEA, 'DrvFusionFleaRepconnREF', 0x01000E17,
                     (1120.0, 40335.0, 4462.0, 0.0, 0.0, math.pi / 2))
    flea['flags'] = '00000400'
    put(flea)

    #the camp golf cart is the golf cart itself, the base record it once had is retired and its id stays unused
    retired = records.get(0x01000C5C)
    if retired:
        if retired.get('editor_id') != 'DrvCampGolfCart':
            raise ValueError('occupied camp golf base id')
        next(g['records'] for g in manifest['groups'] if g['signature'] == 'CONT').remove(retired)
        del records[0x01000C5C]

    for fid, parent, name, base, pose in PLACEMENTS:
        world = PLACEMENT_WORLDS.get(fid, 0xDA726)
        put(reference(parent, name + 'Enable', 0x34, pose), world)
        vehicle = reference(fid, name, base, pose, parent)
        if fid == 0x01000C5A:
            vehicle['subrecords'].insert(-1, sub('XOWN', struct.pack('<I', 0xA46E7)))
        if fid in (0x01000CB1, 0x01000CC9):
            vehicle['subrecords'].insert(-1, sub('XOWN', struct.pack('<I', 0x7)))
        put(vehicle, world)

    alien_arrival = reference(0x01000CCB, 'DrvAlienReconArrival', 0x3B,
                              (-44500, 140000, 4942.75, 0, 0, 0))
    alien_arrival['flags'] = '00000400'
    put(alien_arrival)

    hotrod_pose = next(pose for fid, _, _, _, pose in PLACEMENTS if fid == 0x01000CB3)
    put(reference(HOTROD_COVER_PARENT, 'DrvCoveredHotrodEnable', 0x34, hotrod_pose))
    put(reference(HOTROD_COVER, 'DrvCoveredHotrodREF', HOTROD_COVER_BASE, hotrod_pose, HOTROD_COVER_PARENT))
    covered = {'signature': 'ACTI', 'form_id': f'{HOTROD_COVER_BASE:08X}',
               'editor_id': 'DrvCoveredHotrod', 'flags': '00000000', 'revision': '00000000',
               'version': 15, 'unknown': 0, 'subrecords': [
                   sub('EDID', b'DrvCoveredHotrod\0'), sub('OBND', struct.pack('<6h', -135, -90, -8, 135, 90, 112)),
                   sub('FULL', b'Covered Hotrod\0'), sub('MODL', b'drivables\\clutter\\covered_hotrod.nif\0'),
                   sub('XATO', b'Inspect\0')]}
    activators = next(g['records'] for g in manifest['groups'] if g['signature'] == 'ACTI')
    old_cover = records.get(HOTROD_COVER_BASE)
    if old_cover:
        assert old_cover.get('editor_id') == 'DrvCoveredHotrod', 'occupied covered car base id'
        activators[activators.index(old_cover)] = covered
    else:
        activators.append(covered)

    interceptor_pose = next(pose for fid, _, _, _, pose in PLACEMENTS if fid == 0x01000CC0)
    put(reference(INTERCEPTOR_COVER_PARENT, 'DrvCoveredInterceptorEnable', 0x34, interceptor_pose))
    interceptor_cover = reference(INTERCEPTOR_COVER, 'DrvCoveredInterceptorREF', INTERCEPTOR_COVER_BASE,
                                  interceptor_pose, INTERCEPTOR_COVER_PARENT)
    interceptor_cover['subrecords'].insert(-1, sub('XSCL', struct.pack('<f', 1.55)))
    put(interceptor_cover)
    interceptor_base = deepcopy(covered)
    interceptor_base.update(form_id=f'{INTERCEPTOR_COVER_BASE:08X}', editor_id='DrvCoveredInterceptor')
    for entry in interceptor_base['subrecords']:
        if entry['type'] == 'EDID':
            entry.update(sub('EDID', b'DrvCoveredInterceptor\0'))
        elif entry['type'] == 'FULL':
            entry.update(sub('FULL', b'Covered Vehicle\0'))
    old = records.get(INTERCEPTOR_COVER_BASE)
    if old:
        assert old.get('editor_id') == 'DrvCoveredInterceptor', 'occupied Interceptor cover base'
        activators[activators.index(old)] = interceptor_base
    else:
        activators.append(interceptor_base)

    for vehicle, base_id, ref_id, parent_id, editor, title, model, bounds in ARMOURED_COVERS:
        pose = next(pose for fid, _, _, _, pose in PLACEMENTS if fid == vehicle)
        name = 'DrvCovered' + editor
        put(reference(parent_id, name + 'Enable', 0x34, pose))
        put(reference(ref_id, name + 'REF', base_id, pose, parent_id))
        base = {'signature': 'ACTI', 'form_id': f'{base_id:08X}', 'editor_id': name,
                'flags': '00000000', 'revision': '00000000', 'version': 15, 'unknown': 0,
                'subrecords': [sub('EDID', (name + '\0').encode()),
                    sub('OBND', struct.pack('<6h', *bounds)), sub('FULL', (title + '\0').encode()),
                    sub('MODL', ('drivables\\clutter\\' + model + '\0').encode()), sub('XATO', b'Inspect\0')]}
        old = records.get(base_id)
        if old:
            assert old.get('editor_id') == name, 'occupied tank cover base'
            activators[activators.index(old)] = base
        else:
            activators.append(base)
    for fid, name, pose in (
        (0x01000CE5, 'DrvQuarryAPCArrival', (-41653.36, 17631.71, 5723.316875, 0, 0, 0)),
        (0x01000CE8, 'DrvCottonwoodChariotArrival', (62200, -87560, -1718, 0, 0, 0)),
        (0x01000CD8, 'DrvHeliosTankArrival', (19520, -8130, 5471, 0, 0, math.pi / 2)),
        (0x01000CD9, 'DrvPershingTankArrival', (-9400, -119200, 9875, 0, 0, 0.7853981633974483)),
    ):
        arrival = reference(fid, name, 0x3B, pose)
        arrival['flags'] = '00000400'
        put(arrival)

    for native_id, parent, base in TRUCK_REPLACEMENTS:
        native, subs = esm.read_record(native_id)
        native_subs = {s.type: s.data for s in subs}
        assert native.type == 'REFR' and native.flags == 0
        assert set(native_subs) == {'NAME', 'DATA'}, 'inspect truck links before replacing scenery'
        assert struct.unpack('<I', native_subs['NAME'])[0] == base
        if base in TRUCK_SWAPS:
            #the drivable stands where the static stood, heading corrected, origin on the tyre floor
            vehicle_base, ground, vehicles = TRUCK_SWAPS[base]
            pose = list(struct.unpack('<6f', native_subs['DATA']))
            pose[2] += ground
            pose[5] = (pose[5] + math.pi) % (2 * math.pi)
            vehicle = vehicles[native_id]
            put(reference(parent, vehicle[1].replace('REF', 'Enable'), 0x34, pose))
            put(reference(vehicle[0], vehicle[1], vehicle_base, pose, parent))
        scenery = {'signature': 'REFR', 'form_id': f'{native_id:08X}',
                   'flags': '00000400', 'revision': '00000000', 'version': 15, 'unknown': 0,
                   'subrecords': [sub(s.type, s.data) for s in subs if s.type != 'DATA']}
        scenery['subrecords'] += [sub('XESP', struct.pack('<II', parent, 1)),
                                  sub('DATA', native_subs['DATA'])]
        put(scenery)

    native, subs = esm.read_record(VANILLA_PLANE)
    native_subs = {s.type: s.data for s in subs}
    assert native.type == 'REFR' and native.flags == 0
    assert set(native_subs) == {'NAME', 'DATA'}, 'inspect new vanilla plane links before overriding'
    assert struct.unpack('<I', native_subs['NAME'])[0] == 0xEDDC1
    pose = list(struct.unpack('<6f', native_subs['DATA']))
    assert abs(pose[3]) < .001 and abs(pose[4]) < .001
    #the drivable conversion maps vertices to (-y, x, z + 22)
    pose[2] -= 22.0
    pose[5] += math.pi / 2
    put(reference(PLANE_PARENT, 'DrvSearchlightPlaneEnable', 0x34, pose))
    plane = deepcopy(records[0x01000C1D])
    plane['flags'] = '00000400'
    plane['subrecords'] = [s for s in plane['subrecords'] if s['type'] not in ('XESP', 'DATA')]
    plane['subrecords'] += [sub('XESP', struct.pack('<II', PLANE_PARENT, 0)),
                            sub('DATA', struct.pack('<6f', *pose))]
    put(plane)
    #promote this one scenery ref into the world persistent group; its base and pose stay intact
    scenery = {'signature': 'REFR', 'form_id': f'{VANILLA_PLANE:08X}',
               'flags': '00000400', 'revision': '00000000', 'version': 15, 'unknown': 0,
               'subrecords': [sub(s.type, s.data) for s in subs if s.type != 'DATA']}
    scenery['subrecords'] += [sub('XESP', struct.pack('<II', PLANE_PARENT, 1)),
                              sub('DATA', native_subs['DATA'])]
    put(scenery)
    native, subs = esm.read_record(VANILLA_VERTIBIRD)
    native_subs = {s.type: s.data for s in subs}
    assert native.type == 'REFR' and native.flags == 0
    assert set(native_subs) == {'NAME', 'DATA'}, 'inspect new crash-site links before overriding'
    assert struct.unpack('<I', native_subs['NAME'])[0] == 0x167F11
    scenery = {'signature': 'REFR', 'form_id': f'{VANILLA_VERTIBIRD:08X}',
               'flags': '00000400', 'revision': '00000000', 'version': 15, 'unknown': 0,
               'subrecords': [sub(s.type, s.data) for s in subs if s.type != 'DATA']}
    scenery['subrecords'] += [sub('XESP', struct.pack('<II', VERTIBIRD_PARENT, 1)),
                              sub('DATA', native_subs['DATA'])]
    put(scenery)
    #this private activator uses the exact original static's model and bounds
    _, wreck_subs = esm.read_record(0x16B871)
    wreck_data = {entry.type: entry.data for entry in wreck_subs}
    base = {'signature': 'ACTI', 'form_id': f'{HIGHWAYMAN_WRECK_BASE:08X}',
            'editor_id': 'DrvBuriedHighwayman', 'flags': '00000000',
            'revision': '00000000', 'version': 15, 'unknown': 0,
            'subrecords': [sub('EDID', b'DrvBuriedHighwayman\0'),
                           sub('OBND', wreck_data['OBND']), sub('FULL', b'Wrecked Highwayman\0'),
                           sub('MODL', wreck_data['MODL']), sub('XATO', b'Inspect\0')]}
    assert HIGHWAYMAN_WRECK_BASE not in {fid for _, fid in manifest_blob_records(manifest)}
    activators = next(g['records'] for g in manifest['groups'] if g['signature'] == 'ACTI')
    old_base = records.get(HIGHWAYMAN_WRECK_BASE)
    if old_base:
        assert old_base.get('editor_id') == 'DrvBuriedHighwayman', 'occupied wreck base id'
        activators[activators.index(old_base)] = base
    else:
        activators.append(base)
    native, subs = esm.read_record(VANILLA_HIGHWAYMAN)
    native_subs = {s.type: s.data for s in subs}
    assert native.type == 'REFR' and native.flags == 0
    assert set(native_subs) == {'NAME', 'DATA'}, 'inspect new Highwayman links before overriding'
    assert struct.unpack('<I', native_subs['NAME'])[0] == 0x16B871
    scenery = {'signature': 'REFR', 'form_id': f'{VANILLA_HIGHWAYMAN:08X}',
               'flags': '00000400', 'revision': '00000000', 'version': 15, 'unknown': 0,
               'subrecords': [sub('NAME', struct.pack('<I', HIGHWAYMAN_WRECK_BASE)),
                              sub('XESP', struct.pack('<II', HIGHWAYMAN_PARENT, 1)),
                              sub('DATA', native_subs['DATA'])]}
    put(scenery)
    assert not blob_ids.intersection(range(0x01000CBC, 0x01000CC0)), 'occupied Death Car form id'
    arrival = reference(0x01000CBF, 'DrvPrimmDeathCarArrival', 0x3B,
                        (-53450.0, -51900.0, 5810.0, 0.0, 0.0, math.pi / 2))
    arrival['flags'] = '00000400'
    put(arrival)
    _, native_base_subs = esm.read_record(0xD7C02)
    native_base = {s.type: s.data for s in native_base_subs}
    display_base = {'signature': 'ACTI', 'form_id': '01000CBE', 'editor_id': 'DrvPrimmDeathCarDisplay',
                    'flags': '00000000', 'revision': '00000000', 'version': 15, 'unknown': 0,
                    'subrecords': [sub('EDID', b'DrvPrimmDeathCarDisplay\0'), sub('OBND', native_base['OBND']),
                                   sub('FULL', b'Vikki and Vance Death Car\0'), sub('MODL', native_base['MODL']),
                                   sub('XATO', b'Inspect\0')]}
    old = records.get(0x01000CBE)
    if old:
        assert old.get('editor_id') == 'DrvPrimmDeathCarDisplay', 'occupied display base id'
        activators[activators.index(old)] = display_base
    else:
        activators.append(display_base)
    native, subs = esm.read_record(0xD7892)
    native_subs = {s.type: s.data for s in subs}
    assert native.type == 'REFR' and native.flags == 0 and set(native_subs) == {'NAME', 'DATA'}
    assert struct.unpack('<I', native_subs['NAME'])[0] == 0xD7C02
    display = {'signature': 'REFR', 'form_id': '000D7892', 'flags': '00000400',
               'revision': '00000000', 'version': 15, 'unknown': 0, 'subrecords': [
                   sub('NAME', struct.pack('<I', 0x01000CBE)),
                   sub('XESP', struct.pack('<II', 0x01000CBD, 1)),
                   sub('DATA', native_subs['DATA'])]}
    cell_id = 0xD7845
    cell = records.get(cell_id)
    if cell:
        target = cell['children'][0]['groups'][0]['records']
        old = records.get(0xD7892)
        assert old in target, 'unexpected casino display group'
        target[target.index(old)] = display
    else:
        assert 0xD7892 not in records, 'unexpected casino display override'
        cell = clone_native(cell_id)
        cell['children'] = [group(cell_id, 6, records=[], groups=[group(cell_id, 8, records=[display])])]
        cells = next((g for g in manifest['groups'] if g['signature'] == 'CELL'), None)
        if cells is None:
            cells = {'signature': 'CELL', 'header_hex': struct.pack('<4sIII', b'CELL', 0, 0, 0).hex(),
                     'records': [], 'groups': []}
            manifest['groups'].append(cells)
        #native cell lives in interior block 7/sub-block 5; its fields are copied verbatim
        block = next((g for g in cells.get('groups', []) if struct.unpack('<4I', bytes.fromhex(g['header_hex']))[:2] == (7, 2)), None)
        if block is None:
            block = group(7, 2, records=[], groups=[])
            cells.setdefault('groups', []).append(block)
        subblock = next((g for g in block.get('groups', []) if struct.unpack('<4I', bytes.fromhex(g['header_hex']))[:2] == (5, 3)), None)
        if subblock is None:
            subblock = group(5, 3, records=[])
            block.setdefault('groups', []).append(subblock)
        subblock['records'].append(cell)
    update_metadata(manifest)


def main():
    sys.path.insert(0, '/mnt/d/plugins/dialogue-editor')
    from esp_parser import PluginFile
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    apply(manifest, PluginFile(str(ESM)))
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
    print(f'authored {len(PLACEMENTS) + 2} world vehicles')


if __name__ == '__main__':
    main()
