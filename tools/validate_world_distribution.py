"""Check placement identity, native scenery preservation and authoring repeatability."""
import configparser
import json
import re
import struct
import sys
from copy import deepcopy

from add_world_distribution import ROOT, ESM, PLACEMENTS, PLACEMENT_WORLDS, WORLD_CELLS, VANILLA_PLANE, PLANE_PARENT, VANILLA_VERTIBIRD, VERTIBIRD_PARENT, VANILLA_HIGHWAYMAN, HIGHWAYMAN_PARENT, HIGHWAYMAN_WRECK_BASE, TRUCK_REPLACEMENTS, ARMOURED_COVERS, apply
from export_esp_manifest import export_manifest
from make_esp import build_esp, build_record, manifest_records, value_bytes


def main():
    sys.path.insert(0, '/mnt/d/plugins/dialogue-editor')
    from esp_parser import PluginFile
    esm = PluginFile(str(ESM))
    manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
    records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    output = ROOT / 'dist/New Vegas Drivables.esm'
    assert output.read_bytes() == build_esp(manifest)
    #the full plugin includes exterior world blobs; compare parsed records without flattening their groups.
    parsed = export_manifest(output)
    assert parsed['record_count'] == manifest['record_count']
    parsed_records = {r['form_id']: build_record(r) for r in manifest_records(parsed)}
    assert all(parsed_records[r['form_id']] == build_record(r) for r in records.values())
    rerun = deepcopy(manifest)
    apply(rerun, esm)
    assert build_esp(rerun) == output.read_bytes(), 'authoring must be repeatable'

    policy = (ROOT / 'drivables/WorldDistributionPolicy.h').read_text()
    for key, expected in [('kVehicleIDs', [0xC40, 0xC42, 0xC1D, 0xC45, 0xC47, 0xC49, 0xC4B, 0xC4D, 0xC4F, 0xC51, 0xC53, 0xC55, 0xC57, 0xC16, 0xC5A, 0xC5D, 0xC5F, 0xCA3, 0xC3B, 0xCA6, 0xCA8, 0xCAA, 0xCAD, 0xCAF, 0xCB1, 0xCB3, 0xCB8, 0xCBA, 0xCBC, 0xCC0, 0xCC5, 0xCC7, 0xCC9, 0xCD0, 0xCE0, 0xCE6, 0xD20, 0xD22, 0xD24, 0xD26, 0xD72, 0xD74, 0xD76, 0xD78, 0xD7A, 0xDC8, 0xDCA, 0xDA3, 0xE4A, 0xE4E, 0xE1A]),
                          ('kParentIDs', [0xC41, 0xC43, 0xC44, 0xC46, 0xC48, 0xC4A, 0xC4C, 0xC4E, 0xC50, 0xC52, 0xC54, 0xC56, 0xC58, 0xC59, 0xC5B, 0xC5E, 0xC60, 0xCA4, 0xCA5, 0xCA7, 0xCA9, 0xCAB, 0xCAE, 0xCB0, 0xCB2, 0xCB4, 0xCB9, 0xCBB, 0xCBD, 0xCC1, 0xCC6, 0xCC8, 0xCCA, 0xCD1, 0xCE1, 0xCE7, 0xD21, 0xD23, 0xD25, 0xD27, 0xD73, 0xD75, 0xD77, 0xD79, 0xD7B, 0xDC9, 0xDCB, 0xDA3, 0xE4A, 0xE4E, 0xE1A])]:
        block = re.search(rf'{key}\[kCount\] = \{{([^}}]+)\}}', policy).group(1)
        assert [int(value.strip(), 16) for value in block.split(',')] == expected

    #placements switched as their own references: placed enabled, with no enable parent
    flea = records[0x01000E1A]
    assert flea['signature'] == 'REFR' and flea['editor_id'] == 'DrvFusionFleaRepconnREF'
    assert flea in records[0x846EA]['children'][0]['groups'][0]['records']
    fields = {s['type']: value_bytes(s) for s in flea['subrecords']}
    assert int(flea['flags'], 16) == 0x400 and 'XESP' not in fields
    assert fields['NAME'] == struct.pack('<I', 0x01000E17)
    assert struct.unpack('<6f', fields['DATA'])[:3] == (1120, 40335, 4462)
    jet = {x['type'] for x in records[0x01000DA3]['subrecords']}
    assert int(records[0x01000DA3]['flags'], 16) == 0x400 and 'XESP' not in jet
    hovercraft = {x['type'] for x in records[0x01000E4A]['subrecords']}
    assert int(records[0x01000E4A]['flags'], 16) == 0x400 and 'XESP' not in hovercraft
    tandem = {x['type'] for x in records[0x01000E4E]['subrecords']}
    assert int(records[0x01000E4E]['flags'], 16) == 0x400 and 'XESP' not in tandem

    persistent_ids = {world: {int(r['form_id'], 16)
                             for r in records[cell]['children'][0]['groups'][0]['records']}
                      for world, cell in WORLD_CELLS.items()}

    def values(fid):
        r = records[fid]
        result = {s['type']: value_bytes(s) for s in r['subrecords']}
        assert len(result) == len(r['subrecords']), 'duplicate subrecord'
        return result

    for fid, parent, base in [(r[0], r[1], r[3]) for r in PLACEMENTS] + [(0x01000C1D, PLANE_PARENT, 0x01000C1B)]:
        world = PLACEMENT_WORLDS.get(fid, 0xDA726)
        assert fid in persistent_ids[world] and parent in persistent_ids[world]
        assert int(records[fid]['flags'], 16) == 0x400, 'children must not have initially-disabled flag'
        assert int(records[parent]['flags'], 16) == 0xC00, 'parent defaults off until native initialization'
        assert struct.unpack('<II', values(fid)['XESP']) == (parent, 0)
        assert struct.unpack('<I', values(fid)['NAME'])[0] == base
        assert struct.unpack('<I', values(parent)['NAME'])[0] == 0x34
        assert 'XESP' not in values(parent), 'parent must be independently controllable'
        if fid == 0x01000C5A:
            assert struct.unpack('<I', values(fid)['XOWN'])[0] == 0xA46E7
        elif fid in (0x01000CB1, 0x01000CC9):
            assert struct.unpack('<I', values(fid)['XOWN'])[0] == 7
        else:
            assert 'XOWN' not in values(fid), 'abandoned rides must be free to take'

    for fid, parent, _, _, pose in PLACEMENTS:
        assert values(fid)['DATA'] == values(parent)['DATA'] == struct.pack('<6f', *pose)

    for world, cell in WORLD_CELLS.items():
        if world == 0xDA726:
            continue
        assert records[world]['children'][0]['records'][0]['form_id'] == f'{cell:08X}'
        for fid in (world, cell):
            _, native = esm.read_record(fid)
            assert [(s.type, s.data) for s in native if s.type != 'OFST'] == [(s['type'], value_bytes(s)) for s in records[fid]['subrecords']], 'preserve native world and cell data except master-file offsets'

    _, native = esm.read_record(VANILLA_PLANE)
    original = {s.type: s.data for s in native}
    replacement = values(VANILLA_PLANE)
    assert replacement.pop('XESP') == struct.pack('<II', PLANE_PARENT, 1)
    assert replacement == original, 'preserve vanilla base and pose exactly'
    assert VANILLA_PLANE in persistent_ids[0xDA726]
    assert 0xEDDC1 not in records, 'never change the shared vanilla plane base'
    assert len([r for r in records.values() if r.get('editor_id') == 'DrvSearchlightPlaneREF']) == 1

    _, native = esm.read_record(VANILLA_VERTIBIRD)
    replacement = values(VANILLA_VERTIBIRD)
    assert replacement.pop('XESP') == struct.pack('<II', VERTIBIRD_PARENT, 1)
    assert replacement == {s.type: s.data for s in native}, 'preserve the original crash wreck for preference-off'
    assert VANILLA_VERTIBIRD in persistent_ids[0xDA726]
    assert 0x167F11 not in records, 'never change the shared vanilla vertibird base'
    assert all(fid not in records for fid in (0x1715F8, 0x176542, 0x176543,
               0x1767D9, 0x1767DA, 0x1767DB, *range(0x1745C6, 0x1745CF))), 'preserve crash-site loot, skeletons, guards and Arcade trigger'
    quest, quest_subs = esm.read_record(0xFF5DF)
    assert quest.type == 'QUST' and quest.edid == 'VMS15'
    assert 0xFF5DF not in records, 'the gate must not override Volare!'
    stage = None
    stage_flags = {}
    for entry in quest_subs:
        if entry.type == 'INDX':
            stage = struct.unpack('<H', entry.data)[0]
        elif entry.type == 'QSDT':
            stage_flags.setdefault(stage, []).append(entry.data[0])
    assert stage_flags[110] == [1]
    assert all(stage_flags[stage] == [2] for stage in (112, 114, 116, 118, 120))
    part, _ = esm.read_record(0x22109)
    assert part.type == 'MISC' and part.edid == 'SensorModule'

    _, native = esm.read_record(VANILLA_HIGHWAYMAN)
    replacement = values(VANILLA_HIGHWAYMAN)
    assert replacement.pop('XESP') == struct.pack('<II', HIGHWAYMAN_PARENT, 1)
    original = {s.type: s.data for s in native}
    assert replacement.pop('DATA') == original['DATA'], 'keep the exact buried wreck pose'
    assert replacement == {'NAME': struct.pack('<I', HIGHWAYMAN_WRECK_BASE)}
    _, donor_subs = esm.read_record(0x16B871)
    donor = {s.type: s.data for s in donor_subs}
    base = values(HIGHWAYMAN_WRECK_BASE)
    assert records[HIGHWAYMAN_WRECK_BASE]['signature'] == 'ACTI'
    assert base['MODL'] == donor['MODL'] and base['OBND'] == donor['OBND']
    assert base['XATO'] == b'Inspect\0' and 'SCRI' not in base
    assert set(base) == {'EDID', 'OBND', 'FULL', 'MODL', 'XATO'}
    assert VANILLA_HIGHWAYMAN in persistent_ids[0xDA726]
    assert all(fid not in records for fid in (0x16B871, 0x15498E, 0x15498F, *range(0x15492C, 0x154939))), 'preserve Highwayman base, junk, loot, footlocker and map marker'
    #the camp golf cart is the golf cart itself: one base record and one profile, the retired id stays unused
    assert struct.unpack('<I', values(0x01000C5A)['NAME'])[0] == 0x01000B14 and 0x01000C5C not in records
    cfg = configparser.ConfigParser(); cfg.optionxform = str
    cfg.read(ROOT / 'config/NewVegasDrivables.ini')
    carts = [name for name in cfg.sections() if name.startswith('Vehicle') and cfg[name].get('sForm', '').endswith(('|000B14', '|000C5C'))]
    assert carts == ['Vehicle15'] and cfg['Vehicle15']['bFuel'] == cfg['Vehicle15']['bFuelCells'] == '1'
    faction, _ = esm.read_record(0xA46E7)
    assert faction.type == 'FACT' and faction.edid == 'NCRFactionNV'
    assert 0x104B11 not in records and 0x1067C9 not in records

    assert all(fid not in records for fid in (0x153404, 0x1534F3, 0x1534F4, 0x153503)), 'preserve the highway station door and wrecks'

    courier, _ = esm.read_record(0x15BC9E)
    assert courier.type == 'ACHR'
    assert 0x15BC9E not in records, 'courier must not be modified'
    assert 0x10636F not in records, 'saloon door must not be modified'
    assert 0x1282DE not in records and 0x128545 not in records, 'keep the McCarran chair and barrier intact'
    assert all(fid not in records for fid in (0x16AF60, 0x17851B, 0xED457, 0xEC583)), 'preserve the Corvega billboard, graffiti and nearby scenery'
    assert cfg['World']['bWorldCorvega'] == '1'
    assert cfg['World']['bWorldB29'] == '1'
    assert cfg['World']['bWorldApocalypticBuggy'] == '1'
    assert cfg['World']['bWorldType736'] == '1'
    assert cfg['World']['bWorldHighwayman'] == '1'
    assert cfg['World']['bWorldHopperVault21'] == '1'
    assert cfg['World']['bWorldHopperNovac'] == '1'
    assert cfg['Vehicle17']['sForm'] == 'New Vegas Drivables.esm|000B26'
    assert cfg['Vehicle17']['bFuel'] == '0'
    assert cfg['Vehicle17']['bHumanPowered'] == '1'
    assert records[0x01000B26]['signature'] == 'CONT'
    assert values(0x01000B26)['SCRI'] == struct.pack('<I', 0x01000E40)
    for fid, world, cell, grid, door in (
            (0x01000CAD, 0x13B308, 0x13B39E, (-1, -1), 0x13BB0B),
            (0x01000CAF, 0xDA726, 0x84347, (6, -8), 0x8EAE5)):
        assert fid in persistent_ids[world]
        assert cell in esm.worldspace_cells[world]
        native_cell, subs = esm.read_record(cell)
        data = {s.type: s.data for s in subs}
        assert native_cell.type == 'CELL' and not data['DATA'][0] & 1, 'Hoppers must be outside'
        assert struct.unpack('<2i', data['XCLC'][:8]) == grid
        pose = struct.unpack('<6f', values(fid)['DATA'])
        assert (int(pose[0] // 4096), int(pose[1] // 4096)) == grid
        _, subs = esm.read_record(door)
        data = {s.type: s.data for s in subs}
        assert 'XTEL' in data, 'identify the exterior gift-shop entrance'
    assert all(fid not in records for fid in (0x13B39E, 0x13BB0B, 0x116599,
               0x13B85A, 0x13B845, 0x84347, 0x8EAE5, 0x153A21, 0x8D79D)), 'preserve Hopper-site terrain, entrances, stairs, buildings and signs'
    assert cfg['Vehicle13']['sForm'] == 'New Vegas Drivables.esm|000B03'
    assert cfg['Vehicle13']['bFuelCells'] == '1'
    assert cfg['Vehicle9']['sForm'] == 'New Vegas Drivables.esm|000AF8'
    assert cfg['Vehicle9']['fFuelCap'] == '60'
    assert all(fid not in records for fid in (0xDA9B6, 0xFB667, 0xFB67F, 0x156084,
               0xFB67D, 0xFB67E, 0x1693BD, 0x1693BE, 0x1693BF, 0x17A1EF)), 'preserve Brooks buildings, silo, loot and encounter'
    assert cfg['Vehicle1']['sForm'] == 'New Vegas Drivables.esm|000ADB'
    assert cfg['Vehicle1']['fFuelCap'] == '60'
    assert all(fid not in records for fid in (0xDAD7E, 0x13D5FF, 0x13D5D3, 0x168BF9, 0x168BFA, 0x168BF3)), 'preserve Bonnie Springs terrain, buildings, road and encounters'
    assert cfg['Vehicle10']['bReactorCoolant'] == '1'
    assert cfg['World']['bWorldHotrod'] == '1'
    for fid in (0x01000CB6, 0x01000CB7):
        assert fid in persistent_ids[0xDA726]
        assert values(fid)['DATA'] == values(0x01000CB3)['DATA']
    cover, marker, base = values(0x01000CB6), values(0x01000CB7), values(0x01000CB5)
    assert records[0x01000CB5]['signature'] == 'ACTI' and 'SCRI' not in base
    assert base['XATO'] == b'Inspect\0'
    assert base['MODL'] == b'drivables\\clutter\\covered_hotrod.nif\0'
    assert struct.unpack('<I', cover['NAME'])[0] == 0x01000CB5
    assert struct.unpack('<II', cover['XESP']) == (0x01000CB7, 0)
    assert 'XESP' not in marker and int(records[0x01000CB7]['flags'], 16) == 0xC00
    assert int(records[0x01000CB6]['flags'], 16) == 0x400
    assert struct.unpack('<II', values(0x01000CB3)['XESP']) == (0x01000CB4, 0)
    assert cfg['Vehicle2']['sForm'] == 'New Vegas Drivables.esm|000ADF'
    assert cfg['Vehicle2']['fFuelCap'] == '60' and cfg['Vehicle2']['bFuel'] == '1'
    assert all(fid not in records for fid in (0xDDE8C, 0xDDE8D, 0x155A5B, 0x155A5F,
               0x15A3A4, 0x155A73, 0x155A8F, 0x15A6A4, 0xE6105)), 'preserve Raul, shack, door, garden, wreck, brahmin and terrain'
    assert cfg['World']['bWorldTruckJunction'] == cfg['World']['bWorldTruckPowder'] == '1'
    assert cfg['Vehicle11']['sForm'] == 'New Vegas Drivables.esm|000AFE'
    assert cfg['Vehicle11']['fFuelCap'] == '150' and cfg['Vehicle11']['bFuel'] == '1'
    assert cfg['World']['bWorldPershing'] == '1'
    assert cfg['World']['bWorldAlienCraft'] == '1'
    assert cfg['Vehicle40']['bFuel'] == '0' and float(cfg['Vehicle40']['fFuelBase']) == 0
    assert all(fid not in records for fid in (*range(0x174383, 0x17438C), 0x1743A2, 0x174364, 0x174365, 0xED568)), 'preserve native UFO, encounter actors, script and perk'
    arrival = values(0x01000CCB)
    assert int(records[0x01000CCB]['flags'], 16) == 0x400 and 'XESP' not in arrival
    assert struct.unpack('<I', arrival['NAME'])[0] == 0x3B
    assert 0x01000CCB in persistent_ids[0xDA726]
    assert cfg['Vehicle39']['sForm'] == 'New Vegas Drivables.esm|000C66'
    assert float(cfg['Vehicle39']['fFuelCap']) == 200 and cfg['Vehicle39']['bFuel'] == '1'
    assert all(fid not in records for fid in (0x15475B, 0x15475C, 0x15461C, 0x154739, 0x154756, 0x154755, 0x17B69B, 0x1728C6, 0x1728C5)), 'preserve nuclear site radiation, shack, door, fencing, crater and ghouls'
    _, rad_subs = esm.read_record(0x15475B)
    rad = {s.type:s.data for s in rad_subs}
    assert struct.unpack('<f',rad['XRDS'])[0] == 4000 and struct.unpack('<f',rad['XRAD'])[0] == 15
    pos = struct.unpack('<6f', values(0x01000CC7)['DATA'])
    source = struct.unpack('<6f', rad['DATA'])
    assert sum((pos[i]-source[i])**2 for i in (0,1)) < 2000**2, 'stay in the irradiated shack yard'
    assert all(fid not in records for fid in range(0x168677, 0x16868D)), 'preserve vanilla collision barriers'
    _, nav_subs = esm.read_record(0x154761)
    nav = {s.type:s.data for s in nav_subs}
    vertices = list(struct.iter_unpack('<3f', nav['NVVX']))
    def covers_position(triangle):
        points = [vertices[i] for i in triangle[:3]]
        sides = [(b[0]-a[0])*(pos[1]-a[1])-(b[1]-a[1])*(pos[0]-a[0])
                 for a,b in zip(points, points[1:]+points[:1])]
        return min(sides) >= 0 or max(sides) <= 0
    assert any(covers_position(t) for t in struct.iter_unpack('<3H3h2H', nav['NVTR'])), 'park on the vanilla navmesh beside the shack'
    _, gate_subs = esm.read_record(0x154739)
    gate = {s.type:s.data for s in gate_subs}
    assert esm.records[struct.unpack('<I', gate['NAME'])[0]].type == 'DOOR'
    assert 'ONAM' in gate and 'XLOC' not in gate, 'retain the unlocked, initially open entrance gate'
    assert cfg['World']['bWorldDeSoto'] == '1'
    assert cfg['Vehicle44']['sForm'] == 'New Vegas Drivables.esm|000C8C'
    assert float(cfg['Vehicle44']['fFuelCap']) == 100 and cfg['Vehicle44']['bReactorCoolant'] == '1'
    assert all(fid not in records for fid in (0xF7983, 0xF7985, 0xF7986, 0x1692F0, 0x172509, 0x17250B, 0x172515, 0x162A9A)), 'preserve Horowitz barn, silo, shack, pickup, inhabitants and loot'
    assert cfg['World']['bWorldInterceptor'] == '1'
    assert cfg['Vehicle43']['sForm'] == 'New Vegas Drivables.esm|000C8A'
    assert float(cfg['Vehicle43']['fFuelCap']) == 100
    cover = values(0x01000CC3)
    base = values(0x01000CC2)
    assert records[0x01000CC2]['signature'] == 'ACTI' and 'SCRI' not in base
    assert base['MODL'] == values(0x01000CB5)['MODL']
    assert base['FULL'] == b'Covered Vehicle\0' and base['XATO'] == b'Inspect\0'
    assert struct.unpack('<II', cover['XESP']) == (0x01000CC4, 0)
    assert struct.unpack('<I', cover['NAME'])[0] == 0x01000CC2
    assert abs(struct.unpack('<f', cover['XSCL'])[0]-1.55)<1e-6
    assert cover['DATA'] == values(0x01000CC0)['DATA'] == values(0x01000CC4)['DATA']
    assert int(records[0x01000CC4]['flags'],16)==0xC00 and 'XESP' not in values(0x01000CC4)
    assert int(records[0x01000CC3]['flags'],16)==0x400
    assert all(fid not in records for fid in (0x12B70E,0x12B67F,0x12B67D,0x12B67E,0x16928F)), 'preserve Gypsum office, door, truck and dumpster'

    for vehicle, base, cover, parent, _, title, model, bounds in ARMOURED_COVERS:
        assert records[base]['signature'] == 'ACTI' and set(values(base)) == {'EDID', 'OBND', 'FULL', 'MODL', 'XATO'}
        assert values(base)['MODL'] == ('drivables\\clutter\\' + model + '\0').encode()
        assert values(base)['FULL'] == (title + '\0').encode() and values(base)['XATO'] == b'Inspect\0'
        assert values(base)['OBND'] == struct.pack('<6h', *bounds)
        assert values(cover)['DATA'] == values(vehicle)['DATA'] == values(parent)['DATA']
        assert struct.unpack('<II', values(cover)['XESP']) == (parent, 0)
        assert struct.unpack('<I', values(cover)['NAME'])[0] == base
        assert int(records[parent]['flags'], 16) == 0xC00 and 'XESP' not in values(parent)
        assert int(records[cover]['flags'], 16) == 0x400
        assert cover in persistent_ids[0xDA726]
    for fid in (0x01000CD8, 0x01000CD9, 0x01000CE5, 0x01000CE8):
        assert struct.unpack('<I', values(fid)['NAME'])[0] == 0x3B
        assert int(records[fid]['flags'], 16) == 0x400 and 'XESP' not in values(fid)
    assert all(fid not in records for fid in (0xB0A0E, 0xE3B9D, 0xCDEFD)), 'preserve HELIOS plant, rock and map marker'

    for native_cell in (0xDADA2, 0xDADA8, 0xDEAD8):
        native, subs = esm.read_record(native_cell)
        assert not next(s.data[0] for s in subs if s.type == 'DATA') & 1, 'quarry and cove discoveries must be outdoors'
        assert native_cell not in records and esm.cell_land[native_cell] not in records
        assert all(fid not in records for fid in esm.cell_children[native_cell]), 'preserve quarry/cove scenery and encounters'

    for native_id, parent, base in TRUCK_REPLACEMENTS:
        native, subs = esm.read_record(native_id)
        original = {s.type: s.data for s in subs}
        replacement = values(native_id)
        assert replacement.pop('XESP') == struct.pack('<II', parent, 1)
        assert replacement == original, 'retain exact vanilla truck model and pose for preference-off'
        assert int(records[native_id]['flags'], 16) == 0x400
        assert native_id in persistent_ids[0xDA726]
        cell = next(c for c in esm.worldspace_cells[0xDA726] if native_id in esm.cell_children[c])
        _, subs = esm.read_record(cell)
        assert not next(s.data[0] for s in subs if s.type == 'DATA') & 1, 'trucks must be outdoors'
        assert cell not in records and esm.cell_land[cell] not in records, 'do not alter native cells or terrain'
        replaced = {entry[0] for entry in TRUCK_REPLACEMENTS}
        for neighbor in esm.cell_children[cell]:
            assert neighbor == native_id or neighbor in replaced or neighbor not in records, 'preserve all nearby scenery and encounters'
    assert not {0x14128B, 0x17221B, 0x14EB51} & set(records), 'never change the shared truck static bases'
    print('world distribution: stable refs, parent gates, inverse scenery, roundtrip and repeatable authoring passed')


if __name__ == '__main__':
    main()
