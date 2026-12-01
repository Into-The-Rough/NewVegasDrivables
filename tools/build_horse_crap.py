"""Build a tail-only horse idle and a small, physical manure cluster."""

import json
import math
import shutil
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N

from build_vehicle_onebody import load, set_bound
from build_vehicle_bumpers import save
from build_vehicle_door_props import box_body
from finalize_pogo_rider_kf import copy_link
from finalize_horse_pet_kf import animation_pose
from build_highwayman_boot_prop import add_record
from make_esp import DEFAULT_MANIFEST, write_atomic

ROOT = Path(__file__).resolve().parents[1]
HORSE = ROOT / 'assets/work/hap-horse-spike/creature'
SOURCE = ROOT.parent / 'imported-poop-props-fnv/Data'
MODEL = ROOT / 'mod/meshes/drivables/hap_horse/horse_manure.nif'
CLIP = MODEL.parent / 'actions/SpecialIdle_DrvHorse_Crap.kf'
SECONDS = 4.0
DROP = 1.8
BASE = 0x000C17


def multiply(a, b):
    w, x, y, z = a
    v, i, j, k = b
    return (w*v-x*i-y*j-z*k, w*i+x*v+y*k-z*j,
        w*j-x*k+y*v+z*i, w*k+x*j-y*i+z*v)


def envelope(t):
    u = min(max(t / 0.9, 0), max((SECONDS-t) / 1.0, 0), 1)
    return u*u*(3-2*u)


def build_clip():
    CLIP.parent.mkdir(parents=True, exist_ok=True)
    data = load(HORSE / 'mtidle.kf')
    seq = data.roots[0]
    links = [b for b in seq.controlled_blocks if b.node_name.startswith(b'Bip01 Tail')]
    assert {b.node_name for b in links} == {f'Bip01 Tail{i:02}'.encode() for i in range(1, 6)}
    seq.num_controlled_blocks = len(links)
    seq.controlled_blocks.update_size()
    for dest, source in zip(seq.controlled_blocks, links):
        copy_link(dest, source)
        dest.priority = 60
        ip = dest.interpolator
        old = ip.data
        q = old.quaternion_keys[0].value if old and old.num_rotation_keys else ip.rotation
        rest = tuple(getattr(q, a) for a in 'wxyz')
        if old and old.translations.num_keys:
            for a in 'xyz': setattr(ip.translation, a, getattr(old.translations.keys[0].value, a))
        ip.data = N.NiTransformData()
        keys = ip.data
        keys.rotation_type = N.KeyType.LINEARKEY
        keys.num_rotation_keys = 121
        keys.quaternion_keys.update_size()
        for i, key in enumerate(keys.quaternion_keys):
            key.time = i / 30
            #parent-local +y is horse-right's negative axis: lift backwards, away from the rump
            lift = 48 if dest.node_name == b'Bip01 Tail01' else 0
            angle = math.radians(lift) * envelope(key.time)
            value = multiply((math.cos(angle/2), 0, math.sin(angle/2), 0), rest)
            for a, v in zip('wxyz', value): setattr(key.value, a, v)
    seq.name = b'SpecialIdle_DrvHorse_Crap'
    seq.cycle_type = N.CycleType.CYCLECLAMP
    seq.start_time = 0
    seq.stop_time = SECONDS
    seq.frequency = 1
    text = [(0, b'start'), (0, b'blendin: 0.3'), (DROP, b'drvcrap'),
        (3.7, b'blendout: 0.3'), (SECONDS, b'end')]
    seq.text_keys.num_text_keys = len(text)
    seq.text_keys.text_keys.update_size()
    for key, (t, value) in zip(seq.text_keys.text_keys, text):
        key.time, key.value = t, value
    save(data, CLIP)
    skeleton = load(HORSE / 'skeleton.nif')
    #merge only the new tail channels into the accepted idle for a full-pose check
    idle = load(HORSE / 'mtidle.kf').roots[0]
    original = animation_pose(skeleton, idle, 0)
    before = {n: original(n)[1] for n in
        (b'Bip01 Tail01', b'Bip01 Tail05', b'Bip01 L Foot', b'Bip01 R Foot', b'DrvHorseSaddle')}
    for b in idle.controlled_blocks:
        replacement = next((x for x in seq.controlled_blocks if x.node_name == b.node_name), None)
        if replacement:
            b.interpolator = replacement.interpolator
        else:
            #freeze the comparison's baseline body at frame zero
            d = b.interpolator.data
            if d:
                for key in d.quaternion_keys:
                    for a in 'wxyz': setattr(key.value, a, getattr(d.quaternion_keys[0].value, a))
                for key in d.translations.keys:
                    for a in 'xyz': setattr(key.value, a, getattr(d.translations.keys[0].value, a))
    hold = animation_pose(skeleton, idle, DROP)
    after = {n: hold(n)[1] for n in before}
    tip = b'Bip01 Tail05'
    assert after[tip][2] - before[tip][2] > 20, (before, after)
    assert after[tip][1] < before[tip][1] - 20, (before, after)
    for n in before:
        if n != tip: assert math.dist(before[n], after[n]) < 0.001, (n, before[n], after[n])
    return {'tail_tip_rest': before[tip], 'tail_tip_hold': after[tip],
        'seconds': SECONDS, 'drop_seconds': DROP, 'tracks': len(links)}


def build_model():
    model = load(SOURCE / 'meshes/poopprops/stool.nif')
    root = model.roots[0]
    root.name = b'DrvHorseManure'
    donor = root.collision_object.body
    shape = next(b for b in root.children if isinstance(b, N.NiTriShape))
    shape.name = b'Horse Manure'
    vertices, normals, uvs, triangles = [], [], [], []
    pieces = [(-6,-6,0,4.8,5.1,3.4), (4,-6,0,5.0,4.5,3.7),
        (-8,3,0,4.0,5.0,3.3), (1,3,0,5.1,4.8,3.6),
        (9,2,0,3.4,4.3,3.0), (-2,10,0,4.4,3.5,3.2)]
    rows, columns = 12, 20
    for index, (cx,cy,cz,rx,ry,rz) in enumerate(pieces):
        start = len(vertices)
        for row in range(rows+1):
            lat = math.pi * row / rows
            for col in range(columns+1):
                lon = 2*math.pi * col / columns
                unit = np.array((math.sin(lat)*math.cos(lon), math.sin(lat)*math.sin(lon), math.cos(lat)))
                bump = 1 + 0.075*math.sin(3*lon+index)*math.sin(lat)**2 + 0.045*math.sin(5*lat+index)
                vertices.append(tuple(np.array((cx,cy,cz)) + unit*np.array((rx,ry,rz))*bump))
                normal = unit / np.array((rx,ry,rz))
                normals.append(tuple(normal/np.linalg.norm(normal)))
                uvs.append((col/columns, row/rows))
        for row in range(rows):
            for col in range(columns):
                a = start + row*(columns+1)+col
                b = a+columns+1
                if row: triangles.append((a,b,a+1))
                if row < rows-1: triangles.append((a+1,b,b+1))
    geom = N.NiTriShapeData()
    geom.num_vertices = len(vertices)
    geom.has_vertices = True
    geom.has_normals = True
    geom.num_uv_sets = 1
    geom.vertices.update_size(); geom.normals.update_size(); geom.uv_sets.update_size()
    for i, (v,n,uv) in enumerate(zip(vertices,normals,uvs)):
        for a,x in zip('xyz',v): setattr(geom.vertices[i],a,x)
        for a,x in zip('xyz',n): setattr(geom.normals[i],a,x)
        geom.uv_sets[0][i].u, geom.uv_sets[0][i].v = uv
    geom.set_triangles(triangles)
    shape.data = geom
    shape.translation.x = shape.translation.y = shape.translation.z = 0
    shape.rotation.set_identity(); shape.scale = 1
    shape.update_tangent_space(); set_bound(geom)
    for block in model.get_global_iterator():
        if isinstance(block, N.NiMaterialProperty):
            block.glossiness = 4
            block.specular_color.r = block.specular_color.g = block.specular_color.b = 0.08
        if isinstance(block, N.BSShaderTextureSet):
            block.textures[0] = b'textures\\drivables\\hap_horse\\manure.dds'
            block.textures[1] = b'textures\\drivables\\hap_horse\\manure_n.dds'
    low = np.min(vertices,axis=0); high = np.max(vertices,axis=0)
    root.collision_object.body = box_body(donor, 0.7, high-low)
    body = root.collision_object.body
    body.shape.material.material = donor.shape.material.material
    body.friction = 0.9; body.restitution = 0.01; body.angular_damping = 0.8
    #the visual's bounds are not quite centred; keep the box inside its widest lumps
    body.shape.dimensions.x *= 0.85; body.shape.dimensions.y *= 0.85
    body.shape.radius = 0.02
    save(model, MODEL)
    textures = ROOT / 'mod/textures/drivables/hap_horse'
    textures.mkdir(parents=True,exist_ok=True)
    for suffix in ('', '_n'):
        shutil.copyfile(SOURCE/f'textures/poopprops/stool{suffix}.dds', textures/f'manure{suffix}.dds')
    return {'vertices': len(vertices), 'triangles': len(triangles), 'bounds': [low.tolist(), high.tolist()]}


def main():
    MODEL.parent.mkdir(parents=True,exist_ok=True)
    report = {'animation': build_clip(), 'model': build_model()}
    original = DEFAULT_MANIFEST.read_text()
    manifest = json.loads(original)
    add_record(manifest, BASE, MODEL, 'HorseManure')
    assert DEFAULT_MANIFEST.read_text() == original, 'manifest changed during asset build'
    write_atomic(DEFAULT_MANIFEST, (json.dumps(manifest,indent='\t')+'\n').encode())
    target = ROOT / 'build/horse_crap/asset_report.json'
    target.parent.mkdir(parents=True,exist_ok=True)
    target.write_text(json.dumps(report,indent=2)+'\n')
    preview_inputs(target.parent)
    print(json.dumps(report,indent=2))


def preview_inputs(work):
    data = load(ROOT / 'assets/work/hap-horse-spike/HAP_Horse_Idle.kf')
    tail = load(CLIP).roots[0]
    seq = data.roots[0]
    seq.stop_time = SECONDS
    seq.cycle_type = N.CycleType.CYCLECLAMP
    for block in seq.controlled_blocks:
        replacement = next((t for t in tail.controlled_blocks if t.node_name == b'Bip01 '+block.node_name),None)
        if replacement:
            block.interpolator = replacement.interpolator
        elif block.interpolator.data:
            keys = block.interpolator.data
            for key in keys.quaternion_keys:
                for a in 'wxyz': setattr(key.value,a,getattr(keys.quaternion_keys[0].value,a))
            for key in keys.translations.keys:
                for a in 'xyz': setattr(key.value,a,getattr(keys.translations.keys[0].value,a))
    save(data,work/'preview.kf')
    model = load(MODEL)
    shape = next(b for b in model.roots[0].children if isinstance(b,N.NiTriShape))
    geom = shape.data
    (work/'manure_mesh.json').write_text(json.dumps({
        'vertices':[v.as_list() for v in geom.vertices], 'triangles':geom.get_triangles(),
        'uvs':[(v.u,v.v) for v in geom.uv_sets[0]]}))


if __name__ == '__main__':
    main()
