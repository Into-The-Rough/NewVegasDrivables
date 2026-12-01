"""Index vanilla placements for exact-body recovery after a contact ray misses."""
import argparse
import json
from pathlib import Path
from audit_roadside_props import AuditPlugin, BSA, chunks, word, string
from make_esp import write_atomic

ROOT = Path(__file__).resolve().parents[1]
BASES = {0x153E5, 0x15474, 0x15475, 0x15479, 0x1D47C, 0x10A713, 0x17F2E, 0xE2A08}


def outputs():
    plugin = AuditPlugin(str(BSA.parent/'FalloutNV.esm'))
    placements = []
    for batch in chunks(plugin.type_index['REFR']):
        for info, subs in plugin.read_records_batch(batch).values():
            base = next((word(s.data) for s in subs if s.type == 'NAME'), 0)
            if base in BASES:
                placements.append((info.form_id, base))
    placements.sort()
    lines = ['#pragma once', '', 'namespace Drivables::RoadsideSigns', '{',
        '\tstruct Placement { unsigned refID, baseID; };',
        '\tinline constexpr Placement placements[] = {']
    lines += [f'\t\t{{0x{ref:08X}, 0x{base:08X}}},' for ref, base in placements]
    lines += ['\t};', '}', '']
    candidates = []
    for base in (0x10A713, 0x17F2E, 0xE2A08):
        info, subs = plugin.read_record(base)
        candidates.append(dict(id=f'{base:08X}', edid=info.edid, type=info.type,
            model=next(string(s.data) for s in subs if s.type == 'MODL'),
            script=next((f'{word(s.data):08X}' for s in subs if s.type == 'SCRI'), None),
            inventory_entries=sum(s.type == 'CNTO' for s in subs),
            placements=[f'{ref:08X}' for ref, kind in placements if kind == base]))
    return {
        ROOT/'drivables/RoadsideContactRefs.h': '\n'.join(lines).encode(),
        ROOT/'docs/ROADSIDE_INTERACTIVE_PROPS.json': (json.dumps(dict(candidates=candidates), indent=2)+'\n').encode()}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    for path, data in outputs().items():
        if args.check:
            assert path.read_bytes() == data, f'{path} is stale'
        else:
            write_atomic(path, data)
    print('roadside contact placements match vanilla identities; runtime still requires exact live body identity')
