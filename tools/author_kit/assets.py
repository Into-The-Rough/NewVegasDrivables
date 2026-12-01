"""Read-only checks for loose author assets; never loads the game."""
import math
import struct
import zlib
from pathlib import Path, PurePosixPath


class Incomplete(ValueError):
    pass


def relative_path(value):
    value = value.replace('\\', '/')
    parts = value.split('/')
    if len(value.encode()) > 240 or not value or value.startswith('/') or any(p in ('', '.', '..') for p in parts):
        raise ValueError(f'unsafe relative path: {value!r}')
    if any(c in value for c in ':*?"<>|\0') or any(p.endswith((' ', '.')) for p in parts):
        raise ValueError(f'unsafe Windows path: {value!r}')
    return PurePosixPath(value)


def find_file(root, value):
    parts = relative_path(value).parts
    current = root.resolve()
    for part in parts:
        matches = [p for p in current.iterdir() if p.name.casefold() == part.casefold()] if current.is_dir() else []
        if len(matches) > 1:
            raise ValueError(f'case-colliding path: {current / part}')
        if not matches:
            raise FileNotFoundError(f'missing loose file: {root / value}')
        current = matches[0]
        if current.is_symlink():
            raise ValueError(f'symlink not allowed: {current}')
    return current


def subrecords(data):
    position, extended = 0, None
    while position < len(data):
        if len(data) - position < 6:
            raise ValueError('truncated ESP subrecord header')
        kind, size = struct.unpack_from('<4sH', data, position)
        position += 6
        if extended is not None:
            size, extended = extended, None
        end = position + size
        if end > len(data):
            raise ValueError('ESP subrecord exceeds record')
        value = data[position:end]
        position = end
        if kind == b'XXXX':
            if size != 4:
                raise ValueError('invalid extended ESP subrecord')
            extended = struct.unpack('<I', value)[0]
        else:
            yield kind, value
    if extended is not None:
        raise ValueError('orphaned extended ESP subrecord')


def read_plugin(path):
    #same 24-byte record/group format as make_esp.py; additionally handles compressed records
    data = path.read_bytes()
    if data[:4] != b'TES4':
        raise ValueError(f'{path}: missing TES4 header')
    records = []

    def walk(start, end, depth=0):
        if depth > 32:
            raise ValueError('ESP group nesting exceeds 32')
        position = start
        while position < end:
            if end - position < 24:
                raise ValueError('truncated ESP record header')
            kind, size, flags, form = struct.unpack_from('<4sIII', data, position)
            stop = position + (size if kind == b'GRUP' else 24 + size)
            if stop > end or stop < position + 24:
                raise ValueError('ESP record/group exceeds enclosing data')
            if kind == b'GRUP':
                walk(position + 24, stop, depth + 1)
            else:
                body = data[position + 24:stop] if kind in (b'TES4', b'CONT', b'IDLE', b'WEAP', b'KEYM', b'STAT', b'MSTT', b'PROJ') else b''
                if body and flags & 0x00040000:
                    if len(body) < 4:
                        raise ValueError('truncated compressed ESP record')
                    expected = struct.unpack_from('<I', body)[0]
                    if expected > 64 * 1024 * 1024:
                        raise ValueError('compressed ESP record exceeds 64 MiB inspection limit')
                    inflater = zlib.decompressobj()
                    try:
                        body = inflater.decompress(body[4:], expected + 1)
                    except zlib.error as exc:
                        raise ValueError(f'invalid compressed ESP record {kind!r} {form:08X}: {exc}') from exc
                    if len(body) != expected or not inflater.eof:
                        raise ValueError('invalid compressed ESP record length')
                records.append((kind.decode('ascii'), form, flags, [(k, v) for k, v in subrecords(body) if k in (b'MAST', b'MODL')]))
            position = stop
    walk(0, len(data))
    masters = [v.rstrip(b'\0').decode('cp1252') for k, v in records[0][3] if k == b'MAST']
    own = {}
    for kind, form, flags, fields in records[1:]:
        if form >> 24 == len(masters):
            local = form & 0xFFFFFF
            if local in own:
                raise ValueError(f'duplicate owned ESP form {local:06X}')
            own[local] = (kind, flags, fields)
    return masters, own


def text_name(value):
    return value.decode('utf-8') if isinstance(value, bytes) else str(value)


def inspect_nif(path, lookup, road_rig=False, sequence=None, animation=False):
    try:
        import nifgen.formats.nif as nif
        with path.open('rb') as stream:
            data = nif.NifFile.from_stream(stream)
        blocks = list({id(block): block for root in data.roots for block in root.tree(unique=True)}.values())
    except ImportError:
        try:
            from .pyffi_compat import load_nif
            NifFormat = load_nif()
        except ImportError as exc:
            raise Incomplete('NIF inspection unavailable: install nifgen or pyffi; asset validation incomplete') from exc
        try:
            data = NifFormat.Data()
            with path.open('rb') as stream:
                data.read(stream)
            blocks = list(data.get_global_iterator())
        except Exception as exc:
            raise ValueError(f'{path}: NIF inspection failed: {exc}') from exc
    except Exception as exc:
        raise ValueError(f'{path}: NIF inspection failed: {exc}') from exc
    try:
        if data.version != 0x14020007 or data.user_version != 11:
            raise ValueError('expected Fallout New Vegas NIF version 20.2.0.7, user version 11')
        if animation:
            sequences = [b for b in blocks if type(b).__name__ == 'NiControllerSequence']
            if not sequences or (sequence is not None and sequence not in [text_name(b.name) for b in sequences]):
                raise ValueError('missing animation sequence' + (': ' + sequence if sequence else ''))
        nodes = [block for block in blocks if any(t.__name__ == 'NiNode' for t in type(block).__mro__)]
        names = [text_name(getattr(block, 'name', '')) for block in nodes]
        if road_rig:
            required = {'Bip01', 'Base', 'RotControl', 'Body', 'SteerFL', 'SteerFR', 'WheelFL', 'WheelFR', 'WheelRL', 'WheelRR'}
            for name in required:
                if names.count(name) != 1:
                    raise ValueError(f'road rig requires one {name} node (found {names.count(name)})')
            if len(data.roots) != 1 or type(data.roots[0]).__name__ != 'BSFadeNode':
                raise ValueError('one-body road rig requires a single BSFadeNode root')
            bodies = [b for b in blocks if any(t.__name__.lower() == 'bhkrigidbody' for t in type(b).__mro__)]
            if len(bodies) != 1 or not math.isfinite(float(bodies[0].mass)) or float(bodies[0].mass) <= 0:
                raise ValueError('one-body road rig requires one rigid body with positive mass')
            body = bodies[0]
            if int(body.motion_system) != 3 or int(body.quality_type) != 5:
                raise ValueError('expected dynamic motion system 3 and continuous collision quality 5')
            if int(body.havok_col_filter.layer) != 35 or int(body.havok_col_filter_copy.layer) != 35:
                raise ValueError('one-body collision filters must both use layer 35')
            collision = data.roots[0].collision_object
            if collision is None or collision.body is not body or collision.target is not data.roots[0]:
                raise ValueError('rig collision must target the root and own the single body')
        for block in blocks:
            for attr in ('translation', 'scale'):
                item = getattr(block, attr, None)
                if item is None:
                    continue
                values = [float(getattr(item, axis)) for axis in 'xyz'] if attr == 'translation' else [float(item)]
                if not all(math.isfinite(v) for v in values):
                    raise ValueError(f'non-finite {attr} in NIF block')
            texture_values = list(getattr(block, 'textures', []))
            if type(block).__name__ in ('BSShaderNoLightingProperty', 'NiSourceTexture'):
                texture_values.append(getattr(block, 'file_name', ''))
            for texture in texture_values:
                name = text_name(texture).strip('\0')
                if name:
                    lookup(name if name.lower().replace('\\', '/').startswith('textures/') else 'textures/' + name)
        return {text_name(getattr(block, 'name', '')) for block in blocks}
    except Incomplete:
        raise
    except Exception as exc:
        raise ValueError(f'{path}: NIF inspection failed: {exc}') from exc
