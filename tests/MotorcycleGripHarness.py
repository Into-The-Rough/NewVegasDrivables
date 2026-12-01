"""Check limb ownership and steering response; not a live animation/render simulation."""
from pathlib import Path
import argparse
import configparser
import subprocess
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from author_motorcycle_grips import load, find, parent, matrix, rider_pose, check, TARGET, AXIS, SKELETON
import author_motorcycle_grips as authored

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--bike', choices=('motorcycle', 'shuriken', 'scrambler'), default='motorcycle')
args = parser.parse_args()
if args.bike != 'motorcycle':
    config = configparser.ConfigParser(interpolation=None)
    config.read(ROOT / 'config/NewVegasDrivables.ini')
    section = config['Vehicle52' if args.bike == 'shuriken' else 'Vehicle53']
    TARGET = ROOT / f'mod/meshes/drivables/{args.bike}/{args.bike}_onebody.nif'
    authored.POSE = ROOT / f'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_Drv{args.bike.title()}Rider.kf'
    authored.SEAT = np.array([0, section.getfloat('fRiderFwdOffset'), section.getfloat('fRiderZOffset')])

work = ROOT/'build/motorcycle_grips'/args.bike
work.mkdir(parents=True, exist_ok=True)
source = (ROOT/'drivables/RiderAnim.cpp').read_text()

def extract(start, end):
    a = source.index(start)
    return source[a:source.index(end, a)]

#native scene contracts: column-vector affine composition, local-to-parent bones,
#and downward transform publication without advancing animation controllers.
stub = r'''
#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <vector>
#include "dynamics/RiderIK.h"
#include "dynamics/CycleContact.h"
#include "dynamics/DynamicsCore.h"
#define __thiscall
using UInt8=unsigned char;
using UInt32=unsigned;
struct NiVector3 {float x,y,z; NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}};
struct NiMatrix33 {float cr[3][3]; operator const float*() const{return &cr[0][0];}};
struct Transform {NiMatrix33 rotate={1,0,0,0,1,0,0,0,1}; NiVector3 translate;};
void Multiply(NiMatrix33* a,NiMatrix33* out,NiMatrix33* b){
 NiMatrix33 r={};for(int i=0;i<3;i++)for(int j=0;j<3;j++)for(int k=0;k<3;k++)r.cr[i][j]+=a->cr[i][k]*b->cr[k][j];*out=r;
}
const uintptr_t kAddr_MatrixMultiply=reinterpret_cast<uintptr_t>(&Multiply);
NiVector3 Rotate(const NiMatrix33& m,NiVector3 v){return {
 m.cr[0][0]*v.x+m.cr[0][1]*v.y+m.cr[0][2]*v.z,
 m.cr[1][0]*v.x+m.cr[1][1]*v.y+m.cr[1][2]*v.z,
 m.cr[2][0]*v.x+m.cr[2][1]*v.y+m.cr[2][2]*v.z};}
NiMatrix33 Inverse(NiMatrix33 m){NiMatrix33 r;for(int i=0;i<3;i++)for(int j=0;j<3;j++)r.cr[i][j]=m.cr[j][i];return r;}
struct NiAVObject {
 NiAVObject* m_parent=nullptr;std::vector<NiAVObject*> children;
 Transform m_transformLocal,m_transformWorld;
 NiMatrix33& LocalRotate(){return m_transformLocal.rotate;}
 NiVector3& LocalTranslate(){return m_transformLocal.translate;}
 NiMatrix33& WorldRotate(){return m_transformWorld.rotate;}
 NiVector3& WorldTranslate(){return m_transformWorld.translate;}
};
using NiNode=NiAVObject;
void UpdateSceneObject(UInt8* ptr){
 auto n=reinterpret_cast<NiAVObject*>(ptr);if(!n)return;
 if(auto p=n->m_parent){Multiply(&p->WorldRotate(),&n->WorldRotate(),&n->LocalRotate());auto v=Rotate(p->WorldRotate(),n->LocalTranslate());
 n->WorldTranslate()={p->WorldTranslate().x+v.x,p->WorldTranslate().y+v.y,p->WorldTranslate().z+v.z};}
 else n->m_transformWorld=n->m_transformLocal;
 for(auto c:n->children)UpdateSceneObject(reinterpret_cast<UInt8*>(c));
}
NiVector3 WorldDeltaToLocal(NiAVObject* parent,NiVector3 delta){return Rotate(Inverse(parent->WorldRotate()),delta);}
struct Actor {NiAVObject* root;bool dead=false;NiAVObject* GetRefNiNode(){return root;}bool GetDead(){return dead;}};
bool IsPlayerRider(Actor*){return true;}
namespace HorseGunPose {bool owned=false;bool OwnsRightArm(){return owned;}}
void Log(const char*,...){}
unsigned s_riderPoseFrame=0;
constexpr UInt32 kMotorcycleArmBones=4;
struct BicycleRider {
 struct Nodes {NiAVObject *spine,*upperArmL,*forearmL,*handL,*upperArmR,*forearmR,*handR,*clavicleL,*clavicleR;} nodes;
 NiAVObject *nodesRoot,*gripL,*gripR;
 bool bodyIdleActive=true,gripPoseLogged=false;
 unsigned gripArmCount=0;
 float stuntPitch=0;bool stuntSpineOwned=false;
 NiMatrix33 stuntSpineBase,stuntSpineWritten;
 NiMatrix33 rotation,gripBase[8],gripWritten[8];
 NiVector3 world;
 NiAVObject *legSceneRoot=nullptr;
 NiAVObject *motorcycleNonAccum=nullptr,*visualPivot=nullptr;
 struct Legs {NiAVObject *pelvis,*thighL,*thighR,*calfL,*calfR,*footL,*footR,*toeL,*toeR;} legNodes;
 unsigned poseDiagFrame=0;
};
void ClaimRiderBone(BicycleRider&,NiAVObject*){}
void CommitRiderBone(BicycleRider&,NiAVObject*){}
bool ResolveBicycleLegNodes(BicycleRider&,NiNode*){return true;}
bool ResolveBicycleRiderNodes(BicycleRider&,NiNode*){return true;}
void TraceMotorcycleAnimation(BicycleRider&,Actor*){}
'''
code = stub + extract('\tstatic NiVector3 VectorSub(', '\tstatic bool BicycleRiderNodesReady(')
code += extract('\tstatic RiderIK::Vec3 ToIK(', '\tstatic float SolveBicycleRiderArm(')
code += extract('\tstatic void RestoreMotorcycleGrip(', '\tbool NeutralizeBicycleRiderVisual(')
code += extract('\tconstexpr float kMotorcycleStuntBack', '\tstatic void TraceBicycleShoulders(')
code += extract('\tstatic float SolveBicycleRiderLeg(', '\tstatic void ApplyRiderWorldDelta(')

model = load(TARGET)
if args.bike == 'motorcycle':
    check(model)
skeleton = load(SKELETON).roots[0]
assert parent(skeleton, find(skeleton, b'Bip01 Spine')) is parent(skeleton, find(skeleton, b'Bip01 Pelvis'))
root = model.roots[0]
pose = rider_pose(root)
steer = find(root, b'SteerFL')
rest = steer.get_transform()
names = ['Bip01 Spine'] + ['Bip01 '+s+' '+b for s in ('L','R') for b in ('UpperArm','Forearm','Hand')]
names += ['Bip01 Pelvis'] + ['Bip01 '+s+' '+b for s in ('L','R') for b in ('Thigh','Calf','Foot','Toe0')]
names += ['Bip01 L Clavicle','Bip01 R Clavicle']

def turn(axis, angle):
    c,s=np.cos(angle),np.sin(angle)
    if axis==0:return np.array([[1,0,0],[0,c,-s],[0,s,c]])
    if axis==1:return np.array([[c,0,s],[0,1,0],[-s,0,c]])
    return np.array([[c,-s,0],[s,c,0],[0,0,1]])

fixtures=[]
angles=sorted(set(range(-36,37)) | {-0.01,0.01})
for degrees in angles:
    z=turn(2,np.deg2rad(degrees))
    for row in range(3):
        for col in range(3):setattr(steer.rotation,f'm_{row+1}{col+1}',float(z[col,row]))
    targets=[matrix(find(root,('BicycleGrip'+s).encode()),root) for s in ('L','R')]
    for yaw,pitch,roll in ((0,0,0),(1.8,.4,-.65),(-2.2,-.4,.65),(1.2,-.49,-.163),(-1.2,-.49,.163),(1.2,.437,-.098),(-1.2,.437,.098)):
        rotation=turn(2,yaw)@turn(1,pitch)@turn(0,roll)
        world=np.eye(4);world[:3,:3]=rotation;world[:3,3]=[100,-200,30]
        bones=[world@pose(n) for n in names]
        grips=[world@t for t in targets]
        rider_rotation=rotation@matrix(find(root,b'RotControl'),root)[:3,:3]@AXIS
        values=[float(degrees),*rider_rotation.flatten()]
        for m in bones+grips:values.extend(m[:3,:3].flatten());values.extend(m[:3,3])
        fixtures.append('{'+','.join(f'{x:.9e}f' for x in values)+'}')
steer.set_transform(rest)
code+='\nstatic float cases[][250]={\n'+',\n'.join(fixtures)+'\n};\n'
code += 'static constexpr bool strictNominal = ' + ('false' if args.bike == 'motorcycle' else 'true') + ';\n'
code+=r'''
float Distance(NiVector3 a,NiVector3 b){return VectorLength(VectorSub(a,b));}
void SetWorld(NiAVObject& n,const float* values,NiAVObject* parent){
 n.m_parent=parent;NiMatrix33 world;memcpy(&world,values,9*sizeof(float));NiVector3 point={values[9],values[10],values[11]};
 if(parent){parent->children.push_back(&n);auto inv=Inverse(parent->WorldRotate());Multiply(&inv,&n.LocalRotate(),&world);
 n.LocalTranslate()=Rotate(inv,VectorSub(point,parent->WorldTranslate()));}
 else {n.LocalRotate()=world;n.LocalTranslate()=point;}
 UpdateSceneObject(reinterpret_cast<UInt8*>(&n));
}
bool Same(const Transform& a,const Transform& b){
 if(Distance(a.translate,b.translate)>.001f)return false;
 for(int i=0;i<9;++i)if(fabsf(((const float*)&a.rotate)[i]-((const float*)&b.rotate)[i])>.001f)return false;
 return true;
}
int main(){
 float worst=0,nominalWorst=0,nominalBend=180;unsigned contacts=0,steered=0,casesRun=0;
 for(float nativeHeight:{43.f,60.f,74.2f})for(auto& row:cases){
  NiAVObject scene,bones[18],grips[2],pelCont,spnCont;Actor actor{&scene};
  pelCont.m_parent=spnCont.m_parent=&scene;scene.children={&pelCont,&spnCont};
  UpdateSceneObject((UInt8*)&scene);
  SetWorld(bones[7],row+94,&pelCont);
  SetWorld(bones[0],row+10,&spnCont);
  for(int side=0;side<2;++side)SetWorld(bones[16+side],row+202+side*12,&bones[0]);
  for(int i=1;i<7;++i)SetWorld(bones[i],row+10+i*12,(i==1||i==4) ? &bones[16+(i-1)/3] : &bones[i-1]);
  for(int i=8;i<16;++i)SetWorld(bones[i],row+10+i*12,(i==8||i==12) ? &bones[7] : &bones[i-1]);
  for(int i=0;i<2;++i)SetWorld(grips[i],row+226+i*12,nullptr);
  scene.LocalTranslate().z=nativeHeight-74.2f;UpdateSceneObject((UInt8*)&scene);
  BicycleRider r;r.nodes={&bones[0],&bones[1],&bones[2],&bones[3],&bones[4],&bones[5],&bones[6],&bones[16],&bones[17]};
  r.nodesRoot=r.legSceneRoot=&scene;r.gripL=&grips[0];r.gripR=&grips[1];memcpy(&r.rotation,row+1,9*sizeof(float));
  r.legNodes={&bones[7],&bones[8],&bones[12],&bones[9],&bones[13],&bones[10],&bones[14],&bones[11],&bones[15]};
  Transform base[18],world[18];for(int i=0;i<18;++i){base[i]=bones[i].m_transformLocal;world[i]=bones[i].m_transformWorld;}
  auto rootBefore=scene.m_transformLocal;
  //only contact rotations may change; no pelvis, spine, controller or bone translation writes
  for(int repeat=0;repeat<=100;++repeat){
   ++s_riderPoseFrame;
   ApplyMotorcycleGripPose(r,&actor);
   for(int i:{0,7,8,9,10,11,12,13,14,15})assert(Same(world[i],bones[i].m_transformWorld));
   for(int i=0;i<18;++i)assert(!memcmp(&base[i].translate,&bones[i].LocalTranslate(),sizeof(NiVector3)));
   assert(Same(rootBefore,scene.m_transformLocal));
   for(int side=0;side<2;++side){int i=1+side*3;
    float length=Distance(world[i].translate,world[i+1].translate)+Distance(world[i+1].translate,world[i+2].translate);
    assert(fabsf(Distance(bones[i].WorldTranslate(),bones[i+1].WorldTranslate())-Distance(world[i].translate,world[i+1].translate))<.001f);
    assert(fabsf(Distance(bones[i+1].WorldTranslate(),bones[i+2].WorldTranslate())-Distance(world[i+1].translate,world[i+2].translate))<.001f);
    float distance=Distance(world[16+side].translate,grips[side].WorldTranslate());
    length+=Distance(world[16+side].translate,world[i].translate);
    float miss=Distance(bones[i+2].WorldTranslate(),grips[side].WorldTranslate());worst=fmaxf(worst,miss);
    if(nativeHeight==74.2f && fabsf(row[0])<=30 && repeat==0){
     nominalWorst=fmaxf(nominalWorst,miss);
     auto a=VectorSub(bones[i].WorldTranslate(),bones[i+1].WorldTranslate());
     auto b=VectorSub(bones[i+2].WorldTranslate(),bones[i+1].WorldTranslate());
     float cosine=VectorDot(a,b)/(VectorLength(a)*VectorLength(b));
     nominalBend=fminf(nominalBend,acosf(fmaxf(-1,fminf(1,cosine)))*57.2957795f);
    }
    //an unreachable bar may miss; translating the torso or stretching an arm is forbidden
    assert(miss<fmaxf(0,distance-length)+2*RiderIK::kReachPad+.005f);
    if(distance<length-2*RiderIK::kReachPad){assert(miss<.002f);if(repeat==0)++contacts;}
   }
   RestoreMotorcycleGrip(r,&actor);
   for(int i=0;i<18;++i)assert(Same(world[i],bones[i].m_transformWorld)&&!memcmp(&base[i],&bones[i].m_transformLocal,sizeof(Transform)));
  }

  for(float pitch:{-.08726646f,.1047198f}){
   r.stuntPitch=pitch;
   ApplyMotorcycleGripPose(r,&actor);
   assert(r.stuntSpineOwned);
   auto written=bones[0].LocalRotate();
   NiMatrix33 delta,inverse=Inverse(world[0].rotate);Multiply(&bones[0].WorldRotate(),&delta,&inverse);
   NiVector3 up={r.rotation.cr[0][2],r.rotation.cr[1][2],r.rotation.cr[2][2]};
   NiVector3 fwd={r.rotation.cr[0][1],r.rotation.cr[1][1],r.rotation.cr[2][1]};
   auto tilted=Rotate(delta,up);
   assert((tilted.x*fwd.x+tilted.y*fwd.y+tilted.z*fwd.z)*pitch<0);
   for(int i=7;i<16;++i)assert(Same(world[i],bones[i].m_transformWorld));
   for(int i=0;i<18;++i)assert(!memcmp(&base[i].translate,&bones[i].LocalTranslate(),sizeof(NiVector3)));
   for(int side=0;side<2;side++){
    int i=1+side*3;
    float reach=Distance(bones[i].WorldTranslate(),bones[i+1].WorldTranslate())+Distance(bones[i+1].WorldTranslate(),bones[i+2].WorldTranslate());
    if(Distance(bones[i].WorldTranslate(),grips[side].WorldTranslate())<reach-2*RiderIK::kReachPad)
     assert(Distance(bones[i+2].WorldTranslate(),grips[side].WorldTranslate())<.003f);
   }
   for(int i=0;i<8;i++){
    ++s_riderPoseFrame;ApplyMotorcycleGripPose(r,&actor);
    for(int j=0;j<9;j++)assert(fabsf((&written.cr[0][0])[j]-(&bones[0].LocalRotate().cr[0][0])[j])<.00001f);
   }
   RestoreMotorcycleGrip(r,&actor);
   for(int i=0;i<18;++i)assert(Same(world[i],bones[i].m_transformWorld)&&!memcmp(&base[i],&bones[i].m_transformLocal,sizeof(Transform)));
   ApplyMotorcycleGripPose(r,&actor);bones[0].LocalRotate().cr[0][0]=.123f;
   RestoreMotorcycleGrip(r,&actor);assert(bones[0].LocalRotate().cr[0][0]==.123f);
   bones[0].m_transformLocal=base[0];UpdateSceneObject((UInt8*)&bones[0]);
  }
  r.stuntPitch=0;
  //change targets on the same actor without a native animation rewrite or external cleanup
  ApplyMotorcycleGripPose(r,&actor);auto beforeL=bones[3].WorldTranslate(),beforeR=bones[6].WorldTranslate();
  NiVector3 targets[2]={grips[0].LocalTranslate(),grips[1].LocalTranslate()};
  grips[0].LocalTranslate().y+=4;grips[1].LocalTranslate().y-=4;
  for(auto& g:grips)UpdateSceneObject((UInt8*)&g);
  ApplyMotorcycleGripPose(r,&actor);
  assert(Distance(beforeL,bones[3].WorldTranslate())>.01f&&Distance(beforeR,bones[6].WorldTranslate())>.01f);++steered;
  RestoreMotorcycleGrip(r,&actor);
  for(int i=0;i<2;++i){grips[i].LocalTranslate()=targets[i];UpdateSceneObject((UInt8*)&grips[i]);}
  r.stuntPitch=.1047198f;ApplyMotorcycleGripPose(r,&actor);assert(r.stuntSpineOwned);
  r.bodyIdleActive=false;assert(!ApplyMotorcycleGripPose(r,&actor));r.bodyIdleActive=true;
  assert(!r.stuntSpineOwned && Same(world[0],bones[0].m_transformWorld));
  ApplyMotorcycleGripPose(r,&actor);actor.dead=true;assert(!ApplyMotorcycleGripPose(r,&actor));actor.dead=false;
  assert(!r.stuntSpineOwned && Same(world[0],bones[0].m_transformWorld));
  HorseGunPose::owned=true;ApplyMotorcycleGripPose(r,&actor);assert(r.gripArmCount==4);
  assert(!r.stuntSpineOwned && Same(world[0],bones[0].m_transformWorld));
  for(int i:{4,5,6,17})assert(!memcmp(&base[i],&bones[i].m_transformLocal,sizeof(Transform)));
  RestoreMotorcycleGrip(r,&actor);HorseGunPose::owned=false;r.stuntPitch=0;
  ApplyMotorcycleGripPose(r,&actor);bones[3].LocalRotate().cr[0][0]=.123f;
  RestoreMotorcycleGrip(r,&actor);assert(bones[3].LocalRotate().cr[0][0]==.123f);
  r.stuntSpineOwned=true;r.nodes.spine=reinterpret_cast<NiAVObject*>(1);r.gripArmCount=8;r.nodes.upperArmL=reinterpret_cast<NiAVObject*>(1);actor.root=nullptr;
  RestoreMotorcycleGrip(r,&actor);assert(!r.gripArmCount && !r.stuntSpineOwned);
  NiAVObject replacement;actor.root=&replacement;r.gripArmCount=8;RestoreMotorcycleGrip(r,&actor);assert(!r.gripArmCount && !r.stuntSpineOwned);
  ++casesRun;
 }
 assert(contacts>0&&steered==casesRun);
 if(strictNominal)assert(nominalWorst<.1f && nominalBend>75);
 printf("limb ownership PASS: %u cases, 101 cleanup cycles, %u reachable wrist contacts, %u bilateral target changes; max unreachable bar miss %.3f\n",casesRun,contacts,steered,worst);
 printf("authored seat through +/-30 steering: max wrist miss %.3f, min elbow angle %.1f\n",nominalWorst,nominalBend);
}

'''
cpp=work/'grip.cpp'
cpp.write_text(code)
for name,flags in [('grip',['-O2']),('grip_san',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'])]:
    exe=work/name
    subprocess.run(['g++','-std=c++17','-I'+str(ROOT),*flags,str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
