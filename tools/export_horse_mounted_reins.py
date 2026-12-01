"""Build two native reins with separate grip/guide bones; preserve the tether."""
import json
from pathlib import Path
from horse_motion_sources import SOURCE

from pyffi.formats.nif import NifFormat
from validate_hap_rider_kf import load_nif

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'build/horse-motion-implementation'
HORSE = SOURCE/'meshes/drivables/hap_horse'


def nodes(data):
    return {bytes(block.name):block for block in data.get_global_iterator() if isinstance(block,NifFormat.NiNode)}


def parents(data):
    return {bytes(child.name):node for node in nodes(data).values() for child in node.children if child}


def add_bones(data,reference):
    available,source,ancestry = nodes(data),nodes(reference),parents(reference)
    layout = []
    for side in ('L','R'):
        for part in ('Head','Hand','Neck'):
            original = f'Reins_Bn_{part}_{side}'.encode()
            name = original if part=='Head' else ('DrvHorseRein'+('Grip' if part=='Hand' else 'Guide')+side).encode()
            parent = ancestry[original].name
            if name not in available:
                bone = NifFormat.NiNode()
                bone.name = name
                bone.flags = source[original].flags
                bone.set_transform(source[original].get_transform())
                available[parent].add_child(bone)
                available[name] = bone
            layout.append({'name':name.decode(),'source':original.decode(),'parent':parent.decode()})
    return available,layout


def reverse_faces(geometry):
    for triangle in geometry.data.triangles:
        triangle.v_2,triangle.v_3 = triangle.v_3,triangle.v_2
    partition = geometry.skin_instance.skin_partition
    if partition:
        for block in partition.skin_partition_blocks:
            assert block.num_strips==0, 'mirror needs explicit strip winding support'
            for triangle in block.triangles:
                triangle.v_2,triangle.v_3 = triangle.v_3,triangle.v_2


def anchor_bit(rein):
    skin = rein.skin_instance
    head = next(i for i,bone in enumerate(skin.bones) if bone.name.startswith(b'Reins_Bn_Head'))
    origin = skin.bones[head].get_transform(skin.skeleton_root).get_translation()
    transform = rein.get_transform(skin.skeleton_root)
    points = {}
    for i,vertex in enumerate(rein.data.vertices):
        point = vertex*transform
        key = tuple(round(v,4) for v in point.as_list())
        points.setdefault(key,[]).append(i)
    nearest = sorted(points,key=lambda p:sum((a-b)**2 for a,b in zip(p,origin.as_list())))[:4]
    fixed = {i for point in nearest for i in points[point]}
    for index,bone in enumerate(skin.data.bone_list):
        weights = {entry.index:entry.weight for entry in bone.vertex_weights if entry.index not in fixed}
        if index==head:
            weights.update({i:1.0 for i in fixed})
        bone.num_vertices = len(weights)
        bone.vertex_weights.update_size()
        for entry,(vertex,weight) in zip(bone.vertex_weights,sorted(weights.items())):
            entry.index,entry.weight = vertex,weight
    part = skin.partitions[0].body_part
    assert all(p.body_part==part for p in skin.partitions)
    lost = rein.update_skin_partition(maxbonesperpartition=18,maxbonespervertex=4,
        stripify=False,triangles=list(rein.data.get_triangles()),
        trianglepartmap=[part]*rein.data.num_triangles)
    assert lost==0
    return sorted(fixed)


def main():
    destination = WORK/'full-staged/meshes/drivables/hap_horse'
    reference = load_nif(HORSE/'skeleton.nif')
    reports = []
    for path in sorted(destination.glob('horse_creature*.nif')):
        data = load_nif(path)
        existing = list(data.get_global_iterator())
        assert not any(getattr(block,'name',b'').startswith(b'Mounted Reins') for block in existing), 'export tack afresh before adding reins'
        lead = next(block for block in existing if isinstance(block,NifFormat.NiTriShape) and block.name==b'Tether Lead')
        available,layout = add_bones(data,reference)
        parent = parents(data)[lead.name]
        for side in ('L','R'):
            donor = load_nif(path)
            rein = next(block for block in donor.get_global_iterator() if isinstance(block,NifFormat.NiTriShape) and block.name==b'Tether Lead')
            rein.skin_instance.skeleton_root = lead.skin_instance.skeleton_root
            for index,prop in enumerate(lead.properties):
                if not isinstance(prop,NifFormat.BSShaderPPLightingProperty):
                    rein.properties[index] = prop
            rein.name = ('Mounted Reins '+side).encode()
            for index,bone in enumerate(lead.skin_instance.bones):
                part = bone.name.decode().split('_')[2]
                name = ('Reins_Bn_Head_'+side if part=='Head' else
                        'DrvHorseRein'+('Grip' if part=='Hand' else 'Guide')+side).encode()
                rein.skin_instance.bones[index] = available[name]
            if side=='R':
                for vertex,normal in zip(rein.data.vertices,rein.data.normals):
                    vertex.x = -vertex.x
                    normal.x = -normal.x
                reverse_faces(rein)
            parent.add_child(rein)
            bit_vertices = anchor_bit(rein)
            rein.update_bind_position()
            rein.data.update_center_radius()
            rein.update_skin_center_radius()
            rein.update_tangent_space()
            reports.append({'file':path.name,'shape':rein.name.decode(),'vertices':rein.data.num_vertices,
                            'bones':[bone.name.decode() for bone in rein.skin_instance.bones],
                            'starts_hidden':bool(rein.flags&1),'bit_vertices':bit_vertices})
        with path.open('wb') as stream:
            data.write(stream)
    assert len(reports)==12
    skeleton = load_nif(HORSE/'skeleton.nif')
    add_bones(skeleton,reference)
    with (destination/'skeleton.nif').open('wb') as stream:
        skeleton.write(stream)
    (WORK/'reins-layout.json').write_text(json.dumps(layout,indent=2)+'\n')
    (WORK/'reins-mesh-report.json').write_text(json.dumps(reports,indent=2)+'\n')
    print('exported two mounted reins for six coats; separate grip/guide ownership; tether retained')


if __name__ == '__main__':
    main()
