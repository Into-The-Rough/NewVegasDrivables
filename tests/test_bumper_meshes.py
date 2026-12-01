#!/usr/bin/env python3
"""Exercise production bumper admission using native rigid-triangle pick semantics."""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_vehicle_bumpers import SPECS, model_path, load, name
from build_vehicle_door_props import UNITS_PER_HAVOK
from pyffi.formats.nif import NifFormat as N


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--sanitize',action='store_true')
    parser.add_argument('--baseline',help='Replay the same fixtures against Bumpers.cpp from this commit')
    args=parser.parse_args()
    #imported cars and the motorcycle trim are authored outside the bumper builder, their outer shapes are named
    #fixed trim never moves off its rest pose, so its triangles are placed in model space
    imported={'interceptor':dict(profile=0x000C8A,parts=[dict(shapes=['InterceptorExterior_BumperFront']),dict(shapes=['InterceptorExterior_BumperRear'])]),
              'desoto':dict(profile=0x000C8C,parts=[dict(shapes=['DeSotoBody_BumperFront']),dict(shapes=['DeSotoBody_BumperRear'])]),
              'jeep_army':dict(profile=0x000DD0,parts=[dict(shapes=['JeepArmyFrontBumperPanel']),dict(shapes=['JeepArmyRearBumperPanel'])]),
              'motorcycle':dict(profile=0x000AE9,model=True,parts=[dict(shapes=['Anims_Steer_Fendr_2']),dict(shapes=['Moto_Trunk_'])])}
    triangles=[]
    for car,spec in {**SPECS,**imported}.items():
        model=load(model_path(car))
        for side,part in enumerate(spec['parts']):
            for shape in model.roots[0].tree():
                label=getattr(shape,'name',b'')
                if not (label in [n.encode() for n in part['shapes']] if 'shapes' in part else label.startswith((part['stem']+'Panel').encode())):continue
                assert not shape.skin_instance
                if spec.get('model'):
                    transform=shape.get_transform(model.roots[0]);vertices=[v*transform for v in shape.data.vertices]
                else:
                    assert shape.get_transform().is_identity();vertices=shape.data.vertices
                for t in shape.data.get_triangles():
                    points=['{'+','.join(f'{x:.9f}f' for x in vertices[i].as_tuple())+'}' for i in t]
                    triangles.append('{'+f'{spec["profile"]},{side},'+','.join(points)+'}')
    death=load(model_path('death_car'))
    shell=max((s for s in death.roots[0].collision_object.body.shape.get_global_iterator()
               if isinstance(s,N.bhkConvexVerticesShape) and min(v.x for v in s.vertices)>=0),
              key=lambda s:max(v.x for v in s.vertices))
    plane=next(p for p in shell.normals if p.x>.9)
    front_plane=[plane.x,plane.y,plane.z,plane.w*UNITS_PER_HAVOK]
    shell_bottom=min(v.z*UNITS_PER_HAVOK for v in shell.vertices)
    code=r'''
#define BUMPER_MESH_TEST
#include "tests/BumpersHarness.cpp"
struct Triangle{unsigned profile,side;NiVector3 a,b,c;};
static Triangle triangles[]={TRIANGLES};
static float shellPlane[]={SHELL_PLANE};
static float shellBottom=SHELL_BOTTOM;
static Fixture* current;
NiVector3 add(NiVector3 a,NiVector3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
NiVector3 sub(NiVector3 a,NiVector3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
NiVector3 mul(NiVector3 a,float b){return {a.x*b,a.y*b,a.z*b};}
float dot(NiVector3 a,NiVector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
NiVector3 cross(NiVector3 a,NiVector3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
NiVector3 rotate(NiMatrix33& m,NiVector3 p){return {dot({m.cr[0][0],m.cr[0][1],m.cr[0][2]},p),dot({m.cr[1][0],m.cr[1][1],m.cr[1][2]},p),dot({m.cr[2][0],m.cr[2][1],m.cr[2][2]},p)};}
NiVector3 world(NiAVObject* node,NiVector3 p){return add(current->root.WorldTranslate(),rotate(current->root.WorldRotate(),add(node->LocalTranslate(),rotate(node->LocalRotate(),p))));}
bool pick(NiAVObject* node,NiVector3 o,NiVector3 d,float& distance){
    unsigned side=node==&current->rear;distance=1e20f;
    for(auto t:triangles){
        if(t.profile!=current->ref.profile||t.side!=side)continue;
        auto a=world(node,t.a),b=world(node,t.b),c=world(node,t.c);
        auto e1=sub(b,a),e2=sub(c,a),p=cross(d,e2);float det=dot(e1,p);
        if(fabsf(det)<1e-6f)continue;
        auto s=sub(o,a);float u=dot(s,p)/det;if(u<0||u>1)continue;
        auto q=cross(s,e1);float v=dot(d,q)/det;if(v<0||u+v>1)continue;
        float hit=dot(e2,q)/det;if(hit>=0&&hit<distance)distance=hit;
    }
    return distance<1e20f;
}
int main(){
    using namespace Bumpers;
    unsigned exercised=0,meleeHits=0,shellHits=0,oldGateMisses=0;
    trianglePick=pick;
    for(const auto& profile:BumperProfiles::kProfiles)for(float yaw:{0.f,1.5707963f,2.3f})for(float pitch:{0.f,.16f}){
        Fixture f(100,profile.profileLow);current=&f;Reset();
        f.front.name=profile.parts[0].node;if(profile.count>1)f.rear.name=profile.parts[1].node;
        auto& m=f.root.WorldRotate().cr;float cy=cosf(yaw),sy=sinf(yaw),cp=cosf(pitch),sp=sinf(pitch);
        float values[9]={cy*cp,-sy,cy*sp,sy*cp,cy,sy*sp,-sp,0,cp};memcpy(m,values,sizeof(values));
        f.root.WorldTranslate()={66000,117000,-180};Apply(&f.ref);
        for(unsigned loose=0;loose<2;++loose){
            if(loose){auto state=Find(100,profile.profileLow,true);for(unsigned s=0;s<profile.count;++s)state->damage[s]=profile.parts[s].health*.5f;Apply(&f.ref);}
            for(unsigned side=0;side<profile.count;++side){
                auto node=side?&f.rear:&f.front;unsigned hits=0,melee=0;
                for(auto t:triangles){
                    if(t.profile!=profile.profileLow||t.side!=side)continue;
                    auto a=world(node,t.a),b=world(node,t.b),c=world(node,t.c),normal=cross(sub(b,a),sub(c,a));
                    float length=sqrtf(dot(normal,normal));if(length<1e-5f)continue;
                    normal=mul(normal,1/length);auto contact=mul(add(add(a,b),c),1.f/3);
                    Projectile p;p.position=add(contact,mul(normal,120));p.vector104=mul(normal,-1);
                    auto shot=CaptureShot(&p,&f.ref,contact);
                    if(shot.refID){assert(shot.side==side);++hits;++exercised;}
                    NiVector3 meleeContact;
                    auto strike=CaptureMelee(&f.ref,p.position,contact,p.position,130,meleeContact);
                    if(strike.refID){
                        assert(strike.side==side);++melee;++meleeHits;
                        auto delta=sub(meleeContact,p.position);float actual=sqrtf(dot(delta,delta));
                        assert(actual<=130.05f);
                        if(actual>.5f)assert(!CaptureMelee(&f.ref,p.position,contact,p.position,actual-.5f,meleeContact).refID);
                    }
                }
                if(hits<=10||melee<=10)fprintf(stderr,"profile %X side %u: %u shots, %u melee\n",profile.profileLow,side,hits,melee);
                assert(hits>10&&melee>10);
                if(profile.profileLow!=0xB17)continue;
                unsigned contactHits=0;
                for(auto t:triangles){
                    if(t.profile!=profile.profileLow||t.side!=side)continue;
                    auto a=add(node->LocalTranslate(),rotate(node->LocalRotate(),t.a));
                    auto b=add(node->LocalTranslate(),rotate(node->LocalRotate(),t.b));
                    auto c=add(node->LocalTranslate(),rotate(node->LocalRotate(),t.c));
                    auto point=mul(add(add(a,b),c),1.f/3);
                    for(float drop:{0.f,.15f}){
                        NiVector3 direction{-1,0,-drop},normal{shellPlane[0],shellPlane[1],shellPlane[2]};
                        float distance=-(dot(normal,point)+shellPlane[3])/dot(normal,direction);
                        auto local=add(point,mul(direction,distance));
                        if(distance<=0||local.z<shellBottom+.01f)continue;
                        auto contact=add(f.root.WorldTranslate(),rotate(f.root.WorldRotate(),local));
                        Projectile p;p.position=add(f.root.WorldTranslate(),rotate(f.root.WorldRotate(),sub(point,mul(direction,120))));
                        p.vector104=rotate(f.root.WorldRotate(),direction);
                        BonnetDamage::ShotRay ray;
                        assert(BonnetDamage::MakeShotRay(&p.position.x,&contact.x,&p.vector104.x,ray));
                        float picked;
                        if(!pick(node,{ray.origin[0],ray.origin[1],ray.origin[2]},
                            {ray.direction[0],ray.direction[1],ray.direction[2]},picked))continue;
                        assert(BonnetDamage::PanelInReach(picked,ray));
                        if(local.x<profile.parts[side].minimum[0]-16)++oldGateMisses;
                        auto shot=CaptureShot(&p,&f.ref,contact);
                        assert(shot.refID==f.ref.refID&&shot.side==side);
                        ++contactHits;++shellHits;
                    }
                }
                assert(contactHits>10);
                for(auto local:{NiVector3{204.5f,0,50},NiVector3{204.5f,88,34},NiVector3{0,0,34},NiVector3{-205,0,34}}){
                    auto contact=add(f.root.WorldTranslate(),rotate(f.root.WorldRotate(),local));
                    Projectile p;p.position=add(contact,rotate(f.root.WorldRotate(),{120,0,0}));
                    assert(!CaptureShot(&p,&f.ref,contact).refID);
                }
            }
        }
    }
    printf("fleet bumper picking PASS (%u gunfire hits, %u melee hits, 3 headings, 2 slopes, intact/loose)\n",exercised,meleeHits);
    assert(oldGateMisses>100);
    printf("Death Car collision-shell picking PASS (%u hits, %u rejected by old gate)\n",shellHits,oldGateMisses);
    {
        //recorded native terrain impacts; heading inferred from logged local contacts and wheel positions
        Fixture f(100,0xB17);current=&f;Reset();Apply(&f.ref);
        f.root.WorldTranslate()={66050,116852,-192};
        float yaw=-1.62f,cy=cosf(yaw),sy=sinf(yaw);
        float values[9]={cy,-sy,0,sy,cy,0,0,0,1};memcpy(f.root.WorldRotate().cr,values,sizeof(values));
        struct Recorded {NiVector3 origin,contact;bool hit;};
        Recorded shots[]={
            {{65988,116596,-112},{66061,116670,-192},false},
            {{65966,116601,-129},{66061,116671,-192},true},
            {{65894,116500,-95},{66086,116707,-192},true},
            {{65876,116507,-118},{66085,116707,-192},true},
            {{65901,116486,-94},{66145,116691,-192},true},
            {{65887,116494,-114},{66147,116692,-192},true},
            {{66063,116543,-111},{66063,116671,-192},true},
            {{66083,116549,-109},{66036,116676,-192},true},
            {{66222,116555,-96},{65981,116669,-192},true},
        };
        unsigned admitted=0;
        for(auto logged:shots){
            Projectile p;p.position=logged.origin;
            auto shot=CaptureShot(&p,nullptr,logged.contact);
            assert(bool(shot.refID)==logged.hit);
            if(logged.hit){
                assert(shot.refID==100);++admitted;
                //an obstruction before the strip must shield it
                auto blocked=add(p.position,mul(sub(logged.contact,p.position),.1f));
                assert(!CaptureShot(&p,nullptr,blocked).refID);
            }
        }
        assert(admitted==8);
        Projectile p;p.position=shots[1].origin;
        p.sourceWeap=nullptr;assert(!CaptureShot(&p,nullptr,shots[1].contact).refID);p.sourceWeap=&p;
        p.hasImpacted=true;assert(!CaptureShot(&p,nullptr,shots[1].contact).refID);p.hasImpacted=false;
        p.impactDataList.empty=false;assert(!CaptureShot(&p,nullptr,shots[1].contact).refID);p.impactDataList.empty=true;
        f.ref.disabled=true;assert(!CaptureShot(&p,nullptr,shots[1].contact).refID);f.ref.disabled=false;
        f.ref.enabled=false;assert(!CaptureShot(&p,nullptr,shots[1].contact).refID);f.ref.enabled=true;
        f.front.SetHidden(true);assert(!CaptureShot(&p,nullptr,shots[1].contact).refID);f.front.SetHidden(false);
        f.ref.root=nullptr;assert(!CaptureShot(&p,nullptr,shots[1].contact).refID);f.ref.root=&f.root;
        f.ref.profile=0xAFE;assert(!CaptureShot(&p,nullptr,shots[1].contact).refID);f.ref.profile=0xB17;
        auto shot=CaptureShot(&p,nullptr,shots[1].contact);assert(shot.refID);
        Reset();ApplyShot(shot);assert(!Find(100,0xB17));
        printf("recorded terrain paths PASS (%u mesh hits; first obstruction, effects, stale state and misses rejected)\n",admitted);
    }
}
'''.replace('TRIANGLES',',\n'.join(triangles)).replace('SHELL_PLANE',','.join(f'{v:.9f}f' for v in front_plane)).replace('SHELL_BOTTOM',f'{shell_bottom:.9f}f')
    if args.baseline:
        before=subprocess.check_output(['git','show',f'{args.baseline}:drivables/Bumpers.cpp'],cwd=ROOT,text=True)
        harness=(ROOT/'tests/BumpersHarness.cpp').read_text().replace('#include "../drivables/Bumpers.cpp"',before)
        code=code.replace('#include "tests/BumpersHarness.cpp"',harness)
    with tempfile.TemporaryDirectory(prefix='bumper-picking-') as tmp:
        path=Path(tmp)/'mesh.cpp';path.write_text(code)
        flags=['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'] if args.sanitize else ['-O2']
        exe=Path(tmp)/'mesh'
        subprocess.run(['g++','-std=c++17','-Wno-multichar',*flags,'-I',str(ROOT),'-I',str(ROOT/'drivables'),str(path),str(ROOT/'drivables/VehicleAddonParts.cpp'),str(ROOT/'tests/VehicleAddonPartsLegacyFixtures.cpp'),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
