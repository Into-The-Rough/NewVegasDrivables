"""Exercise the production transition contact blend through the native bone ledger."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
path = root / 'tests/RiderBoneLedgerHarness.py'
context = {'__file__': str(path)}
exec(compile(path.read_text().split('with tempfile.TemporaryDirectory()')[0], str(path), 'exec'), context)
fixture = context['code'].split('using namespace Drivables;\nstatic float Ortho')[0]
fixture = fixture.replace('operator const float*()', 'operator float*() {return &cr[0][0];} operator const float*()')
fixture = fixture.replace('Transform m_transformLocal, m_transformWorld;',
                          'Transform m_transformLocal, m_transformWorld; NiMatrix33& LocalRotate(){return m_transformLocal.rotate;}')
#an npc rider carries its own cycle pack, the player's machine is CycleAnim's own
fixture = 'namespace CycleAnim { struct Rider; }\n' + fixture.replace('struct BicycleRider {',
                                                                      'struct BicycleRider {const ::CycleAnim::Rider* cyclePack=nullptr;', 1)


def function(text, name):
    match = re.search(r'\b' + name + r'\([^;{]*\)\s*\{', text)
    start = text.rfind('\n', 0, match.start()) + 1
    end, depth = text.index('{', match.start()) + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


camera = (root / 'drivables/DriveCamera.cpp').read_text()
fixture += '#include "dynamics/CycleTransition.h"\n'
fixture += '''
struct Actor {};
struct PlayerCharacter : Actor {static PlayerCharacter* GetSingleton(){static PlayerCharacter player;return &player;}};
namespace CycleAnim {
 bool active=true; CycleTransition::State transition;
 bool Active(){return active;}
 const CycleTransition::State& Transition(){return transition;}
 struct Rider {bool active=false; CycleTransition::State transition;};
 bool Active(const Rider& r){return r.active;}
 const CycleTransition::State& Transition(const Rider& r){return r.transition;}
}
namespace Drivables {
struct CameraQuaternion {float w=1,x=0,y=0,z=0;};
'''
fixture += '\n'.join(function(camera, name) for name in
                     ('CameraQuaternionFromMatrix', 'CameraQuaternionSlerp', 'CameraMatrixFromQuaternion', 'BlendCameraRotation'))
fixture += '}\n'
pose = (root / 'drivables/CycleMountPose.cpp').read_text()
fixture += pose[pose.index('namespace Drivables::CycleMountPose'):]
fixture += r'''
using namespace Drivables;
float Angle(NiAVObject& node){return std::atan2(node.LocalRotate().cr[1][0],node.LocalRotate().cr[0][0]);}
void AssertAngle(NiAVObject& node,float angle){assert(std::fabs(Angle(node)-angle)<.00001f);}
void Write(BicycleRider& rider,NiAVObject& node,float angle){
 ClaimRiderBone(rider,&node);
 node.LocalRotate()={std::cos(angle),-std::sin(angle),0,std::sin(angle),std::cos(angle),0,0,0,1};
 CommitRiderBone(rider,&node);
}
int main(){
 Actor npc;auto pc=PlayerCharacter::GetSingleton();
 NiAVObject left,right,leg;
 BicycleRider rider;rider.nodes.upperArmL=&left;rider.nodes.upperArmR=&right;rider.legNodes.thighL=&leg;
 rider.nodesResolved=rider.legNodesResolved=true;rider.nodesEpoch=rider.legEpoch=SeatNodeEpoch::g_current;
 for(bool rightSide:{false,true})for(auto kind:{CycleTransition::kMount,CycleTransition::kDismount}){
  for(int frame=0;frame<=204;++frame){
   CycleAnim::transition={kind,frame/120.f};
   CycleAnim::transition.fromRight=rightSide;
   float seat=CycleMountPose::SeatWeight(pc),hand=CycleMountPose::HandWeight(pc,true),otherHand=CycleMountPose::HandWeight(pc,false);
   bool nearRight=kind==CycleTransition::kMount&&rightSide;
   assert(CycleMountPose::HandWeight(pc,!nearRight)==CycleTransition::LeftHandWeight(CycleAnim::transition));
   for(int pass=0;pass<2;++pass){
    ++s_frame;BeginRiderBonePass(rider);
    AssertAngle(left,0);AssertAngle(right,0);AssertAngle(leg,0);
    Write(rider,left,1);Write(rider,right,1);Write(rider,leg,1);
    CycleMountPose::Arms(rider,pc);CycleMountPose::Legs(rider,pc);
    AssertAngle(left,hand);AssertAngle(right,otherHand);AssertAngle(leg,seat);
   }
  }
 }
 ReleaseRiderBones(rider);AssertAngle(left,0);AssertAngle(right,0);AssertAngle(leg,0);
 CycleAnim::transition={CycleTransition::kMount};
 ++s_frame;Write(rider,left,1);Write(rider,right,1);Write(rider,leg,1);
 CycleMountPose::Arms(rider,&npc);CycleMountPose::Legs(rider,&npc);
 AssertAngle(left,1);AssertAngle(right,1);AssertAngle(leg,1);
 //an animation or another owner replaced this bone after our solve
 left.LocalRotate()={1,0,0,0,1,0,0,0,1};
 auto foreign=left.LocalRotate();
 CycleMountPose::Arms(rider,pc);
 assert(!std::memcmp(&left.LocalRotate(),&foreign,sizeof(foreign)));
 ReleaseRiderBones(rider);
 CycleAnim::active=false;
 assert(CycleMountPose::SeatWeight(pc)==1&&CycleMountPose::HandWeight(pc,true)==1);
 CycleAnim::active=true;CycleAnim::transition={};
 assert(CycleMountPose::SeatWeight(pc)==1&&CycleMountPose::HandWeight(pc,true)==1);
 CycleAnim::transition={CycleTransition::kMount,0,0,false,true};
 assert(CycleMountPose::SeatWeight(pc)==1&&CycleMountPose::HandWeight(pc,true)==1);
 CycleAnim::transition={CycleTransition::kDismount,0,0,false,true};
 assert(CycleMountPose::SeatWeight(pc)==0&&CycleMountPose::HandWeight(pc,true)==0);
 //an npc rider follows its own pack's dismount, never the player's, and a rider without a pack runs at full contact
 CycleAnim::Rider pack;BicycleRider npcRider;npcRider.cyclePack=&pack;
 CycleAnim::transition={};
 assert(CycleMountPose::SeatWeight(npcRider,&npc)==1&&CycleMountPose::HandWeight(npcRider,&npc,true)==1);
 pack.active=true;pack.transition={CycleTransition::kDismount,0,0,false,true};
 assert(CycleMountPose::SeatWeight(npcRider,&npc)==0&&CycleMountPose::HandWeight(npcRider,&npc,false)==0);
 assert(CycleMountPose::SeatWeight(&npc)==1);
 pack.transition={CycleTransition::kDismount,.2f};
 assert(CycleMountPose::SeatWeight(npcRider,&npc)==CycleTransition::SeatWeight(pack.transition));
 CycleAnim::transition={CycleTransition::kDismount,0,0,false,true};
 BicycleRider playerRider;
 assert(CycleMountPose::SeatWeight(playerRider,pc)==0&&CycleMountPose::SeatWeight(playerRider,&npc)==1);
 pack.active=false;
 assert(CycleMountPose::SeatWeight(npcRider,pc)==1);
 puts("PASS mount/dismount contact weights, quaternion blend, repeated passes, bone release, foreign writes, NPC isolation and an npc pack's own dismount");
}
'''
with tempfile.TemporaryDirectory(prefix='cycle-mount-pose-') as directory:
    cpp, exe = Path(directory) / 'pose.cpp', Path(directory) / 'pose'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-no-pie',
                    '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
