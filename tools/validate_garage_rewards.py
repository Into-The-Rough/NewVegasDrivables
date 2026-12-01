"""Check prize identity, persistent ownership, native ground and boarding clearance."""
from copy import deepcopy
import io
import itertools
import json
import struct
import sys

import numpy as np
from scipy.spatial.transform import Rotation
from pyffi.formats.nif import NifFormat as N

from add_garage_rewards import ROOT, KHAN_FACTION, SCRAMBLERS, PRIZE_NAMES, apply, configure
from add_world_distribution import ESM
from bsa_archive import BSAReader
from export_esp_manifest import export_manifest
from make_esp import build_esp, manifest_records, value_bytes


def main():
    sys.path[:0] = ['/mnt/d/plugins/dialogue-editor', '/mnt/d/plugins/esp-mcp-server']
    from esp_parser import PluginFile
    from worldgen.land import decode_vhgt
    esm = PluginFile(str(ESM))

    def native(fid):
        return {s.type: s.data for s in esm.read_record(fid)[1]}

    manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
    records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    binary = (ROOT / 'dist/New Vegas Drivables.esm').read_bytes()
    assert build_esp(manifest) == binary
    repeated = deepcopy(manifest)
    apply(repeated)
    assert build_esp(repeated) == binary
    config = (ROOT / 'config/NewVegasDrivables.ini').read_text()
    assert configure(config) == config
    assert esm.records[KHAN_FACTION].edid == 'GreatKhansFactionNV'
    assert esm.records[0x140C3A].full_name == 'Oh My Papa'
    persistent = {int(r['form_id'], 16) for r in records[0x846EA]['children'][0]['groups'][0]['records']}
    for fid, parent, edid, pose in SCRAMBLERS:
        record = records[fid]
        values = {s['type']: value_bytes(s) for s in record['subrecords']}
        gate = {s['type']: value_bytes(s) for s in records[parent]['subrecords']}
        assert fid in persistent and parent in persistent
        assert record['editor_id'] == edid and int(record['flags'], 16) == 0x400
        assert int(records[parent]['flags'], 16) == 0xC00
        assert struct.unpack('<I', values['NAME'])[0] == 0x01000DB4
        assert struct.unpack('<I', values['XOWN'])[0] == KHAN_FACTION
        assert struct.unpack('<II', values['XESP']) == (parent, 0)
        assert struct.unpack('<I', gate['NAME'])[0] == 0x34 and 'XESP' not in gate
        assert values['DATA'] == gate['DATA'] == struct.pack('<6f', *pose)
    for record in manifest_records(export_manifest(ROOT / 'dist/New Vegas Drivables.esm')):
        if record['signature'] != 'REFR':
            continue
        base = next(s for s in record['subrecords'] if s['type'] == 'NAME')
        assert struct.unpack('<I', value_bytes(base))[0] not in PRIZE_NAMES, 'garage prizes have no world placements'
    archive = BSAReader(str(ESM.parent / 'Fallout - Meshes.bsa'))
    for placement, nav_id, anchor, obstacles in (
        (SCRAMBLERS[0], 0x16A267, 0x140E6E, (0x13F0F5, 0x13F0F6, 0x13F0F9)),
        (SCRAMBLERS[1], 0x14E747, 0x13E64B, (0x13D90D, 0x13E05F, 0x14009D))):
        centre = np.array(placement[3][:3], dtype=float)
        assert np.linalg.norm(centre[:2] - np.array(struct.unpack('<6f', native(anchor)['DATA'])[:2])) < 750
        nav = native(nav_id)
        cell = struct.unpack_from('<I', nav['DATA'])[0]
        cell_xy = struct.unpack_from('<ii', native(cell)['XCLC'])
        land = np.array(decode_vhgt(native(esm.cell_land[cell])['VHGT'])[1])
        vertices = np.array(list(struct.iter_unpack('<3f', nav['NVVX'])))
        triangles = vertices[np.array(list(struct.iter_unpack('<3H3h2H', nav['NVTR'])))[:, :3]]
        for dx, dy in itertools.product((-140, 0, 140), repeat=2):
            point = centre[:2] + [dx, dy]
            tile = point / 128 - np.array(cell_xy) * 32
            x, y = np.floor(tile).astype(int)
            assert 0 <= x < 32 and 0 <= y < 32
            assert np.max(np.abs(land[y:y+2, x:x+2] - centre[2])) < .01, 'flat native terrain under bike and boarding space'
            covered = False
            for a, b, c in triangles:
                matrix = np.array([b[:2] - a[:2], c[:2] - a[:2]]).T
                if abs(np.linalg.det(matrix)) < 1e-5:
                    continue
                u, v = np.linalg.solve(matrix, point - a[:2])
                if min(u, v) >= 0 and u + v <= 1:
                    assert abs(a[2] + u*(b[2]-a[2]) + v*(c[2]-a[2]) - centre[2]) < 10
                    covered = True
                    break
            assert covered, 'native navmesh must cover the boarding footprint'
        for obstacle in obstacles:
            ref = native(obstacle)
            base = native(struct.unpack('<I', ref['NAME'])[0])
            pose = struct.unpack('<6f', ref['DATA'])
            scale = struct.unpack('<f', ref.get('XSCL', struct.pack('<f', 1)))[0]
            rotation = Rotation.from_euler('xyz', pose[3:]).as_matrix().T
            model = base['MODL'].rstrip(b'\0').decode()
            data = N.Data()
            data.read(io.BytesIO(archive.extract('meshes\\' + model)))
            bodies = [b for b in data.get_global_iterator() if isinstance(b, N.bhkRigidBody)]
            if 'StreetLitter' in model:
                assert not bodies
            for body in bodies:
                shape = body.shape.shape if isinstance(body.shape, N.bhkMoppBvTreeShape) else body.shape
                assert isinstance(shape, N.bhkPackedNiTriStripsShape)
                points = np.array([(v.x, v.y, v.z) for v in shape.data.vertices]) * 7
                if isinstance(body, N.bhkRigidBodyT):
                    q = body.rotation
                    points = Rotation.from_quat([q.x, q.y, q.z, q.w]).apply(points)
                    points += np.array([body.translation.x, body.translation.y, body.translation.z]) * 7
                points = (points * scale) @ rotation.T + pose[:3]
                indices = [(t.triangle.v_1, t.triangle.v_2, t.triangle.v_3) for t in shape.data.triangles]
                collision = points[indices]
                lo, hi = centre + [-110, -110, 5], centre + [110, 110, 170]
                overlap = np.all(collision.max(axis=1) >= lo, axis=1) & np.all(collision.min(axis=1) <= hi, axis=1)
                assert not np.any(overlap), f'blocked boarding space: {obstacle:08X}'
    print('garage content: repeatable authoring, owned persistent bikes, native LAND/navmesh, Havok clearance and prize-only garage access passed')


if __name__ == '__main__':
    main()
