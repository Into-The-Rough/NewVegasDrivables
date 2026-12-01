"""Exercise production tyre support/placement against the actual mesh vertices."""
from pathlib import Path
import ctypes as C
import itertools
import subprocess
import sys
import numpy as np

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
import author_motorcycle_contact as asset
from author_motorcycle_mudguard import find,parent,points,load,TARGET
work=root/'build/motorcycle_contact_fix';work.mkdir(parents=True,exist_ok=True)
module=(root/'drivables/MotorcycleContact.cpp').read_text()
support=module[module.index('\tbool Support('):module.index('\n\tvoid Smoke(')]
smoke=module[module.index('\tvoid Smoke('):module.rfind('\n}')]
source=(root/'Drivables.cpp').read_text()
placement=(root/'drivables/WheelPose.cpp').read_text()
pose_start=placement.index('\tbool Contacts(')
pose=placement[pose_start:placement.index('\n\t}\n',pose_start)+4]
#reuse the existing mesh fixture, binding the extracted function's explicit inputs
pose+='\nbool PoseMotorcycleContacts(TESObjectREFR* v,TESObjectREFR* i,UInt32 f,SuspensionWheelVisualFrame& frame){return Contacts(state,s_cfg,state.motorcyclePitch,{s_airborne,s_rollover,s_hkRollover.active,s_hkFrame.upDot},v,i,f,frame);}'
stub=r'''
#include <cmath>
#include <cfloat>
#include <algorithm>
#include "dynamics/MotorcyclePitch.h"
using UInt32=unsigned;using UInt8=unsigned char;
struct NiVector3{float x=0,y=0,z=0;};
struct NiAVObject;
struct Matrix{float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct Transform{Matrix rotate;NiVector3 translate;float scale=1;};
struct NiFixedString{static NiFixedString Intern(const char*){return {};}};
struct NiFloatsExtraData{unsigned vtable=1;unsigned count=0;float*data=nullptr;};
constexpr unsigned kVtbl_NiFloatsExtraData=1;
constexpr unsigned kVtbl_NiParticleSystem=2,kVtbl_NiPSysEmitterCtlr=3,kVtbl_NiFloatInterpolator=4,kVtbl_NiPSysEmitterInitialRadiusCtlr=5;
struct NiInterpolator{unsigned type=4;};
struct NiFloatInterpolator:NiInterpolator{float value=0;void*data=nullptr;};
struct NiTimeController{unsigned type=3;NiTimeController*nextCtrl=nullptr;void*target=nullptr;NiInterpolator*interpolator=nullptr;NiInterpolator*GetInterpolator(unsigned){return interpolator;}};
using NiInterpController=NiTimeController;
struct NiAVObject {
 unsigned type=0;NiTimeController*m_controller=nullptr;
 NiAVObject *m_parent=nullptr,*marker=nullptr;NiFloatsExtraData*extra=nullptr;
 NiFloatsExtraData**m_extraDataList=nullptr;unsigned m_extraDataListLen=1;
 Transform m_transformWorld,m_transformLocal;float rest=0,previous=0;
 NiAVObject* GetObjectByName(NiFixedString*){return marker;}
 NiFloatsExtraData* GetExtraData(unsigned){return extra;}
 NiVector3& LocalTranslate(){return m_transformLocal.translate;}
 NiVector3& WorldTranslate(){return m_transformWorld.translate;}
};
struct TESObjectREFR{};
struct SuspensionWheelVisualFrame{UInt8*node[4]={};bool hit[4]={};float support[4]={},appliedTravel[4]={};};
struct GroundContactTrace{bool valid=false;NiVector3 normal;};
struct Config{bool motorcycle=true;float wheelieMax=.4886922f,travelF=10,travelR=7.5f,wheelTravelUpF=10,wheelTravelUpR=7.5f;}s_cfg;
struct State{MotorcyclePitch::ForkPose motorcycleFork;MotorcyclePitch::State motorcyclePitch;unsigned motorcycleTyreMeasured=0;bool motorcycleRearContactValid=false;NiVector3 motorcycleRearContact;float motorcycleTyreGap[2]={},motorcycleTyreResidual[2]={};}state,*s_cur=&state;
bool s_airborne=false,s_rollover=false,hit=true;
struct{bool active=false;}s_hkRollover;
struct{float upDot=1;}s_hkFrame;
bool HkActive(){return true;}
const char*kWheelNames6[]={"WheelFL","WheelFR","WheelRL","WheelRR"};
float RestZ(UInt8*w,const char*){return ((NiAVObject*)w)->rest;}
struct ContactMode {bool airborne,rollover,havokRollover;float upDot;};
float SuspensionRenderDroopLimit(const Config&,unsigned){return -1;}
namespace PuncturedTyre{float CurrentDrop(NiAVObject*){return 0;}}
namespace DrivingDynamics{float Clamp(float x,float a,float b){return std::max(a,std::min(b,x));}}
float slopeX=0,slopeY=0,floorZ=0;
bool ProbeVisualWheelSupport(float x,float y,float,unsigned,float*z,TESObjectREFR*,TESObjectREFR*,GroundContactTrace*t){
 *z=slopeX*x+slopeY*y+floorZ;t->normal={-slopeX,-slopeY,1};t->valid=hit;return hit;
}
void UpdateSceneObject(UInt8*p){
 auto*w=(NiAVObject*)p;float delta=w->LocalTranslate().z-w->previous;w->previous=w->LocalTranslate().z;
 auto&t=w->m_parent->m_transformWorld;auto&r=t.rotate.cr;
 w->WorldTranslate().x+=delta*t.scale*r[0][2];w->WorldTranslate().y+=delta*t.scale*r[1][2];w->WorldTranslate().z+=delta*t.scale*r[2][2];
}
'''
wrapper=r'''
unsigned touches=0;float touchAngle=0;
extern "C" unsigned touchdownCount(){return touches;}
extern "C" float touchdownAngle(){return touchAngle;}

//the timer wheelie curve scripts the angle, MotorcyclePitchHarness covers the pitch body
float scriptLift=0,scriptPreload=0;
extern "C" float tick(float dt,bool held){
 float poseDt=dt;
 if(held){float prepare=std::min(std::max((1-scriptPreload)*.12f,0.f),dt);scriptPreload=std::min(scriptPreload+prepare/.12f,1.f);poseDt-=prepare;}
 else scriptPreload=std::max(scriptPreload-dt/.22f,0.f);
 scriptLift=std::min(std::max(scriptLift+poseDt*(held?1/.85f:-1/.4f),0.f),1.f);
 float pull=scriptLift*std::sqrt(scriptLift);
 state.motorcyclePitch.angle=pull*pull*(3-2*pull)*s_cfg.wheelieMax;
 return MotorcyclePitch::Angle(state.motorcyclePitch);
}
extern "C" void maximum(float value){s_cfg.wheelieMax=value;}
extern "C" bool forkValid(){return state.motorcycleFork.valid;}
extern "C" void pitch(float angle){state.motorcyclePitch.angle=angle;state.motorcyclePitch.landing={};}

extern "C" void solve(float*hull,unsigned count,float*world,float*par,float local,float rest,float sx,float sy,float fz,unsigned wheelIndex,unsigned gates,float*out){
 if(!(gates&256)){state={};touches=0;touchAngle=0;scriptLift=scriptPreload=0;}s_cfg.motorcycle=!(gates&1);s_airborne=gates&2;s_rollover=gates&4;hit=!(gates&8);
 if(gates&64)state.motorcyclePitch.angle=s_cfg.wheelieMax;
 if(gates&128)state.motorcyclePitch.angle=-MotorcyclePitch::kStoppieCap;
 slopeX=sx;slopeY=sy;floorZ=fz;
 static NiAVObject wheel,parents[2],marker;auto&parent=parents[(gates&512)!=0];
 wheel={};parent={};marker={};NiFloatsExtraData extra{1,count,hull};NiFloatsExtraData* payload=&extra;
 wheel.marker=&marker;marker.m_parent=&wheel;marker.extra=&extra;marker.m_extraDataList=&payload;wheel.m_parent=&parent;
 for(unsigned i=0;i<9;++i){(&wheel.m_transformWorld.rotate.cr[0][0])[i]=world[i];(&parent.m_transformWorld.rotate.cr[0][0])[i]=par[i];}
 wheel.WorldTranslate()={world[9],world[10],world[11]};wheel.m_transformWorld.scale=world[12];parent.m_transformWorld.scale=par[12];
 wheel.LocalTranslate().z=wheel.previous=local;wheel.rest=rest;
 SuspensionWheelVisualFrame frame;frame.node[wheelIndex]=(gates&1024)?nullptr:(UInt8*)&wheel;frame.hit[wheelIndex]=!(gates&16);frame.support[wheelIndex]=gates&32?.2f:1;
 if(PoseMotorcycleContacts(nullptr,nullptr,0,frame)){++touches;touchAngle=MotorcyclePitch::Angle(state.motorcyclePitch);}
 out[0]=wheel.LocalTranslate().z;out[1]=wheel.WorldTranslate().x;out[2]=wheel.WorldTranslate().y;out[3]=wheel.WorldTranslate().z;
 out[4]=state.motorcycleTyreGap[wheelIndex/2];out[5]=state.motorcycleTyreResidual[wheelIndex/2];out[6]=state.motorcycleRearContactValid;
}
'''
smoke_test=r"""
extern "C" int smokeTest(){
 NiAVObject root,source,particle,parent;NiFloatInterpolator rate,other,radius;NiTimeController controller,radiusController;
 root.marker=&source;source.marker=&particle;source.m_parent=&parent;particle.type=kVtbl_NiParticleSystem;
 particle.m_controller=&controller;controller.target=&particle;controller.interpolator=&rate;
 radiusController.type=kVtbl_NiPSysEmitterInitialRadiusCtlr;radiusController.target=&particle;
 radiusController.interpolator=&radius;controller.nextCtrl=&radiusController;
 NiVector3 contact{10,20,3};
 for(int i=0;i<=100;++i){MotorcycleContact::Smoke(&root,&contact,i*.01f,true);if(std::fabs(rate.value-(12+24*i*.01f))>.0001f||std::fabs(radius.value-24*(1+7*i*.01f))>.0001f||other.value!=0)return 1;}
 MotorcycleContact::Smoke(&root,&contact,10,true);if(rate.value!=36||radius.value!=192)return 2;
 MotorcycleContact::Smoke(&root,&contact,1,false);if(rate.value!=0||radius.value!=24)return 3;
 MotorcycleContact::Smoke(&root,nullptr,1,true);if(rate.value!=0)return 4;
 parent.m_transformWorld.scale=0;MotorcycleContact::Smoke(&root,&contact,1,true);if(rate.value!=0)return 5;
 parent.m_transformWorld.scale=1;MotorcycleContact::Smoke(&root,&contact,NAN,true);if(rate.value!=0)return 6;
 MotorcycleContact::Smoke(&root,&contact,-1,true);if(rate.value!=12||radius.value!=24)return 9;
 controller.nextCtrl=nullptr;MotorcycleContact::Smoke(&root,&contact,1,true);if(rate.value!=0)return 10;
 controller.nextCtrl=&radiusController;radiusController.type=0;
 MotorcycleContact::Smoke(&root,&contact,1,true);if(rate.value!=0)return 11;
 radiusController.type=kVtbl_NiPSysEmitterInitialRadiusCtlr;radiusController.target=&root;
 MotorcycleContact::Smoke(&root,&contact,1,true);if(rate.value!=0)return 12;
 radiusController.target=&particle;radius.data=&root;
 MotorcycleContact::Smoke(&root,&contact,1,true);if(rate.value!=0)return 13;
 radius.data=nullptr;
 NiAVObject wheel,marker;NiFloatsExtraData extra;NiFloatsExtraData*payload=&extra;
 wheel.marker=&marker;marker.m_parent=&wheel;marker.m_extraDataList=&payload;
 float data[3]={0,0,-1};extra.data=data;
 NiVector3 out;
 for(unsigned count:{0u,1u,2u,3073u,4096u}){extra.count=count;if(MotorcycleContact::Support(&wheel,{0,0,1},out))return 7;}
 extra.count=3;data[0]=NAN;if(MotorcycleContact::Support(&wheel,{0,0,1},out))return 8;
 return 0;
}
#ifdef STANDALONE
int main(){return smokeTest();}
#endif
"""
cpp=work/'contact.cpp';cpp.write_text(stub+'namespace MotorcycleContact{'+support+smoke+'}\n'+pose+wrapper+smoke_test)
lib=work/'contact.so'
subprocess.run(['g++','-std=c++17','-O2','-shared','-fPIC','-I',str(root),str(cpp),'-o',str(lib)],check=True)
library=C.CDLL(str(lib));assert library.smokeTest()==0;solve=library.solve
ptr=C.POINTER(C.c_float)
solve.argtypes=[ptr,C.c_uint,ptr,ptr,*([C.c_float]*5),C.c_uint,C.c_uint,ptr]
r=load(TARGET).roots[0];asset.validate(r)
def packed(matrix):
 scale=np.linalg.norm(matrix[0,:3]);return np.array([*(matrix[:3,:3]/scale).T.ravel(),*matrix[3,:3],scale],dtype=np.float32)
def rotation(x,y,z):
 from scipy.spatial.transform import Rotation
 a=np.eye(4);a[:3,:3]=Rotation.from_euler('xyz',[x,y,z],degrees=True).as_matrix().T;return a
checks=0;before=[];after=[];capped=0
for index,wn,sn in [(0,b'WheelFL',b'Moto_Wheel_Front_'),(2,b'WheelRL',b'Moto_Wheel_Rear_')]:
 w=find(r,wn);mesh=points(find(r,sn),w);v=np.c_[mesh,np.ones(len(mesh))]
 marker=find(w,asset.MARKER);extra,=marker.get_extra_datas();hull=np.array(list(extra.data),dtype=np.float32)
 rest=w.translation.z
 for spin,pitch,roll,lift,travel in itertools.product(range(0,360,45),[-6,0,6],[-37.25,-26.57,-12,0,12,26.57,37.25],[-3,0,3],[-4.7,.6,3.]):
  par=np.array(parent(r,w).get_transform(r).as_list())@rotation(roll,pitch,0);par[3,2]+=lift-.1
  local=rotation(0,spin,0);local[3,:3]=w.translation.as_list();local[3,2]+=travel+5.5
  world=local@par
  #road pitch follows the chassis pitch; roll remains a rider/body lean
  sx=-np.tan(np.radians(pitch));sy=0.;fz=0.
  result=np.zeros(7,dtype=np.float32)
  solve(hull.ctypes.data_as(ptr),len(hull),packed(world).ctypes.data_as(ptr),packed(par).ctypes.data_as(ptr),local[3,2],rest,sx,sy,fz,index,0,result.ctypes.data_as(ptr))
  raw=v@world;gap0=(raw[:,2]-sx*raw[:,0]-sy*raw[:,1]).min()/np.sqrt(1+sx*sx+sy*sy)
  world[3,:3]=result[1:4];actual=v@world
  gap=(actual[:,2]-sx*actual[:,0]-sy*actual[:,1]).min()/np.sqrt(1+sx*sx+sy*sy)
  assert abs(gap-result[5])<.002,(wn,gap,result)
  low=rest-(10 if index==0 else 7.5);high=rest+(10 if index==0 else 7.5)
  assert low-.001<=result[0]<=high+.001
  if low+.001<result[0]<high-.001:assert abs(gap)<.002;after.append(abs(gap))
  else:capped+=1
  if pitch==roll==lift==0 and travel==.6:before.append(gap0);assert abs(gap)<.002
  if index==2:assert bool(result[6])==(abs(gap)<.75)
  raised=np.zeros(7,dtype=np.float32)
  solve(hull.ctypes.data_as(ptr),len(hull),packed(local@par).ctypes.data_as(ptr),packed(par).ctypes.data_as(ptr),local[3,2],rest,sx,sy,fz,index,64,raised.ctypes.data_as(ptr))
  if index==0:assert raised[0]==np.float32(local[3,2])
  else:assert np.max(np.abs(raised-result))<.00001
  for gate in [1,2,4,8,16,32]:
   gated=np.zeros(7,dtype=np.float32)
   solve(hull.ctypes.data_as(ptr),len(hull),packed(local@par).ctypes.data_as(ptr),packed(par).ctypes.data_as(ptr),local[3,2],rest,sx,sy,fz,index,gate,gated.ctypes.data_as(ptr))
   assert gated[0]==np.float32(local[3,2]) and gated[6]==0
  checks+=1
wheelie_checks=0
for index,wn,sn in [(0,b'WheelFL',b'Moto_Wheel_Front_'),(2,b'WheelRL',b'Moto_Wheel_Rear_')]:
 w=find(r,wn);v=np.c_[points(find(r,sn),w),np.ones(len(points(find(r,sn),w)))]
 marker=find(w,asset.MARKER);extra,=marker.get_extra_datas();hull=np.array(list(extra.data),dtype=np.float32)
 rest=w.translation.z;base=np.array(parent(r,w).get_transform(r).as_list())
 for angle,roll,spin in itertools.product([7,14,28],[-9,0,9],range(0,360,45)):
  bank=rotation(roll,-angle,0);pivot=np.array([-50.,0,0,1])
  par=base@bank;par[3,:3]+=(pivot-pivot@bank)[:3]
  local=rotation(0,spin,0);local[3,:3]=w.translation.as_list()
  world=local@par;result=np.zeros(7,dtype=np.float32)
  solve(hull.ctypes.data_as(ptr),len(hull),packed(world).ctypes.data_as(ptr),packed(par).ctypes.data_as(ptr),local[3,2],rest,0,0,0,index,64,result.ctypes.data_as(ptr))
  if index==0:
   assert result[0]==np.float32(local[3,2])
   assert (v@world)[:,2].min()>3
  else:
   world[3,:3]=result[1:4]
   gap=(v@world)[:,2].min()
   assert abs(gap)<.002,(angle,roll,spin,gap,result)
   assert rest-7.5-.001<=result[0]<=rest+7.5+.001
  wheelie_checks+=1
print(f'PASS {wheelie_checks} wheelie mesh poses: front stays lifted, rear reaches ground within existing travel')
stoppie_checks=0
for index,wn,sn in [(0,b'WheelFL',b'Moto_Wheel_Front_'),(2,b'WheelRL',b'Moto_Wheel_Rear_')]:
 w=find(r,wn);v=np.c_[points(find(r,sn),w),np.ones(len(points(find(r,sn),w)))]
 marker=find(w,asset.MARKER);extra,=marker.get_extra_datas();hull=np.array(list(extra.data),dtype=np.float32)
 rest=w.translation.z;base=np.array(parent(r,w).get_transform(r).as_list())
 for angle,roll,spin in itertools.product([7,14,25],[-9,0,9],range(0,360,45)):
  bank=rotation(roll,angle,0);pivot=np.array([50.,0,0,1])
  par=base@bank;par[3,:3]+=(pivot-pivot@bank)[:3]
  local=rotation(0,spin,0);local[3,:3]=w.translation.as_list()
  world=local@par;result=np.zeros(7,dtype=np.float32)
  solve(hull.ctypes.data_as(ptr),len(hull),packed(world).ctypes.data_as(ptr),packed(par).ctypes.data_as(ptr),local[3,2],rest,0,0,0,index,128,result.ctypes.data_as(ptr))
  if index==2:
   assert result[0]==np.float32(local[3,2])
   assert (v@world)[:,2].min()>3
  else:
   world[3,:3]=result[1:4]
   gap=(v@world)[:,2].min()
   assert abs(gap)<.002,(angle,roll,spin,gap,result)
   assert rest-10-.001<=result[0]<=rest+10+.001
  stoppie_checks+=1
print(f'PASS {stoppie_checks} stoppie mesh poses: rear stays lifted, front reaches ground within existing travel')
print(f'PASS {checks} mesh poses; flat reported gap {min(before):.3f}..{max(before):.3f}, corrected max {max(after):.6f}; {capped} bounded travel cases; profile/air/roll/no-hit/support gates')

library.tick.argtypes=[C.c_float,C.c_bool];library.tick.restype=C.c_float
library.pitch.argtypes=[C.c_float]
library.forkValid.restype=C.c_bool
library.maximum.argtypes=[C.c_float];library.maximum(np.radians(22))
w=find(r,b'WheelFL');rest=w.translation.z
v=np.c_[points(find(r,b'Moto_Wheel_Front_'),w),np.ones(len(points(find(r,b'Moto_Wheel_Front_'),w)))]
marker=find(w,asset.MARKER);extra,=marker.get_extra_datas();hull=np.array(list(extra.data),dtype=np.float32)
base=np.array(parent(r,w).get_transform(r).as_list())
def front_pose(angle,travel=6.1,gates=256,pitch=0,roll=0,floor=0):
 bank=rotation(roll,-np.degrees(angle),0);pivot=np.array([-50.,0,0,1])
 par=base@bank;par[3,:3]+=(pivot-pivot@bank)[:3];par=par@rotation(0,pitch,0)
 local=np.eye(4);local[3,:3]=w.translation.as_list();local[3,2]+=travel
 world=local@par;result=np.zeros(7,dtype=np.float32)
 sx=-np.tan(np.radians(pitch))
 prior_touches=library.touchdownCount()
 solve(hull.ctypes.data_as(ptr),len(hull),packed(world).ctypes.data_as(ptr),packed(par).ctypes.data_as(ptr),local[3,2],rest,sx,0,floor,0,gates,result.ctypes.data_as(ptr))
 assert rest-10-.001<=result[0]<=rest+10+.001
 if library.touchdownCount()>prior_touches:
  world[3,:3]=result[1:4];actual=v@world
  gap=(actual[:,2]-sx*actual[:,0]-floor).min()/np.sqrt(1+sx*sx)
  assert abs(gap)<=.352,(gap,result)
  assert abs(gap-result[5])<.002
 return result
library.touchdownAngle.restype=C.c_float
max_step=0;sequences=0;landing_angles=[]
for hz,pitch,roll in itertools.product([30,60,144],[-6,0,6],[-9,0,9]):
 first=front_pose(0,gates=0,pitch=pitch,roll=roll);assert library.forkValid()
 previous=first[0];held_values=[]
 for frame in range(hz*4):
  angle=library.tick(1/hz,frame<hz*2)
  result=front_pose(angle,6.1+3*np.sin(frame*.7),pitch=pitch,roll=roll)
  step=abs(result[0]-previous);max_step=max(max_step,step)
  assert step<1.1,(hz,pitch,roll,frame,step,result,previous)
  if hz<=frame<hz*2:held_values.append(result[0]);assert library.touchdownCount()==0
  if library.touchdownCount():assert frame>=hz*2
  previous=result[0]
 assert library.touchdownCount()==1
 assert 0<library.touchdownAngle()<np.radians(1)
 landing_angles.append(np.degrees(library.touchdownAngle()))
 assert np.ptp(held_values)<.0001
 assert abs(held_values[0]-(first[0]-2))<.002
 assert abs(previous-first[0])<.002
 sequences+=1
print(f'PASS contact-triggered touchdown before zero pitch: {min(landing_angles):.3f}..{max(landing_angles):.3f} degrees, exactly once per landing')
print(f'PASS {sequences} complete wheelies at 30/60/144 Hz on slopes/leans; maximum fork step {max_step:.4f}; no raw-suspension movement while raised')
#the original discontinuity lay between these two angles
front_pose(0,gates=0)
boundary=[]
for degrees in [0,.04,.05,.057,.058,.1,.5,1,10,22,10,1,.5,.1,.058,.057,.05,.04,0]:
 library.pitch(np.radians(degrees))
 boundary.append(front_pose(np.radians(degrees))[0])
assert abs(boundary[4]-boundary[3])<.01,boundary
assert abs(boundary[-1]-boundary[0])<.002
assert abs(boundary[-5]-boundary[-4])<.01,boundary
#scene identity, missing wheel and eligibility invalidate the retained pose
for gate in [1,2,4,512,1024]:
 front_pose(0,gates=0);assert library.forkValid()
 library.pitch(np.radians(22))
 front_pose(np.radians(22),gates=256|gate)
 assert not library.forkValid(),gate
#missing physical front support must not expose its raw suspension during a wheelie
for gate in [8,16,32]:
 first=front_pose(0,gates=0)
 library.pitch(np.radians(22))
 raised=front_pose(np.radians(22),gates=256|gate)
 assert abs(raised[0]-(first[0]-2))<.002
 library.pitch(0)
 front_pose(0,gates=256|gate)
 assert not library.forkValid()
print(f'PASS lift/landing threshold continuity ({abs(boundary[4]-boundary[3]):.6f} units at old snap), identity/eligibility resets and missing-support hold')

subprocess.run(['g++','-std=c++17','-O1','-g','-DSTANDALONE','-fsanitize=address,undefined','-I',str(root),str(cpp),'-o',str(work/'contact_san')],check=True)
subprocess.run([str(work/'contact_san')],check=True)
print('PASS birth-rate and radius ramp/cap/reset/clone independence and malformed hull guards; ASan/UBSan')
