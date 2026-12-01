"""Split existing rear glows and add fitted smashed faces without recutting the cars."""

import argparse
import hashlib
import io
import json
from functools import lru_cache
from pathlib import Path
import numpy as np
from build_vehicle_onebody import load,new_shape,set_bound
from build_highwayman_bonnet import detached_data,copy_properties
from build_old_rusty_bonnet import components,save
from make_esp import write_atomic
from pyffi.formats.nif import NifFormat as N

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'assets/work/fleet-rear-lights'
SPECS={'buggy':0xADB,'buggy_736':0xAF8,'highwayman':0xB03,'corvega':0xAFB,
       'old_rusty_car':0xAF3,'hotrod':0xADF,'patrol_car':0xB10,'death_car':0xB17,
       'truck_flatbed':0xAFE,'motor_chariot':0xBAD,'truck_army':0xCF7,'truck_fire':0xCFC}
GLOWS=('RearLampBrakeGlow','RearLampReverseGlow')


def path(vehicle):return ROOT/f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif'
def named(model):return {n.name.decode():n for n in model.roots[0].tree() if isinstance(n,N.NiAVObject)}

@lru_cache(maxsize=1)
def dead_donor():return load(path('hotrod'))


def split_surface(shape,body,central):
    transform=shape.get_transform(body)
    vertices=[v*transform for v in shape.data.vertices]
    groups=[[],[]]
    for t in shape.data.get_triangles():
        side=0 if central else int(sum(vertices[i].y for i in t)<0)
        assert central or all(vertices[i].y*(1 if side==0 else -1)>0 for i in t)
        groups[side].append(t)
    return [g for g in groups if g]


def authored(model):
    return any(name.startswith('RearLampDead') for name in named(model))
def existing_row(model,vehicle):
    #an authored car whose row never reached the header takes it from its split glows
    nodes=named(model);root=model.roots[0];boxes=[[],[]];inventory=[]
    for label in GLOWS:
        for side,suffix in enumerate('LR'):
            part=nodes.get(label+suffix)
            if part is None:continue
            inventory.append(dict(name=label+suffix,triangles=part.data.num_triangles))
            boxes[side].extend((v*part.get_transform(root)).as_list() for v in part.data.vertices)
    return dict(vehicle=vehicle,profile=SPECS[vehicle],parts=[dict(minimum=np.min(p,axis=0).tolist(),
        maximum=np.max(p,axis=0).tolist()) for p in boxes if p],meshes=inventory)
def header_has(profile):
    path=ROOT/'drivables/RearLightProfiles.h'
    return path.exists() and any(l.lstrip().startswith('{0x%06X,'%profile) for l in path.read_text().split('\n'))
def author(model,vehicle):
    nodes=named(model);body=nodes['Body'];central=vehicle=='buggy'
    assert not authored(model),'rear damage already authored'
    boxes=[[],[]];inventory=[]
    for label in GLOWS:
        source=nodes.get(label)
        if source is None:continue
        assert isinstance(source,N.NiTriShape) and not source.skin_instance
        parent=next(n for n in nodes.values() if isinstance(n,N.NiNode) and source in n.children)
        transform=source.get_transform(body)
        for side,triangles in enumerate(split_surface(source,body,central)):
            data=detached_data(source.data,triangles)
            part=new_shape(source,label+('L' if side==0 else 'R'),data)
            part.set_transform(source.get_transform());copy_properties(part,source,model)
            parent.add_child(part)
            dead=new_shape(source,f'RearLampDead{side}'+('Brake' if label==GLOWS[0] else 'Reverse'),
                           detached_data(source.data,triangles))
            dead.set_transform(source.get_transform(body));dead.flags|=1
            #reuse the working smashed headlamp shader, fitted to each actual lens footprint
            donor=dead_donor();source_dead=named(donor)['HeadlampDeadL']
            copy_properties(dead,source_dead,donor)
            for group in components(dead.data):
                ids=sorted({i for t in group for i in t})
                points=np.array([dead.data.vertices[i].as_list() for i in ids])
                low,high=points.min(axis=0),points.max(axis=0)
                for i in ids:
                    v=dead.data.vertices[i];uv=dead.data.uv_sets[0][i]
                    uv.u=.05+.9*(v.y-low[1])/max(high[1]-low[1],.001)
                    uv.v=.95-.9*(v.z-low[2])/max(high[2]-low[2],.001)
            for v,n in zip(dead.data.vertices,dead.data.normals):
                v.x+=n.x*.12;v.y+=n.y*.12;v.z+=n.z*.12
            set_bound(dead.data);dead.update_tangent_space();body.add_child(dead)
            boxes[side].extend((v*source.get_transform(model.roots[0])).as_list() for v in data.vertices)
            inventory.append(dict(name=part.name.decode(),triangles=len(triangles)))
        parent.remove_child(source)
    assert boxes[0] and (central or boxes[1])
    return dict(vehicle=vehicle,profile=SPECS[vehicle],parts=[dict(minimum=np.min(p,axis=0).tolist(),
        maximum=np.max(p,axis=0).tolist()) for p in boxes if p],meshes=inventory)


def verify_split(source,pieces):
    def corners(shape):
        result=[]
        for t in shape.data.get_triangles():
            result.append(tuple(tuple(shape.data.vertices[i].as_list()+shape.data.normals[i].as_list()
                +shape.data.uv_sets[0][i].as_list()) for i in t))
        return sorted(result)
    assert pieces and corners(source)==sorted(c for p in pieces for c in corners(p)),source.name
    for p in pieces:
        assert source.get_transform().get_hash()==p.get_transform().get_hash()
        assert source.flags==p.flags
        assert [q.get_hash() for q in source.properties]==[q.get_hash() for q in p.properties]
        assert not p.skin_instance


def verify(before,after,vehicle):
    old,new=named(before),named(after)
    assert before.roots[0].collision_object.get_hash()==after.roots[0].collision_object.get_hash()
    for name,n in old.items():
        if name in GLOWS:
            pieces=[new[name+s] for s in ('L','R') if name+s in new]
            verify_split(n,pieces)
            continue
        assert name in new,(vehicle,name)
        actual=new[name]
        assert n.get_transform().get_hash()==actual.get_transform().get_hash() and n.flags==actual.flags,(vehicle,name)
        if isinstance(n,N.NiGeometry):
            assert n.data.get_hash()==actual.data.get_hash(),(vehicle,name)
            assert [p.get_hash() for p in n.properties]==[p.get_hash() for p in actual.properties],(vehicle,name)
            if n.skin_instance:assert n.skin_instance.get_hash()==actual.skin_instance.get_hash(),(vehicle,name)
    for name,n in new.items():
        if not name.startswith('RearLampDead'):continue
        assert n.flags&1 and not n.skin_instance and n.data.num_triangles
        assert all(np.isfinite(v.as_list()).all() for v in n.data.vertices)


def merge_profile_blocks(path,blocks,fresh):
    #the header is shared with other authoring passes, only this run's profiles are replaced
    if not path.exists():
        write_atomic(path,'\n'.join(fresh).encode());return
    lines=path.read_text().split('\n')
    for profile,block in blocks.items():
        prefix='{0x%06X,'%profile
        starts=[i for i,l in enumerate(lines) if l.lstrip().startswith(prefix)]
        if starts:
            start=starts[0];end=next(i for i in range(start,len(lines)) if lines[i].lstrip().startswith('}}'))
            lines[start:end+1]=block
        else:
            open_=next(i for i,l in enumerate(lines) if l.rstrip().endswith('kProfiles[] = {'))
            close=next(i for i in range(open_,len(lines)) if lines[i].strip()=='};')
            lines[close:close]=block
    write_atomic(path,'\n'.join(lines).encode())
def header(rows):
    out=['#pragma once','','namespace Drivables::RearLightProfiles','{',
         '\tstruct Part { float minimum[3], maximum[3]; };',
         '\tstruct Profile { unsigned profileLow, count; Part parts[2]; };',
         '\tinline constexpr Profile kProfiles[] = {']
    blocks={}
    for r in rows:
        block=[f'\t\t{{0x{r["profile"]:06X}, {len(r["parts"])}, {{']
        for p in r['parts']:
            values=['{'+', '.join(f'{v:.6f}f' for v in p[k])+'}' for k in ('minimum','maximum')]
            block.append('\t\t\t{'+', '.join(values)+'},')
        block.append('\t\t}},')
        out+=block;blocks[r['profile']]=block
    out+=['\t};','\tinline const Profile* Find(unsigned profile) {',
          '\t\tfor (const auto& p : kProfiles) if (p.profileLow == (profile & 0x00FFFFFF)) return &p;',
          '\t\treturn nullptr;','\t}','}','']
    merge_profile_blocks(ROOT/'drivables/RearLightProfiles.h',blocks,out)


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--install',action='store_true');args=parser.parse_args()
    rows=[];reported=[]
    for vehicle in SPECS:
        target=path(vehicle);original=target.read_bytes();before=load(target);model=load(target)
        if authored(model):
            row=existing_row(model,vehicle);reported.append(row)
            if not header_has(SPECS[vehicle]):rows.append(row);print(vehicle,'already authored, header row added',flush=True)
            else:print(vehicle,'already authored, header row kept',flush=True)
            continue
        if not any(label in named(model) for label in GLOWS):
            print(vehicle,'has no rear glows yet, skipped',flush=True);continue
        row=author(model,vehicle);output=target if args.install else WORK/vehicle/target.name
        assert target.read_bytes()==original,'concurrent vehicle edit'
        stream=io.BytesIO();model.write(stream);reread=N.Data();reread.read(io.BytesIO(stream.getvalue()))
        verify(before,reread,vehicle)
        row['source_sha256']=hashlib.sha256(original).hexdigest()
        row['output_sha256']=hashlib.sha256(stream.getvalue()).hexdigest()
        write_atomic(output,stream.getvalue());rows.append(row)
        print(vehicle,row['meshes'],'collision and other geometry unchanged',flush=True)
    header(rows)
    #the report keeps every vehicle's row, this run replaces only its own
    report=json.loads((WORK/'report.json').read_text()) if (WORK/'report.json').exists() else []
    known={r['vehicle'] for r in report}
    report=[r for r in report if r['vehicle'] not in {row['vehicle'] for row in rows}]+rows+[r for r in reported if r['vehicle'] not in known]
    report.sort(key=lambda r:list(SPECS).index(r['vehicle']))
    write_atomic(WORK/'report.json',(json.dumps(report,indent=2)+'\n').encode())


if __name__=='__main__':main()
