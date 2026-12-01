"""check the unit beam, material ownership and preservation of the existing bird."""
import argparse
import hashlib
import io
import math
from pathlib import Path
from build_vertibird_searchlight import MESH, N, read, install_searchlight


def packed(data):
    output=io.BytesIO()
    data.write(output)
    return output.getvalue()


def validate(path, before=None):
    data=read(path.read_bytes())
    root=data.roots[0]
    rot=next(b for b in root.tree() if getattr(b,"name",None)==b"RotControl")
    mount,=[b for b in rot.children if b and b.name==b"SearchlightMount"]
    beam,=list(mount.children)
    assert beam.name==b"SearchlightBeam" and type(beam) is N.NiTriShape
    assert mount.collision_object is None and beam.collision_object is None
    assert mount.controller is None and beam.controller is None
    assert mount.translation.x==300 and mount.translation.z==-14
    assert beam.flags & 1 and beam.scale==1
    assert any(isinstance(e,N.NiStringExtraData) and e.string_data==b"NiOptimizeKeep" for e in mount.extra_data_list)
    assert beam.data.num_vertices==68 and beam.data.num_triangles==96
    assert beam.data.has_vertex_colors and beam.data.num_uv_sets==1
    for v in beam.data.vertices:
        assert all(math.isfinite(a) for a in (v.x,v.y,v.z))
        assert -.00001 <= v.x <= 1.00001 and math.hypot(v.y,v.z) <= .12001
    assert min(c.a for c in beam.data.vertex_colors)==0
    shader=next(p for p in beam.properties if isinstance(p,N.BSShaderNoLightingProperty))
    assert shader.file_name==b"textures\\drivables\\headlight_cone.dds"
    assert shader.shader_flags.sf_z_buffer_test and not shader.shader_flags_2.sf_2_z_buffer_write
    assert Path('mod',shader.file_name.decode().replace('\\','/')).is_file()
    props={id(p) for p in beam.properties}
    for b in root.tree():
        if b is not beam and isinstance(b,N.NiGeometry):
            assert not props.intersection(id(p) for p in b.properties)
    original=packed(data)
    install_searchlight(data)
    assert packed(data)==original
    if before:
        rot=next(b for b in data.roots[0].tree() if getattr(b,'name',None)==b'RotControl')
        mount=next(b for b in rot.children if b and b.name==b'SearchlightMount')
        rot.remove_child(mount)
        assert packed(data)==packed(read(before.read_bytes())), 'existing bird changed'
    print('PASS unit cone, hidden default, depth test, private materials, texture, idempotence and original asset preservation')
    print('SHA256',hashlib.sha256(path.read_bytes()).hexdigest())


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mesh',type=Path,default=MESH)
    parser.add_argument('--before',type=Path)
    args=parser.parse_args()
    validate(args.mesh,args.before)
