"""Validate exported FNV channels, geometry, collision and the manifest contract."""

import json

import numpy as np
from pyffi.formats.nif import NifFormat as N

from build_horse_crap import ROOT, MODEL, CLIP, BASE, SECONDS, DROP
from build_vehicle_onebody import load
from make_esp import manifest_records, DEFAULT_MANIFEST


def main():
    #native BuildKFFileList scans the skeleton folder and Locomotion; actions require an idle owner
    automatic = [p for folder in (MODEL.parent, MODEL.parent / 'locomotion')
        if folder.is_dir() for p in folder.iterdir() if p.suffix.lower() == '.kf']
    assert CLIP.is_file() and CLIP not in automatic
    assert not any(p.name.lower() == CLIP.name.lower() for p in automatic), 'legacy clip is still auto-loaded'
    runtime = (ROOT / 'drivables/HorseMount.cpp').read_text()
    path = str(CLIP.relative_to(ROOT / 'mod/meshes')).replace('/', '\\').lower()
    assert path.replace('\\', '\\\\') in runtime.lower(), 'runtime idle request does not resolve the shipped clip'
    data = load(CLIP)
    assert (data.version, data.user_version, data.user_version_2) == (0x14020007, 11, 34)
    seq = data.roots[0]
    assert seq.name == b'SpecialIdle_DrvHorse_Crap'
    assert seq.cycle_type == N.CycleType.CYCLECLAMP and seq.frequency == 1
    assert seq.start_time == 0 and seq.stop_time == SECONDS
    assert {b.node_name for b in seq.controlled_blocks} == {f'Bip01 Tail{i:02}'.encode() for i in range(1,6)}
    assert any(k.value == b'drvcrap' and abs(k.time-DROP)<1e-5 for k in seq.text_keys.text_keys)
    for block in seq.controlled_blocks:
        assert block.priority > 30
        keys = block.interpolator.data.quaternion_keys
        assert len(keys) == 121
        assert keys[0].time == 0 and keys[-1].time == SECONDS
        rotations = [np.array([getattr(k.value, a) for a in 'wxyz']) for k in keys]
        assert all(abs(np.linalg.norm(q)-1)<1e-5 for q in rotations)
        assert np.linalg.norm(rotations[0]-rotations[-1]) < 1e-6
        assert all(np.dot(a,b)>.999 for a,b in zip(rotations,rotations[1:]))
        assert block.interpolator.data.translations.num_keys == 0
        assert block.interpolator.data.scales.num_keys == 0
    model = load(MODEL)
    assert (model.version,model.user_version,model.user_version_2) == (0x14020007,11,34)
    root = model.roots[0]
    assert root.name == b'DrvHorseManure'
    body = root.collision_object.body
    assert body.mass > 0 and int(body.motion_system) == 4 and int(body.quality_type) == 3
    assert int(body.havok_col_filter.layer) == 10
    assert body.restitution < .02 and body.inertia.m_11 > 0 and body.inertia.m_22 > 0 and body.inertia.m_33 > 0
    assert root.collision_object.target == root
    shapes = [s for s in root.children if isinstance(s,N.NiTriShape)]
    assert len(shapes) == 1
    geom = shapes[0].data
    assert geom.num_vertices == 1638 and geom.num_triangles == 2640
    vertices = np.array([v.as_list() for v in geom.vertices])
    normals = np.array([v.as_list() for v in geom.normals])
    assert np.isfinite(vertices).all() and np.isfinite(normals).all()
    assert np.allclose(np.linalg.norm(normals,axis=1),1,atol=1e-5)
    for tri in geom.get_triangles():
        a,b,c = vertices[list(tri)]
        face = np.cross(b-a,c-a)
        assert np.linalg.norm(face) > 1e-5
        assert np.dot(face,np.mean(normals[list(tri)],axis=0)) > 0
    for block in model.get_global_iterator():
        if isinstance(block,N.BSShaderTextureSet):
            for path in block.textures:
                if path: assert (ROOT/'mod'/path.decode().replace('\\','/')).is_file(), path
    records = list(manifest_records(json.loads(DEFAULT_MANIFEST.read_text())))
    record = next(r for r in records if int(r['form_id'],16) == 0x01000000 | BASE)
    assert record['signature'] == 'MSTT' and record['editor_id'] == 'DrvHorseManure'
    print('horse crap assets: native tail names, timing, pose continuity, winding, bounds, textures and physical MSTT passed')


if __name__ == '__main__':
    main()
