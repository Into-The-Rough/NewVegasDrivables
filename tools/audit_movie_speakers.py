"""Audit the speaker static and its vanilla/integrated placements for car destruction."""
from pathlib import Path
import json
from audit_roadside_props import AuditPlugin, BSA, BSAReader, N, read, word, string, chunks, LINK_FIELDS, REF_FIELDS

ROOT = Path(__file__).resolve().parents[1]


def placements(path, base):
    plugin = AuditPlugin(str(path))
    refs, incoming, scripted = [], set(), set()
    for batch in chunks(plugin.type_index['REFR']):
        for info, subs in plugin.read_records_batch(batch).values():
            for sub in subs:
                if sub.type in LINK_FIELDS:
                    incoming.add(word(sub.data))
            if next((word(s.data) for s in subs if s.type == 'NAME'), 0) == base:
                refs.append({'id': f'{info.form_id:08X}', 'flags': f'{info.flags:08X}',
                             'fields': sorted({s.type for s in subs} & REF_FIELDS)})
    for kind in ('SCPT', 'QUST', 'INFO'):
        for batch in chunks(plugin.type_index.get(kind, [])):
            for _, subs in plugin.read_records_batch(batch).values():
                scripted.update(word(s.data) for s in subs if s.type == 'SCRO')
    for ref in refs:
        identity = int(ref['id'], 16)
        ref['incoming_link'] = identity in incoming
        ref['script_reference'] = identity in scripted
    return {'plugin': path.name, 'placements': refs, 'base_script_reference': base in scripted}


def main():
    source = BSA.parent / 'FalloutNV.esm'
    plugin = AuditPlugin(str(source))
    info = next(i for i in plugin.records.values() if i.edid == 'MovieSpeakers01')
    _, subs = plugin.read_record(info.form_id)
    model = next(string(s.data) for s in subs if s.type == 'MODL')
    blob = BSAReader(str(BSA)).extract('meshes/' + model.replace('\\', '/'))
    objects = list(read(blob).get_global_iterator())
    result = {
        'scope': 'FalloutNV.esm and integrated New Vegas Drivables.esm; runtime reference vetoes remain',
        'candidates': [{'id': f'{info.form_id:08X}', 'edid': info.edid, 'type': info.type,
                        'model': model, 'script': next((f'{word(s.data):08X}' for s in subs if s.type == 'SCRI'), None),
                        'inventory_entries': sum(s.type == 'CNTO' for s in subs)}],
        'mesh': {'geometry_count': sum(isinstance(o, N.NiGeometry) for o in objects),
                 'bodies': [{'type': type(o).__name__, 'mass': o.mass, 'motion': int(o.motion_system),
                             'shape': type(o.shape).__name__} for o in objects if isinstance(o, N.bhkRigidBody)],
                 'has_furniture_markers': any(type(o).__name__ in ('BSFurnitureMarker', 'BSFurnitureMarkerNode') for o in objects)},
        'sources': [placements(path, info.form_id) for path in (source, ROOT / 'dist/New Vegas Drivables.esm')],
    }
    output = ROOT / 'docs/MOVIE_SPEAKERS_AUDIT.json'
    output.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps({k: v for k, v in result.items() if k != 'sources'}, indent=2))
    for source in result['sources']:
        print(source['plugin'], len(source['placements']), 'placements;',
              sum(bool(r['fields'] or r['incoming_link'] or r['script_reference'] or int(r['flags'], 16) & 0xC20)
                  for r in source['placements']), 'flagged;', 'base scripted', source['base_script_reference'])


if __name__ == '__main__':
    main()
