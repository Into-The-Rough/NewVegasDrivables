"""Curate poles, small barriers and railway crossing signals; exclude lights and gameplay dependencies."""
import argparse
import json
import math
import struct
from pathlib import Path

from audit_roadside_props import AuditPlugin, BSA, chunks, word, string, REF_FIELDS, LINK_FIELDS
from make_esp import write_atomic

ROOT = Path(__file__).resolve().parents[1]
BARRIERS = (0xBE80B, 0xF1D4B, 0xF1D4C, 0xF1D4D)
CROSSINGS = (0xCCF68,)
#scales with a matching prop variant in build_roadside_signs
SCALES = {0xCCF68: (1.32, 1.5)}
GROUNDED = BARRIERS + CROSSINGS
BASES = (0x1F970, 0x20765, 0x21362, 0x22609, 0x2260A, 0x12761F, 0x127620) + GROUNDED
#game units a neighbour may stand outside the base bounds and still rest on or in it
SUPPORT_MARGIN = 8
VARIANTS = ((0x22609, 0x12761F), (0x2260A, 0x127620))


def outputs():
    plugin = AuditPlugin(str(BSA.parent / 'FalloutNV.esm'))
    cells = set(plugin.worldspace_cells[0xDA726])
    ref_cells = {ref: cell for cell, refs in plugin.cell_children.items() for ref in refs}
    refs, lights, incoming, scripted = [], [], set(), set()
    neighbours = []
    bounds = {base: struct.unpack('<6h', next(s.data for s in plugin.read_record(base)[1] if s.type == 'OBND'))
        for base in GROUNDED}
    for batch in chunks(plugin.type_index['REFR']):
        for info, subs in plugin.read_records_batch(batch).values():
            fields = {s.type: s.data for s in subs}
            for key in LINK_FIELDS & fields.keys():
                incoming.add(word(fields[key]))
            base = word(fields.get('NAME', b''))
            cell = ref_cells.get(info.form_id)
            if cell in cells and 'DATA' in fields:
                neighbours.append((info.form_id, struct.unpack('<6f', fields['DATA'])[:3]))
            if base not in BASES and (base not in plugin.records or plugin.records[base].type != 'LIGH'):
                continue
            if 'DATA' not in fields:
                continue
            pose = struct.unpack('<6f', fields['DATA'])
            cell = ref_cells.get(info.form_id)
            if base not in BASES:
                if cell in cells:
                    lights.append((info.form_id, pose[:3]))
                continue
            why = sorted(REF_FIELDS & fields.keys())
            if info.flags & (0x20 | 0x400 | 0x800):
                why.append('deleted-persistent-or-disabled')
            scale = struct.unpack('<f', fields.get('XSCL', struct.pack('<f', 1)))[0]
            if scale != 1 and not any(abs(scale - s) < .001 for s in SCALES.get(base, ())):
                why.append('scaled')
            if cell not in cells:
                why.append('outside-mojave')
            refs.append(dict(ref=f'{info.form_id:08X}', base=f'{base:08X}', pose=pose, scale=scale,
                cell=f'{cell:08X}' if cell else None, reasons=why))
    for kind in ('SCPT', 'QUST', 'INFO'):
        for batch in chunks(plugin.type_index[kind]):
            for _, subs in plugin.read_records_batch(batch).values():
                scripted.update(word(s.data) for s in subs if s.type == 'SCRO')
    for ref in refs:
        fid, base = int(ref['ref'], 16), int(ref['base'], 16)
        if fid in incoming:
            ref['reasons'].append('incoming-dependency')
        equivalent = {base}
        for pair in VARIANTS:
            if base in pair:
                equivalent.update(pair)
        if fid in scripted or equivalent & scripted:
            ref['reasons'].append('script-reference')
        #do not leave independently placed illumination hanging in midair.
        nearby = [f'{light:08X}' for light, pos in lights
            if sum((a-b)**2 for a, b in zip(pos, ref['pose'][:3])) < 800**2]
        if nearby and base not in GROUNDED:
            ref['reasons'].append('nearby-independent-light')
            ref['lights'] = nearby
        if base in GROUNDED:
            #anything standing on or inside the footprint would be left floating or buried.
            x0, y0, z0, x1, y1, z1 = (b * ref['scale'] for b in bounds[base])
            c, s = math.cos(ref['pose'][5]), math.sin(ref['pose'][5])
            supported = []
            for other, pos in neighbours:
                if other == fid:
                    continue
                dx, dy, dz = (a-b for a, b in zip(pos, ref['pose'][:3]))
                lx, ly = dx*c - dy*s, dx*s + dy*c
                if (x0-SUPPORT_MARGIN <= lx <= x1+SUPPORT_MARGIN and y0-SUPPORT_MARGIN <= ly <= y1+SUPPORT_MARGIN
                        and z0-SUPPORT_MARGIN <= dz <= z1+SUPPORT_MARGIN):
                    supported.append(f'{other:08X}')
            if supported:
                ref['reasons'].append('supported-neighbour')
                ref['supported_neighbours'] = supported
    approved = sorted((int(r['ref'], 16), int(r['base'], 16)) for r in refs if not r['reasons'])
    candidates = []
    for base in BASES:
        info, subs = plugin.read_record(base)
        fields = {s.type: s.data for s in subs}
        assert info.type == 'STAT' and not {'SCRI', 'CNTO', 'DEST', 'ONAM'} & fields.keys()
        candidates.append(dict(id=f'{base:08X}', edid=info.edid, type=info.type,
            model=string(fields['MODL']), script=None, inventory_entries=0))
    lines = ['#pragma once', '', 'namespace Drivables::RoadsideSigns', '{',
        '\tstruct StreetPlacement { unsigned refID, baseID; };',
        '\tinline constexpr StreetPlacement streetPlacements[] = {']
    lines += [f'\t\t{{0x{ref:08X}, 0x{base:08X}}},' for ref, base in approved]
    lines += ['\t};', '\tstruct StreetVariant { unsigned original, animated; };',
        '\tinline constexpr StreetVariant streetVariants[] = {']
    lines += [f'\t\t{{0x{original:08X}, 0x{animated:08X}}},' for original, animated in VARIANTS]
    lines += ['\t};', '}', '']
    report = dict(scope='vanilla Mojave placements; runtime safety/model/pose gates still required',
        candidates=candidates, approved_count=len(approved), placements=refs,
        runtime_variants=[dict(original=f'{a:08X}', animated=f'{b:08X}') for a,b in VARIANTS],
        excluded_models=['UtilityPoleWSmall01', 'UtilityPoleWSmall01NV', 'UtilityPoleWSmall02NV', 'UtilityPoleWInt01', 'UtilityPoleWInt03NV',
            'ElectricityPylon01', 'ElectricityPylon02', 'ElectricityPylon03', 'SCOL'])
    return {ROOT/'drivables/RoadsideStreetPlacements.h': '\n'.join(lines).encode(),
        ROOT/'docs/ROADSIDE_POLE_AUDIT.json': (json.dumps(report, indent=2)+'\n').encode()}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    for path, blob in outputs().items():
        if args.check:
            assert path.read_bytes() == blob, f'{path} is stale'
        else:
            write_atomic(path, blob)
    print('roadside placement audit: exact Mojave poles/barriers/crossing signals; gameplay links and supported neighbours excluded')
