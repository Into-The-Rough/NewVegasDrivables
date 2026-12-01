"""Exercise the production pose layer and arm solver against native scene contracts."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
rider = (root / 'drivables/RiderAnim.cpp').read_text()
scene = (root / 'tests/BoardingHarness.cpp').read_text().split('#define BOARDING_TEST')[0]
scene = scene.replace('NiMatrix33() = default;',
    'NiMatrix33() = default; operator const float*() const { return &cr[0][0]; }')

def section(start, end):
    pos = rider.index(start)
    return rider[pos:rider.index(end, pos)]

code = scene + r'''
#define __thiscall
#include "dynamics/RiderIK.h"
#include "drivables/RiderArmIK.h"
struct NiNode : NiAVObject {};
struct TempNiRefObject { TempNiRefObject(NiAVObject*) {} };
namespace Drivables {
void ClaimRiderBone(BicycleRider&,NiAVObject*){}
void CommitRiderBone(BicycleRider&,NiAVObject*){}
void NativeMultiply(NiMatrix33* a,NiMatrix33* out,NiMatrix33* b) {
 NiMatrix33 product=*a; product.MultiplyMatrices(*b); *out=product;
}
const auto kAddr_MatrixMultiply=&NativeMultiply;
'''
code += section('\tstatic NiVector3 VectorSub(', '\tstatic bool BicycleRiderNodesReady(')
code += section('\tstatic RiderIK::Vec3 ToIK(', '\t//elbows on upright bars')
code += r'''
}
#define OCCUPANT_SWAY_TEST
#include "drivables/OccupantSway.cpp"
static float Distance(NiVector3 a,NiVector3 b) {
 return std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z));
}
int main() {
 using namespace Drivables;
 OccupantMotion::State driver,passenger,coarse,fine;
 OccupantMotion::Update(driver,.12f,-5,5,true);
 OccupantMotion::Update(passenger,.12f,-5,5,false);
 assert(driver.pitch.position>0 && driver.roll.position>0);
 for(int i=0;i<120;i++) OccupantMotion::Update(fine,1/120.f,-1,1,true);
 OccupantMotion::Update(coarse,1,-1,1,true);
 assert(std::fabs(fine.pitch.position-coarse.pitch.position)<1e-6f);
 assert(std::fabs(fine.roll.position-coarse.roll.position)<1e-6f);
 for(int i=0;i<240;i++) OccupantMotion::Update(fine,1/120.f,0,0,true);
 assert(std::fabs(fine.roll.position)<.00001f);
 for(int i=0;i<240;i++) OccupantMotion::Update(passenger,1/120.f,-100,100,false);
 assert(passenger.pitch.position<=.105f && passenger.roll.position<=.105f);
 OccupantMotion::State ordinaryTurn;
 for(int i=0;i<120;i++) OccupantMotion::Update(ordinaryTurn,1/120.f,0,1,false);
 assert(ordinaryTurn.roll.position>.050f && ordinaryTurn.roll.position<.055f);
 std::printf("passenger at 1 m/s2: %.2f degrees (previous target 0.41)\n",ordinaryTurn.roll.position*57.29578f);

 NiNode body;
 NiAVObject frame,spine,pelvis,head,arms[6];
 auto attach=[](NiAVObject& child,NiAVObject& parent,const char* name,NiVector3 position) {
  child.name=name; child.m_parent=&parent; parent.children.push_back(&child); child.LocalTranslate()=position;
 };
 attach(spine,body,"Bip01 Spine1",{0,0,30});
 attach(pelvis,body,"Bip01 Pelvis",{0,0,20});
 attach(head,spine,"Bip01 Head",{0,0,25});
 const char* names[]={"Bip01 L UpperArm","Bip01 L Forearm","Bip01 L Hand",
  "Bip01 R UpperArm","Bip01 R Forearm","Bip01 R Hand"};
 for(int side=0;side<2;side++) {
  float sign=side?-1.f:1.f; int arm=side*3;
  attach(arms[arm],spine,names[arm],{0,sign*10,8});
  attach(arms[arm+1],arms[arm],names[arm+1],{10,sign*3,-10});
  attach(arms[arm+2],arms[arm+1],names[arm+2],{10,-sign*3,-5});
 }
 unsigned poses=0;
 for(float yaw:{0.f,.6f,2.f}) for(float scale:{.8f,1.f,1.2f}) for(bool driving:{false,true}) {
  OccupantSway::State state;
  body.LocalRotate()=NiMatrix33(std::cos(yaw),-std::sin(yaw),0,std::sin(yaw),std::cos(yaw),0,0,0,1);
  body.m_transformLocal.scale=scale; body.LocalTranslate()={1000,-2000,500};
  frame.LocalRotate()=body.LocalRotate(); frame.LocalTranslate()=body.LocalTranslate();
  UpdateSceneObject((UInt8*)&frame);
  for(int i=0;i<240;i++) {
   OccupantSway::Restore(state,&body);
   //each frame gets a fresh idle pose before the additive layer
   float idle=std::sin(i*.03f)*.01f;
   spine.LocalRotate()=NiMatrix33(std::cos(idle),-std::sin(idle),0,std::sin(idle),std::cos(idle),0,0,0,1);
   UpdateSceneObject((UInt8*)&body);
   NiMatrix33 base=spine.LocalRotate(),baseArms[6];
   for(unsigned n=0;n<6;n++) baseArms[n]=arms[n].LocalRotate();
   auto seated=pelvis.WorldTranslate(),originalHead=head.WorldTranslate();
   NiVector3 hands[]={arms[2].WorldTranslate(),arms[5].WorldTranslate()};
   NiMatrix33 handRot[]={arms[2].WorldRotate(),arms[5].WorldRotate()};
   OccupantMotion::Update(state.motion,1/120.f,i<120?-5.f:4.f,i<120?4.f:-4.f,driving);
   assert(OccupantSway::Apply(state,&body,&frame,driving)); poses++;
   assert(Distance(pelvis.WorldTranslate(),seated)<.00001f);
   if(i==80) assert(Distance(head.WorldTranslate(),originalHead)>.1f);
   if(driving) for(int side=0;side<2;side++) {
    assert(Distance(arms[side*3+2].WorldTranslate(),hands[side])<.35f);
    for(int r=0;r<3;r++) for(int c=0;c<3;c++)
     assert(std::fabs(arms[side*3+2].WorldRotate().cr[r][c]-handRot[side].cr[r][c])<.001f);
   }
   NiMatrix33 once=spine.LocalRotate();
   assert(OccupantSway::Apply(state,&body,&frame,driving));
   for(int r=0;r<3;r++) for(int c=0;c<3;c++) assert(std::fabs(once.cr[r][c]-spine.LocalRotate().cr[r][c])<1e-6f);
   OccupantSway::Restore(state,&body);
   assert(!std::memcmp(&base,&spine.LocalRotate(),sizeof(base)));
   for(unsigned n=0;n<6;n++) assert(!std::memcmp(&baseArms[n],&arms[n].LocalRotate(),sizeof(base)));
  }
 }
 OccupantSway::State state; state.motion.roll.position=.03f;
 assert(OccupantSway::Apply(state,&body,&frame,false));
 spine.LocalRotate()=NiMatrix33(); auto external=spine.LocalRotate();
 OccupantSway::Restore(state,&body); assert(!std::memcmp(&external,&spine.LocalRotate(),sizeof(external)));
 assert(OccupantSway::Apply(state,&body,&frame,false));
 NiNode replacement; OccupantSway::Restore(state,&replacement); assert(!state.applied);
 spine.LocalRotate()=NiMatrix33(); UpdateSceneObject((UInt8*)&body);
 auto clean=spine.LocalRotate();
 arms[1].LocalTranslate()={0,0,0}; UpdateSceneObject((UInt8*)&body);
 assert(!OccupantSway::Apply(state,&body,&frame,true));
 assert(!std::memcmp(&clean,&spine.LocalRotate(),sizeof(clean)));
 spine.m_flags=NiAVObject::kNiFlag_SaveExternalGeomData;
 assert(!OccupantSway::Apply(state,&body,&frame,false));
 std::printf("occupant sway: %u moving-idle poses, real arm solver, fixed pelvis/hands, repeat publication, rollback and restoration passed\n",poses);
}
'''

with tempfile.TemporaryDirectory() as work:
    source = Path(work) / 'sway.cpp'
    source.write_text(code)
    output = Path(work) / 'sway'
    subprocess.run(['g++', '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined',
        '-fno-omit-frame-pointer', '-I', str(root), '-I', str(root/'tests'),
        str(source), '-o', str(output)], check=True)
    subprocess.run([str(output)], check=True)
