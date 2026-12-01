"""Read vanilla prop records, placements and collision assets; never approve destruction."""
import argparse
from collections import Counter, defaultdict
import configparser
import json
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / 'dialogue-editor'))
from esp_parser import PluginFile
from build_roadside_burst import BSA, BSAReader, N, read


class AuditPlugin(PluginFile):
    def _save_index_cache(self):
        pass

    def _clean_old_caches(self):
        pass


FAMILIES = {
    'signs': r'sign|sandwichboard',
    'loose_clutter': r'trafficcone|shoppingcart|trashbin|tire|tyre|bucket|wheelbarrow|pallet|woodcrate|woodbarrel|barrel01',
    'barriers': r'roadblock|barricad|fence|sawhorse|railing',
    'crates': r'crate(?!r)|pallet|woodbox|woodenbox',
    'street_furniture': r'streetlight|lamppost|firehydrant|parkingmeter|mailbox|garbagecan|dumpster|busbench|picnic|chair|table|planter',
    'plants': r'yucca|treejosh|cactus|shrub|sage|bush|tumbleweed',
    'hazardous': r'toxic|radioactiv|explod|gas(pump|station)|firebarrel',
}
BASE_TYPES = {'STAT', 'MSTT', 'SCOL', 'ACTI', 'CONT', 'FURN', 'LIGH', 'FLOR', 'TREE', 'MISC'}
LINK_FIELDS = {'XLKR', 'XESP', 'XTRG'}
REF_FIELDS = {'XOWN', 'XLKR', 'XESP', 'XTRG', 'XTEL', 'XLOC', 'XMRK', 'XMRC', 'SCRI'}


def word(data):
    return struct.unpack_from('<I', data)[0] if len(data) >= 4 else 0


def string(data):
    return data.rstrip(b'\0').decode('cp1252', errors='replace')


def chunks(ids):
    for offset in range(0, len(ids), 2048):
        yield ids[offset:offset + 2048]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', type=Path, default=BSA.parent / 'FalloutNV.esm')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    plugin = AuditPlugin(str(args.plugin))
    config = configparser.ConfigParser(interpolation=None, strict=False)
    config.optionxform = str
    config.read(ROOT / 'config/NewVegasDrivables.ini')
    configured = {name.lower(): name for name in config['Destructibles']}
    candidates = {}
    for info in plugin.records.values():
        if info.type not in BASE_TYPES:
            continue
        families = [name for name, pattern in FAMILIES.items() if re.search(pattern, info.edid or '', re.I)]
        if not families and (info.edid or '').lower() not in configured:
            continue
        _, subs = plugin.read_record(info.form_id)
        fields = {s.type for s in subs}
        candidates[info.form_id] = {
            'id': f'{info.form_id:08X}', 'edid': info.edid, 'type': info.type,
            'name': info.full_name, 'flags': f'{info.flags:08X}', 'families': families,
            'configured': (info.edid or '').lower() in configured,
            'model': next((string(s.data) for s in subs if s.type == 'MODL'), None),
            'script': next((f'{word(s.data):08X}' for s in subs if s.type == 'SCRI'), None),
            'inventory_entries': sum(s.type == 'CNTO' for s in subs),
            'native_destructible': 'DEST' in fields,
            'collection_members': [f'{word(s.data):08X}' for s in subs if s.type == 'ONAM'],
        }
    placements, incoming = defaultdict(list), set()
    ref_cells = {ref: cell for cell, refs in plugin.cell_children.items() for ref in refs}
    exterior_cells = {cell for cells in plugin.worldspace_cells.values() for cell in cells}
    mojave = next((fid for fid in plugin.type_index['WRLD'] if plugin.records[fid].edid == 'WastelandNV'), None)
    mojave_cells = set(plugin.worldspace_cells.get(mojave, []))
    refs = plugin.type_index['REFR']
    read_count = 0
    for batch in chunks(refs):
        records = plugin.read_records_batch(batch)
        read_count += len(records)
        for info, subs in records.values():
            fields = {s.type for s in subs}
            base = next((word(s.data) for s in subs if s.type == 'NAME'), 0)
            for s in subs:
                if s.type in LINK_FIELDS:
                    incoming.add(word(s.data))
            if base in candidates:
                placements[base].append((info.form_id, info.flags, fields & REF_FIELDS,
                                         ref_cells.get(info.form_id)))
    print(f'read {read_count}/{len(refs)} REFRs', flush=True)
    script_refs = defaultdict(set)
    for kind in ('SCPT', 'QUST', 'INFO'):
        for batch in chunks(plugin.type_index[kind]):
            for info, subs in plugin.read_records_batch(batch).values():
                for s in subs:
                    if s.type == 'SCRO':
                        script_refs[word(s.data)].add(info.edid or f'{info.type}:{info.form_id:08X}')
    archive = BSAReader(str(BSA))
    meshes = {}
    for fid, item in candidates.items():
        placed = placements[fid]
        indicators = Counter()
        examples = []
        for ref, flags, fields, cell in placed:
            why = sorted(fields)
            if flags & 0x400: why.append('persistent')
            if flags & 0x800: why.append('initially_disabled')
            if flags & 0x20: why.append('deleted')
            if ref in incoming: why.append('incoming_link_or_enable_dependency')
            if ref in script_refs: why.append('script_reference')
            indicators.update(why)
            if why and len(examples) < 4:
                examples.append({'ref': f'{ref:08X}', 'cell': f'{cell:08X}' if cell else None,
                                 'indicators': why, 'scripts': sorted(script_refs.get(ref, []))[:4]})
        item.update(placements=len(placed), exterior_placements=sum(p[3] in exterior_cells for p in placed),
                    mojave_placements=sum(p[3] in mojave_cells for p in placed),
                    reference_indicators=dict(indicators), flagged_examples=examples,
                    scripts_referring_to_base=sorted(script_refs.get(fid, [])))
        path = item['model']
        if not path or path.lower() in meshes:
            continue
        #inspect configured props and a bounded representative set of candidate models
        if not item['configured'] and not placed:
            continue
        key = 'meshes/' + path.replace('\\', '/')
        blob = archive.extract(key)
        if blob is None:
            meshes[path.lower()] = {'error': 'not in vanilla mesh archive'}
            continue
        try:
            data = read(blob)
            objects = list(data.get_global_iterator())
            meshes[path.lower()] = {
                'geometry_count': sum(isinstance(o, N.NiGeometry) for o in objects),
                'bodies': [{'type': type(o).__name__, 'mass': o.mass, 'motion': int(o.motion_system),
                            'shape': type(o.shape).__name__} for o in objects if isinstance(o, N.bhkRigidBody)],
                'has_furniture_markers': any(type(o).__name__ in ('BSFurnitureMarker', 'BSFurnitureMarkerNode') for o in objects),
                'collision_types': sorted({type(o).__name__ for o in objects if isinstance(o, N.bhkCollisionObject)}),
            }
        except Exception as error:
            meshes[path.lower()] = {'error': str(error)}
    result = {
        'scope': 'vanilla base records/REFRs, explicit SCRO references, vanilla BSA; not winning mod overrides or save state',
        'plugin': str(args.plugin), 'record_count': len(plugin.records),
        'ref_records_read': read_count, 'ref_records_expected': len(refs),
        'mojave_world': f'{mojave:08X}' if mojave else None,
        'configured_count': len(configured),
        'configured_missing': sorted(set(configured) - {(x['edid'] or '').lower() for x in candidates.values()}),
        'candidates': sorted(candidates.values(), key=lambda x: (not x['configured'], x['type'], x['edid'] or '')),
        'meshes': meshes,
    }
    args.output.write_text(json.dumps(result, indent=2) + '\n')
    print(f'{len(candidates)} candidate records, {len(meshes)} inspected meshes; wrote {args.output}', flush=True)


if __name__ == '__main__':
    main()
