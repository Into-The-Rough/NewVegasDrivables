"""Inspect full stirrup-ring geometry against the skinned native boots."""
import json
import argparse
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from horse_motion_sources import SOURCE
import render_hap_horse_rider_composite as composite
from render_horse_canter_sequence import prepare
from horse_riding_preview_frame import node_matrix
from horse_riding_posture_study import connected_parts,evaluated_points
from horse_motion_import import install
from fit_horse_shared_tack import GAITS
from fit_horse_stirrups import FIT
from validate_horse_motion_tack import import_tack
from mathutils.kdtree import KDTree
from horse_canter_curves import blend


def signed_distance(bvh,point):
    nearest,normal,face,distance=bvh.find_nearest(point)
    if distance<1e-5:return 0
    #open neck/wrist boundaries can give odd ray counts for exterior boot points
    if (point-nearest).dot(normal)>1e-5:return distance
    votes=0
    #face normals misclassify points beyond a triangle edge; use independent crossing rays
    for direction in (Vector((1,.371,.173)).normalized(),Vector((.237,1,.419)).normalized(),Vector((.157,.293,1)).normalized()):
        origin=point.copy();crossings=0
        for _ in range(64):
            hit,normal,face,length=bvh.ray_cast(origin,direction)
            if hit is None:break
            crossings+=1;origin=hit+direction*.0001
        else:raise ValueError('boot ray did not leave body')
        votes+=crossings%2
    return -distance if votes>=2 else distance


def main():
    parser=argparse.ArgumentParser()
    for name,value in FIT.items():parser.add_argument('--'+name.replace('_','-'),type=float,default=value)
    parser.add_argument('--authoring',action='store_true')
    parser.add_argument('--gait')
    parser.add_argument('--stance',action='store_true')
    args=parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else [])
    install()
    work=ROOT/'build/horse-motion-implementation'
    args.trace=ROOT/'build/horse-canter-sequence/trace.csv'
    horse,rider,_,attachment,supports,_=prepare(args)
    supports.key.value=1
    parts=connected_parts(supports.saddle.data,evaluated_points(supports.saddle))
    rings={side:next(part for part in parts if ids[0] in part) for side,ids in supports.treads.items()}
    gaits={**GAITS,'Canter':'locomotion/mtdodgeforward','CanterLeft':'locomotion/mtjumploopleft','CanterRight':'locomotion/mtjumploopright'}
    if args.gait:gaits={args.gait:gaits[args.gait]}
    treads=supports.treads
    if not args.authoring:
        expected=[v.co.copy() for v in supports.key.data]
        tree=KDTree(len(expected))
        for index,point in enumerate(expected):tree.insert(point,index)
        tree.balance()
        native=import_tack(horse,(ROOT/'build/horse-stance-inertia/baseline' if args.stance else work/'staged')/'meshes/drivables/hap_horse/horse_creature.nif')
        mapping=[tree.find(v.co)[1:] for v in native.data.vertices]
        assert max(distance for index,distance in mapping)<.002
        rings={side:[i for i,(old,distance) in enumerate(mapping) if old in indices] for side,indices in rings.items()}
        treads={side:[i for i,(old,distance) in enumerate(mapping) if old in indices] for side,indices in treads.items()}
        supports.saddle=native
    samples={}
    for side,ids in rings.items():
        faces=[list(face.vertices) for face in supports.saddle.data.polygons if all(i in ids for i in face.vertices)]
        edges={tuple(sorted((face[i],face[(i+1)%len(face)]))) for face in faces for i in range(len(face))}
        samples[side]=[[i] for i in ids]+faces+list(edges)
    def measure():
        bvh=BVHTree.FromObject(supports.body,bpy.context.evaluated_depsgraph_get())
        inverse=supports.body.matrix_world.inverted();points=[inverse@p for p in evaluated_points(supports.saddle)]
        minimum=1e9;contact=0
        for side,groups in samples.items():
            for ids in groups:
                point=sum((points[i] for i in ids),Vector())/len(ids)
                distance=signed_distance(bvh,point)
                if distance<minimum:
                    minimum=distance
            contact=max(contact,min(bvh.find_nearest(points[i])[3] for i in treads[side]))
        return minimum,contact
    report={'clips':{},'blends':{},'fit':FIT,'native_reimport':not args.authoring}
    poses={}
    fixtures=[]
    for gait,file in gaits.items():
        hp=work/'full-staged/meshes/drivables/hap_horse'/(file+'.kf')
        if not hp.exists():hp=SOURCE/'meshes/drivables/hap_horse'/(file+'.kf')
        rp=work/'full-staged/meshes/characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')
        if args.stance:
            hp=ROOT/'build/horse-stance-inertia/baseline/meshes/drivables/hap_horse'/(file+'.kf')
            rp=ROOT/'build/horse-stance-inertia/staged/meshes/characters/_male/idleanims/drivables/horse_pack'/rp.name
        acts=[composite.import_kf(horse,str(hp),sample_fps=120),composite.import_kf(rider,str(rp),sample_fps=120)]
        start,end=composite.frame_range(acts[0]);minimum=1e9;contact=0;rows=[]
        for index in range(32):
            row=[]
            for actor,act in zip((horse,rider),acts):
                pose=composite.sample_basis(actor,act,start+(end-start)*index/32)
                row.append(pose);composite.apply_basis(actor,pose)
            rows.append(row)
            attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
            if args.stance and index%8==0:
                from horse_motion_asset_fit import local_transforms
                def native(name):
                    return 'Bip01 '+name[-1]+' '+name[6:-2] if name.startswith('Bip01 ') and name.endswith(('.L','.R')) else name
                fixtures.append(dict(gait=gait,phase=index/32,pose=local_transforms(rider),
                    parents={native(b.name):native(b.parent.name) if b.parent else None for b in rider.pose.bones}))
            distance,gap=measure();minimum=min(minimum,distance);contact=max(contact,gap)
        poses[gait]=rows
        report['clips'][gait]={'minimum_surface_distance':minimum,'maximum_tread_gap':contact}
        print('BOOT RING',gait,report['clips'][gait],flush=True)
    for first,second in [('Idle','Walk'),('Walk','Trot'),('Trot','Canter'),('Canter','Gallop'),('Gallop','Sprint'),('Canter','CanterLeft'),('Canter','CanterRight')]:
        if first not in poses or second not in poses:continue
        minimum=1e9;contact=0
        for phase in range(0,32,2):
            for step in range(11):
                for kind,actor in enumerate((horse,rider)):
                    composite.apply_basis(actor,blend([poses[first][phase][kind],poses[second][phase][kind]],[1-step/10,step/10]))
                attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
                distance,gap=measure();minimum=min(minimum,distance);contact=max(contact,gap)
        report['blends'][first+'-'+second]={'minimum_surface_distance':minimum,'maximum_tread_gap':contact}
        print('BOOT BLEND',first,second,report['blends'][first+'-'+second],flush=True)
    #surface contact differs from the earlier two-vertex sole anchor; report both limits explicitly
    report['limits']={'surface_contact_depth':.05,'tread_surface_gap':1.25}
    destination=ROOT/'build/horse-stance-inertia' if args.stance else work
    (destination/('boot-ring-'+args.gait+'.json' if args.gait else 'boot-ring-fit.json')).write_text(json.dumps(report,indent=2)+'\n')
    if args.stance:(destination/'native-rider-fixtures.json').write_text(json.dumps(fixtures,separators=(',',':'))+'\n')
    assert min(row['minimum_surface_distance'] for group in ('clips','blends') for row in report[group].values())>-.05
    assert max(row['maximum_tread_gap'] for group in ('clips','blends') for row in report[group].values())<1.25
    print('BOOT RING ROUNDTRIP PASS',flush=True)


if __name__=='__main__':main()
