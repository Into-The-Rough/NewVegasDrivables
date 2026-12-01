"""Seat parts: every seat clip a real body can sit on, split into its body (root, pelvis, spine, neck, head and legs) and
its arms, both over every weapon clip, so the plugin holds the seat pose whatever the engine plays and the weapon clips
own only the arms, hands and gun once the arms part is lifted. The aim's turn is procedural (drivables/SeatAim.cpp)."""
import hashlib
import io
import json
import os
import re
import sys
from pathlib import Path

#pyffi writes its string table through set(), so pin hashing before the schema loads
if __name__ == '__main__' and os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

from pyffi.formats.nif import NifFormat as N  # noqa: E402

from add_hopper_records import find_record, subrecords  # noqa: E402
from bsa_archive import BSAReader  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / 'mod/meshes'
OUT_DIR = 'characters/_male/idleanims/drivables/seat_armed'
MANIFEST = ROOT / 'assets/game/seat-armed/manifest.json'
CONFIG = ROOT / 'config/NewVegasDrivables.ini'
PLUGIN = ROOT / 'dist/New Vegas Drivables.esm'
DATA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')
ARCHIVES = ('Update.bsa', 'Fallout - Meshes.bsa')

#every vanilla and dlc male clip keys the seat's bones at 95 or below (2haattackrightis* on the head, 70 elsewhere), a
#block priority is a signed char
SEAT_PRIORITY = 99
LEGS = tuple(f'Bip01 {side} {bone}' for side in 'LR' for bone in ('Thigh', 'Calf', 'Foot', 'Toe0'))
BONES = ('Bip01 NonAccum', 'Bip01 Pelvis', 'Bip01 Spine', 'Bip01 Spine1', 'Bip01 Spine2', 'Bip01 Neck', 'Bip01 Neck1',
         'Bip01 Head') + LEGS
#nodes the engine attaches and places itself, never keyed by a seat part
ENGINE_NODES = ('Bip01', 'Weapon', 'HeadAnims', 'Camera1st', 'Camera3rd')
PARTS = ('Seat', 'Arms')


def ini_sections(path=CONFIG):
    sections, current = {}, None
    for line in path.read_text(errors='replace').splitlines():
        line = line.split(';', 1)[0].strip()
        match = re.match(r'^\[(.+)\]$', line)
        if match:
            current = sections.setdefault(match.group(1), {})
        elif current is not None and '=' in line:
            key, value = line.split('=', 1)
            current[key.strip()] = value.strip()
    return sections


def number(section, key, default=0):
    value = section.get(key)
    if value is None or value == '':
        return default
    try:
        return int(value, 0)
    except ValueError:
        return float(value)


def body_seats(sections=None):
    """Every authored passenger seat a real body sits on, with its seat clip's idle form, mirroring
    SeatedBodyPolicy::Seats, SeatsPlayer and CopyReason over the seat: no living mount, no enclosed aircraft cabin but
    for its door seats, no creature skeleton, not enclosed. A machine's exposed rider leaves its pillion to the player's
    body alone."""
    sections = ini_sections() if sections is None else sections
    default_idle = 0x3BCB
    for name, section in sections.items():
        if not name.startswith('Vehicle') and 'iAiDriverIdle' in section:
            default_idle = number(section, 'iAiDriverIdle')
    seats = []
    for name, section in sections.items():
        if not re.fullmatch(r'Vehicle\d+', name):
            continue
        flag = lambda key: number(section, key) != 0
        cabin = (number(section, 'bHoverBike') == 1 and number(section, 'bHoverRigidFlight') == 1
                 and (number(section, 'bRotorcraftPresentation') == 1 or number(section, 'bVtol') == 1)
                 and not flag('bOpenCab'))
        if flag('bLivingMount'):
            continue
        driver_idle = number(section, 'iAiDriverIdle', default_idle)
        for slot in range(min(int(number(section, 'iNumCompanions')), 3)):
            stem = 'Passenger' + ('' if slot == 0 else str(slot + 1))
            if section.get('s' + stem + 'Skeleton') or flag('b' + stem + 'Enclosed'):
                continue
            if cabin and not flag('b' + stem + 'Door'):
                continue
            if slot and not any('f' + stem + k in section for k in ('SideOffset', 'FwdOffset', 'ZOffset')):
                continue
            low = int(section.get('s' + stem + 'IdleID', '0') or '0', 16)
            seats.append({'vehicle': name, 'seat': slot + 1,
                          'idle': (0x01000000 | low) if low else driver_idle})
    return seats


class Sources:
    def __init__(self):
        self.esm = {}
        self.archives = None

    def model(self, form_id):
        master = form_id >> 24
        path = PLUGIN if master else DATA / 'FalloutNV.esm'
        if path not in self.esm:
            self.esm[path] = path.read_bytes()
        record = dict(subrecords(find_record(self.esm[path], b'IDLE', form_id)))
        return record[b'MODL'].rstrip(b'\0').decode(), record[b'EDID'].rstrip(b'\0').decode()

    def read(self, model):
        loose = MESHES
        for part in model.replace('\\', '/').split('/'):
            found = [p for p in loose.iterdir() if p.name.lower() == part.lower()] if loose.is_dir() else []
            if not found:
                loose = None
                break
            loose = found[0]
        if loose:
            return loose.read_bytes(), 'mod/meshes/' + loose.relative_to(MESHES).as_posix()
        if self.archives is None:
            self.archives = [(name, BSAReader(str(DATA / name))) for name in ARCHIVES]
        for name, archive in self.archives:
            raw = archive.extract('meshes\\' + model)
            if raw:
                return raw, name
        raise FileNotFoundError(model)


def parse(raw):
    data = N.Data()
    data.read(io.BytesIO(raw))
    if len(data.roots) != 1 or not isinstance(data.roots[0], N.NiControllerSequence):
        raise ValueError('not a single NiControllerSequence')
    return data


def transform_blocks(sequence):
    blocks = {}
    for block in sequence.controlled_blocks:
        if block.controller_type != b'NiTransformController':
            continue
        name = block.node_name.decode()
        if name in blocks:
            raise ValueError(f'{name} is keyed twice')
        blocks[name] = block
    return blocks


def describe(interpolator):
    if isinstance(interpolator, N.NiBSplineCompTransformInterpolator):
        return 'bspline-comp'
    if isinstance(interpolator, N.NiBSplineTransformInterpolator):
        return 'bspline'
    data = interpolator.data
    if not data or not data.num_rotation_keys:
        return 'static'
    return {N.KeyType.LINEARKEY: 'linear', N.KeyType.QUADRATICKEY: 'quadratic',
            N.KeyType.TBCKEY: 'tbc'}.get(data.rotation_type, f'type{data.rotation_type}')


def refusal(sequence, blocks):
    nonaccum = blocks.get('Bip01 NonAccum')
    if not nonaccum or nonaccum.priority <= 0:
        return 'its Bip01 NonAccum is unkeyed or at priority 0, so the seat refuses a body on it (SeatedBodyPolicy::RootDecision)'
    if sequence.frequency != 1 or sequence.start_time != 0:
        return 'it does not start at 0 at frequency 1'
    return None


def arm_bones(blocks):
    return [name for name in blocks if name not in BONES and name not in ENGINE_NODES]


def part_clip(raw, stem, part):
    data = parse(raw)
    sequence = data.roots[0]
    blocks = transform_blocks(sequence)
    bones = arm_bones(blocks) if part == 'Arms' else [name for name in BONES if name in blocks]
    fields = ('interpolator', 'controller', 'string_palette', 'node_name_offset', 'controller_type_offset',
              'node_name', 'controller_type', 'property_type', 'controller_id', 'interpolator_id')
    #the blocks are reused in place, so every kept block is read out before any is written
    kept = [{f: getattr(blocks[name], f) for f in fields if hasattr(blocks[name], f)} for name in bones]
    sequence.num_controlled_blocks = len(kept)
    sequence.controlled_blocks.update_size()
    for dest, src in zip(sequence.controlled_blocks, kept):
        for attr, value in src.items():
            setattr(dest, attr, value)
        dest.priority = SEAT_PRIORITY
    sequence.name = f'DrvSeatArmed_{stem}_{part}'.encode()
    if sequence.text_keys:
        sequence.text_keys.num_text_keys = 0
        sequence.text_keys.text_keys.update_size()
    stream = io.BytesIO()
    data.write(stream)
    return stream.getvalue(), [b.node_name.decode() for b in sequence.controlled_blocks]


def build():
    sources = Sources()
    clips = {}
    for seat in body_seats():
        model, editor_id = sources.model(seat['idle'])
        entry = clips.setdefault(model.lower(), {'model': model, 'idles': {}, 'seats': []})
        entry['idles'][f"{seat['idle']:08X}"] = editor_id
        entry['seats'].append(f"{seat['vehicle']} seat {seat['seat']}")
    pairs, refused, stems = [], [], {}
    out = MESHES / OUT_DIR
    out.mkdir(parents=True, exist_ok=True)
    for key in sorted(clips):
        entry = clips[key]
        raw, origin = sources.read(entry['model'])
        stem = Path(entry['model'].replace('\\', '/')).stem
        row = {'source': entry['model'], 'origin': origin, 'source_sha256': hashlib.sha256(raw).hexdigest(),
               'idles': entry['idles'], 'seats': entry['seats']}
        sequence = parse(raw).roots[0]
        blocks = transform_blocks(sequence)
        reason = refusal(sequence, blocks)
        if reason:
            refused.append(dict(row, reason=reason))
            continue
        assert stem.lower() not in stems, f'{stem} is the stem of {stems.get(stem.lower())} too'
        stems[stem.lower()] = entry['model']
        row['tracks'] = {name: describe(blocks[name].interpolator) for name in blocks}
        row['dropped'] = sorted({b.node_name.decode() for b in sequence.controlled_blocks}
                                - set(BONES) - set(arm_bones(blocks)))
        row['seconds'] = sequence.stop_time
        row['clips'] = {}
        for part in PARTS:
            if part == 'Arms' and not arm_bones(blocks):
                continue
            body, tracks = part_clip(raw, stem, part)
            path = out / f'{stem}_{part}.kf'
            path.write_bytes(body)
            row['clips'][part] = {'path': path.relative_to(ROOT / 'mod').as_posix(), 'tracks': tracks,
                                  'sha256': hashlib.sha256(body).hexdigest()}
        pairs.append(row)
    written = {ROOT / 'mod' / clip['path'] for row in pairs for clip in row['clips'].values()}
    for stale in out.glob('*.kf'):
        if stale not in written:
            stale.unlink()
    MANIFEST.parent.mkdir(parents=True, exist_ok=True)
    manifest = {'seat_priority': SEAT_PRIORITY, 'bones': list(BONES), 'engine_nodes': list(ENGINE_NODES),
                'pairs': pairs, 'refused': refused}
    MANIFEST.write_text(json.dumps(manifest, indent=2) + '\n')
    for row in pairs:
        print('armed', row['source'], '->', ', '.join(c['path'] for c in row['clips'].values()))
    for row in refused:
        print('refused', row['source'], '-', row['reason'])


if __name__ == '__main__':
    build()
