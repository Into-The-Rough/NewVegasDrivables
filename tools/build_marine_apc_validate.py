"""Check the serialized APC against the onebody and Tracks asset contracts."""
import hashlib
import json
import os
import struct
import sys
from pathlib import Path
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
import numpy as np
from scipy.spatial.transform import Rotation, Slerp
from pyffi.formats.nif import NifFormat as N
from build_marine_apc import ROOT,WORK,OUT,MASS,shape_geometry,scene_metrics
from build_alien_craft import load,local_matrix,set_rows
from add_tire_fx_nodes import index_scene,ensure_emitter,ensure_engine_smoke


def main():
    reports=[]
    for filename in ('marine_apc_onebody.nif','marine_apc_hulk.nif'):
        data=load(OUT/filename);root=data.roots[0];wreck='hulk' in filename
        blocks=list(data.get_global_iterator());nodes={b.name.decode():b for b in blocks if isinstance(b,N.NiNode)}
        shapes=[b for b in blocks if isinstance(b,N.NiTriShape) and not b.name.startswith(b'DrvDirt')]
        dust={b.name:b for b in blocks if isinstance(b,N.NiTriShape) and b.name.startswith(b'DrvDirt')}
        assert set(dust)==(set() if wreck else {b'DrvDirtMarineAPCHull',b'DrvDirtMarineAPCRearRamp'})
        assert all(b.flags&1 and not b.skin_instance for b in dust.values())
        assert data.version==0x14020007 and data.user_version==11 and data.user_version_2==34
        assert len(shapes)==(17 if wreck else 18) and sum(s.data.num_triangles for s in shapes)==9996
        assert len({id(p) for s in shapes for p in s.get_properties() if isinstance(p,N.BSShaderPPLightingProperty)})==(17 if wreck else 18)
        body=root.collision_object.body
        assert body.mass==MASS and body.motion_system==3 and body.quality_type==5
        assert body.havok_col_filter.layer==(4 if wreck else 35)
        assert root.rotation.is_identity() and root.scale==1 and root.translation.as_tuple()==(0,0,0)
        collision_shapes=list(body.shape.sub_shapes) if isinstance(body.shape,N.bhkListShape) else [body.shape]
        for shape in collision_shapes:
            hull=np.array([v.as_list()[:3] for v in shape.vertices]);planes=np.array([v.as_list() for v in shape.normals])
            assert np.max(hull@planes[:,:3].T+planes[:,3])<.002
        bound=next(x for x in root.get_extra_datas() if isinstance(x,N.BSBound));low=np.array(bound.center.as_tuple())-np.array(bound.dimensions.as_tuple());high=np.array(bound.center.as_tuple())+np.array(bound.dimensions.as_tuple())
        metrics=scene_metrics(root)
        assert np.all(low<=metrics[2]+.001) and np.all(high>=metrics[3]-.001)
        if wreck:assert max(abs(low-metrics[2]))<.001 and max(abs(high-metrics[3]))<.001
        if not wreck:
            fx_nodes,parents=index_scene(data)
            for side in ('FL','FR','RL','RR'):
                ensure_emitter('marine-apc',fx_nodes,parents,side,'TireSmoke',24,True)
                ensure_emitter('marine-apc',fx_nodes,parents,side,'TireDust',4,True)
            ensure_engine_smoke(fx_nodes,parents,-180,True)
        errors=[]
        posed_preview=shape_geometry(root)
        for side in ('L','R'):
            wheels=[nodes[f'TrkWhl{side}{i:02d}'] for i in range(1,8)]
            assert all(w.rotation.is_identity() for w in wheels)
            track=next(s for s in shapes if s.name==('Track'+side).encode())
            if wreck:assert track.skin_instance is None;continue
            links=[nodes[f'Trk{side}{i:02d}'] for i in range(64)]
            centers=np.array([link.translation.as_tuple() for link in links]);delta=np.roll(centers,-1,axis=0)-centers
            assert np.all(delta[centers[:,2]<6,0]<0), 'forward bottom belt must travel rearward'
            assert np.max(np.linalg.norm(delta,axis=1))<14
            skin=track.skin_instance;assert skin.skeleton_root is root and list(skin.bones)==links
            used=[]
            for bone in skin.data.bone_list:
                assert bone.num_vertices==24
                used.extend(w.index for w in bone.vertex_weights)
                assert all(w.weight==1 for w in bone.vertex_weights)
            assert sorted(used)==list(range(track.data.num_vertices))
            parts=skin.skin_partition.skin_partition_blocks
            assert len(parts)==4 and all(p.num_bones<=18 for p in parts)
            assert sum(p.num_triangles for p in parts)==track.data.num_triangles
            deformed,_=track.get_skin_deformation();rest=np.array([v.as_tuple() for v in track.data.vertices]);actual=np.array([v.as_tuple() for v in deformed]);error=float(np.max(np.abs(rest-actual)));errors.append(error);assert error<.001
            saved=[local_matrix(link) for link in links]
            for i,link in enumerate(links):
                a,b=saved[i],saved[(i+1)%64]
                rotation=Slerp([0,1],Rotation.from_matrix([a[:3,:3],b[:3,:3]]))([.5]).as_matrix()[0]
                position=(a[:3,3]+b[:3,3])*.5
                set_rows(link,rotation.T);link.translation.x,link.translation.y,link.translation.z=position
            deformed,_=track.get_skin_deformation();posed=np.array([v.as_tuple() for v in deformed]);assert np.isfinite(posed).all()
            next(part for part in posed_preview if part['name']=='Track'+side)['vertices']=posed.tolist()
            for i in range(64):
                before=rest[i*24:(i+1)*24];after=posed[i*24:(i+1)*24]
                assert np.max(np.abs(np.linalg.norm(before-before[0],axis=1)-np.linalg.norm(after-after[0],axis=1)))<.001
            for link,matrix in zip(links,saved):
                set_rows(link,matrix[:3,:3].T);link.translation.x,link.translation.y,link.translation.z=matrix[:3,3]
        if not wreck:(WORK/'controls_geometry.json').write_text(json.dumps(posed_preview,separators=(',',':')))
        reports.append(dict(file=filename,render_shapes=len(shapes),triangles=metrics[0],body_mass=body.mass,bind_error_max=max(errors,default=0),track_half_step_rigidity='passed' if not wreck else 'baked rigid',sha256=hashlib.sha256((OUT/filename).read_bytes()).hexdigest()))
    for stem,format in [('d',b'DXT1'),('n',b'DXT5'),('hulk_d',b'DXT1')]:
        raw=(ROOT/f'mod/textures/drivables/marine_apc_{stem}.dds').read_bytes()
        assert raw[:4]==b'DDS ' and raw[84:88]==format
        assert struct.unpack_from('<II',raw,12)==(4096,4096) and struct.unpack_from('<I',raw,28)[0]==13
    report={'status':'passed','models':reports,'textures':'4096 BC1 diffuse/wreck, BC3 normal-gloss; complete13-level mip chains','game_tested':False}
    (WORK/'validation_report.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))
if __name__=='__main__':main()
