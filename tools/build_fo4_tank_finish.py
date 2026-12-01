"""Fit the development tank's collision and verify the shipped rig contract."""
import json
import os
import shutil
import sys
from pathlib import Path
if os.environ.get('PYTHONHASHSEED')!='0':
    env=os.environ.copy();env['PYTHONHASHSEED']='0';os.execve(sys.executable,[sys.executable]+sys.argv,env)
import build_phys_proxy as physics
import build_vehicle_onebody as onebody
import build_dynamic_wrecks as wreck
import add_tire_fx_nodes as fx
import add_pershing_environment as env
import validate_pershing as validation
from pyffi.formats.nif import NifFormat
import numpy as np
from scipy.spatial import cKDTree
from build_alien_craft import local_matrix,set_rows

ROOT=Path(__file__).resolve().parents[1]
MESH=ROOT/'mod/meshes/drivables/fo4-tank'
WORK=ROOT/'assets/work/fo4-tank'
TARGET='fo4-tank'
MASS=42000.
INTERMEDIATES=('skeleton.nif','fo4-tank.nif','fo4-tank_hulk.nif','fo4-tank_physproxy.nif','fo4-tank_onebody.nif')

def main():
    intermediate_dir=WORK/'build_meshes'
    intermediate_dir.mkdir(parents=True,exist_ok=True)
    for name in INTERMEDIATES:
        if not (MESH/name).exists() and (intermediate_dir/name).exists():shutil.copyfile(intermediate_dir/name,MESH/name)
    #the dynamic wreck changes flags and sleeping policy; it cannot seed the live proxy
    pristine=intermediate_dir/'fo4-tank_hulk_source.nif'
    if not pristine.is_file():raise RuntimeError('rebuild with build_fo4_tank_assets.sh to export the pristine hulk')
    shutil.copyfile(pristine,MESH/'fo4-tank_hulk.nif')
    fx.TARGETS[TARGET]=(Path('mod/meshes/drivables/fo4-tank/skeleton.nif'),('FL','FR','RL','RR'),-150.)
    fx.process_target(TARGET,False,None)
    final_hulk=MESH/'fo4_tank_hulk.nif'
    if final_hulk.exists():final_hulk.unlink()
    physics.build(TARGET,'',False,True,MASS,24,0,0,'',False,True)
    onebody.SPECS[TARGET]=(MASS,5.)
    onebody.PRESERVED_SKINS[TARGET]={'TrackL','TrackR'}
    onebody.PROXY_OVERHANGS[TARGET]={'Gun'}
    onebody.RIGID_VISUAL_NODES={'Body'}
    onebody.build(TARGET)
    fx.process_target(TARGET,False,None,True)
    wreck.rebuild(TARGET,False)
    env.DIFFUSE=b'textures\\drivables\\fo4_tank_d.dds'
    env.MASK=b'textures\\drivables\\fo4_tank_m.dds'
    for path in [MESH/'fo4-tank.nif',MESH/'fo4-tank_onebody.nif']:
        env.apply(path,False);env.apply(path,True)
    for suffix in ('onebody','hulk'):shutil.copyfile(MESH/f'fo4-tank_{suffix}.nif',MESH/f'fo4_tank_{suffix}.nif')
    report=json.loads((WORK/'build_report.json').read_text())
    validation.LINKS=56;validation.WHEELS=16;validation.MASS=MASS
    validation.RIGID_SHAPES={'FO4TankHull':'Body','SuspensionL':'Body','SuspensionR':'Body','Turret':'Turret','Gun':'Gun'}
    validation.TEXTURES={k.replace('pershing','fo4_tank'):v for k,v in validation.TEXTURES.items()}
    validation.LENGTH_RANGE=(525,527);validation.TRACK_WIDTH_RANGE=(245,248)
    report['dimensions']=[b-a for a,b in zip(report['game_bounds']['minimum'],report['game_bounds']['maximum'])]
    report['road_wheels']={where:{side:report['road_wheels'][side][where] for side in 'LR'} for where in ('front','rear')}
    failures=[]
    validation.check_skeleton(validation.load(MESH/'skeleton.nif'),report,failures)
    validation.check_body(validation.load(MESH/'fo4-tank.nif'),failures)
    validation.check_onebody(validation.load(MESH/'fo4_tank_onebody.nif'),report,failures)
    hulk=validation.load(MESH/'fo4_tank_hulk.nif')
    if not isinstance(hulk.roots[0],NifFormat.BSFadeNode) or hulk.roots[0].collision_object is None:failures.append('hulk root/collision contract')
    hulk_shapes=[b for b in hulk.get_global_iterator() if isinstance(b,NifFormat.NiTriShape)]
    if len(hulk_shapes)!=39 or any(s.skin_instance for s in hulk_shapes):failures.append('hulk rigid geometry contract')
    hulk_diffuse={bytes(b.textures[0]) for b in hulk.get_global_iterator() if isinstance(b,NifFormat.BSShaderTextureSet)}
    if hulk_diffuse!={b'textures\\drivables\\fo4_tank_hulk_d.dds'}:failures.append('hulk diffuse contract')
    validation.check_textures(ROOT/'mod/textures/drivables',failures)
    #the rest of the geometry and track pitch limits are donor-specific
    if not 10 < report['belts']['TrackL']['pitch'] < 15:failures.append('track pitch outside expected donor range')
    data=validation.load(MESH/'fo4_tank_onebody.nif')
    live_root=data.roots[0]
    live_collision=live_root.collision_object
    bsx=[extra.integer_data for extra in live_root.get_extra_datas() if isinstance(extra,NifFormat.BSXFlags)]
    if bsx!=[146] or (live_collision.flags,live_collision.body.deactivator_type,live_collision.body.solver_deactivation)!=(1,1,1):failures.append('live physics inherited dynamic-wreck state')
    nodes=validation.nodes_by_name(data)
    muzzle=nodes['ProjectileNode']
    if abs(muzzle.translation.y)>1e-4 or abs(muzzle.translation.z)>1e-4 or not muzzle.rotation.is_identity():failures.append('muzzle is not on the neutral +x bore')
    for shape in data.get_global_iterator():
        if not isinstance(shape,NifFormat.NiTriShape) or not shape.name.startswith(b'TrkWhl'):continue
        centre=report['wheels'][shape.name.decode()]['centre']
        radial=[(v.x-centre[0])*n.x+(v.z-centre[2])*n.z for v,n in zip(shape.data.vertices,shape.data.normals) if abs(n.y)<.5]
        if not radial or min(radial)<=0:failures.append(shape.name.decode()+' has inward tread normals')
    tracks=[b for b in data.get_global_iterator() if isinstance(b,NifFormat.NiTriShape) and b.name in (b'TrackL',b'TrackR')]
    seam_errors={}
    for track in tracks:
        skin=track.skin_instance;owner={}
        for i,bone in enumerate(skin.data.bone_list):
            for weight in bone.vertex_weights:
                if abs(weight.weight-1)>1e-5:failures.append('track vertex is not rigid')
                owner[weight.index]=i
        for tri in track.data.get_triangles():
            if len({owner[v] for v in tri})!=1:failures.append('continuous belt triangle crosses link bones')
        if len(set(owner.values()))!=56:failures.append('track has missing geometry owners')
        signatures=[]
        for index in range(56):
            signatures.append(sorted(tuple(round(float(n),6) for n in (track.data.uv_sets[0][i].u,track.data.uv_sets[0][i].v)) for i,bone in owner.items() if bone==index))
        if any(signature!=signatures[0] for signature in signatures):failures.append('track UVs change when phase wraps')
        rest=np.array([v.as_tuple() for v in track.data.vertices])
        bones=sorted(skin.bones,key=lambda b:b.name)
        saved=[local_matrix(bone) for bone in bones]
        for i,bone in enumerate(bones):
            next_pose=saved[(i+1)%len(bones)]
            set_rows(bone,next_pose[:3,:3].T)
            bone.translation.x,bone.translation.y,bone.translation.z=next_pose[:3,3]
        moved,_=track.get_skin_deformation()
        moved=np.array([v.as_tuple() for v in moved])
        seam=max(float(cKDTree(rest).query(moved)[0].max()),float(cKDTree(moved).query(rest)[0].max()))
        seam_errors[track.name.decode()]=seam
        if seam>.001:failures.append('track geometry jumps when phase wraps')
        for bone,pose in zip(bones,saved):
            set_rows(bone,pose[:3,:3].T)
            bone.translation.x,bone.translation.y,bone.translation.z=pose[:3,3]
    result={'passed':not failures,'failures':failures,'render_triangles':report['render_triangles'],'links_per_side':56,'animated_wheels_per_side':16,'static_rollers_per_side':3,'mass':MASS,'phase_wrap_max_error':seam_errors}
    if failures:
        (WORK/'validation_report.json').write_text(json.dumps(result,indent=2)+'\n')
        raise SystemExit(json.dumps(result,indent=2))
    for name in INTERMEDIATES:shutil.move(MESH/name,intermediate_dir/name)
    (WORK/'validation_report.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2))

if __name__=='__main__':main()
