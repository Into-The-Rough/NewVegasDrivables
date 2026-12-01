"""Run fitted mount clips through the production arm/leg solvers and contact blend."""
from pathlib import Path
import subprocess
import tempfile
import sys
import re
import numpy as np

root = Path(__file__).resolve().parents[1]
path = root / 'tests/CycleMountPoseHarness.py'
context = {'__file__': str(path)}
exec(compile(path.read_text().split("fixture += r'''")[0], str(path), 'exec'), context)
fixture, function = context['fixture'], context['function']
fixture = '#include "dynamics/BicycleLife.h"\n' + fixture.replace('struct BicycleRider {', 'struct BicycleRider { BicycleLife::State life;')
source = (root / 'drivables/RiderAnim.cpp').read_text()
fixture += '#include "dynamics/CycleContact.h"\nnamespace Drivables {\n'
fixture += re.search(r'constexpr float kBicycleWristBack[^;]+;', source)[0] + '\n'
fixture += re.search(r'constexpr float kBarElbowForward[^;]+;', source)[0] + '\n'
fixture += re.search(r'constexpr float kWideElbowForward[^;]+;', source)[0] + '\n'
fixture += '\n'.join(function(source, name) for name in
                     ('BicycleWristTarget', 'SolveBicycleRiderArm', 'SolveBicycleRiderLeg'))
fixture += '}\n'
sys.path.insert(0, str(root / 'tools'))
from cycle_polish_geometry import bind, parents, sample, apply_world_rotation
from build_cycle_transitions import smooth, PACK
from scipy.spatial.transform import Rotation

names = list(bind)
index = {name: i for i, name in enumerate(names)}
fields = [('spine', 'Spine'), ('spine1', 'Spine1'), ('spine2', 'Spine2'), ('neck', 'Neck'), ('head', 'Head')]
for part, field in [('Clavicle', 'clavicle'), ('UpperArm', 'upperArm'), ('Forearm', 'forearm'), ('Hand', 'hand')]:
    fields += [(field + side, side + ' ' + part) for side in 'LR']
assignments = '\n'.join(f'r.nodes.{field}=&bones[{index["Bip01 " + name]}];' for field, name in fields)
for part, field in [('Thigh', 'thigh'), ('Calf', 'calf'), ('Foot', 'foot'), ('Toe0', 'toe')]:
    assignments += '\n'.join(f'r.legNodes.{field + side}=&bones[{index["Bip01 " + side + " " + part]}];' for side in 'LR')
fixture += r'''
using namespace Drivables;
float Gap(const NiMatrix33& a,const NiMatrix33& b){float gap=0;for(int i=0;i<3;++i)for(int j=0;j<3;++j)gap=std::fmax(gap,std::fabs(a.cr[i][j]-b.cr[i][j]));return gap;}
int main(){
 unsigned count;assert(scanf("%u",&count)==1);std::vector<NiAVObject> bones(count);
 for(unsigned i=0;i<count;++i){int p;assert(scanf("%d",&p)==1);if(p>=0){bones[i].m_parent=&bones[p];bones[p].children.push_back(&bones[i]);}}
 BicycleRider r;r.nodesResolved=r.legNodesResolved=true;r.nodesEpoch=r.legEpoch=SeatNodeEpoch::g_current;
''' + assignments + r'''
 unsigned frames=0;float worstArm=0,worstLeg=0,worstRepeat=0;
 for(;;){
  int kind,rightSide;float time,crank;if(scanf("%d%d%f%f",&kind,&rightSide,&time,&crank)!=4)break;
  CycleAnim::transition={CycleTransition::Kind(kind),time};
  CycleAnim::transition.fromRight=rightSide;
  std::vector<NiMatrix33> original(count),first(count);
  for(unsigned i=0;i<count;++i){auto& bone=bones[i];
   for(auto& row:bone.LocalRotate().cr)for(auto& value:row)assert(scanf("%f",&value)==1);
   auto& p=bone.m_transformLocal.translate;assert(scanf("%f%f%f",&p.x,&p.y,&p.z)==3);original[i]=bone.LocalRotate();
  }
  for(auto& bone:bones)if(!bone.m_parent)UpdateSceneObject((UInt8*)&bone);
  NiVector3 forward(0,1,0),up(0,0,1),left(-1,0,0),right(1,0,0);
  auto pc=PlayerCharacter::GetSingleton();
  for(int pass=0;pass<2;++pass){
   ++s_frame;BeginRiderBonePass(r);
   for(bool l:{true,false}){
    NiVector3 grip(l?-14.34731f:14.34731f,-7.207295f,74.88167f);
    float miss=SolveBicycleRiderArm(r,l?r.nodes.upperArmL:r.nodes.upperArmR,l?r.nodes.forearmL:r.nodes.forearmR,
     l?r.nodes.handL:r.nodes.handR,BicycleWristTarget(l?r.nodes.forearmL:r.nodes.forearmR,grip,up),forward,up,l?left:right,true);
    if(CycleMountPose::HandWeight(pc,l)>.99f){worstArm=std::fmax(worstArm,miss);assert(miss<.05f);}
    if(CycleMountPose::SeatWeight(pc)>0){
     auto foot=CycleContact::Sample(crank,l);
     float x=l?10.16700077f:-8.2831583f,z=l?-8.67067242f:10.48756695f;
     NiVector3 target(l?-6.99999905f:7.00000191f,std::cos(crank)*x+std::sin(crank)*z-8.48044014f-foot.back,
      -std::sin(crank)*x+std::cos(crank)*z+20.0797329f+foot.up);
     miss=SolveBicycleRiderLeg(r,l?r.legNodes.thighL:r.legNodes.thighR,l?r.legNodes.calfL:r.legNodes.calfR,
      l?r.legNodes.footL:r.legNodes.footR,l?r.legNodes.toeL:r.legNodes.toeR,target,forward,up,l?left:right,&foot);
     if(CycleMountPose::SeatWeight(pc)>.99f){worstLeg=std::fmax(worstLeg,miss);assert(miss<.05f);}
    }
   }
   CycleMountPose::Arms(r,pc);CycleMountPose::Legs(r,pc);
   for(unsigned i=0;i<count;++i){if(!pass)first[i]=bones[i].LocalRotate();else worstRepeat=std::fmax(worstRepeat,Gap(first[i],bones[i].LocalRotate()));}
  }
  ReleaseRiderBones(r);for(unsigned i=0;i<count;++i)assert(Gap(original[i],bones[i].LocalRotate())<1e-6f);
  ++frames;
 }
 assert(frames==615*4&&worstRepeat<.00001f);
 printf("PASS %u fitted transition poses at four crank phases, full-contact wrist/ankle errors %.6f/%.6f, repeat gap %.8f, complete bone release\n",frames,worstArm,worstLeg,worstRepeat);
}
'''
rows = [str(len(names)), ' '.join(str(index[parents[name]]) if parents[name] in index else '-1' for name in names)]
for clip in ('Mount', 'MountRight', 'Dismount'):
    kind = 2 if clip == 'Dismount' else 1
    local = sample(PACK / ('SpecialIdle_DrvCy_' + clip + '.kf'), 205)
    times = np.linspace(0, 1.7, 205)
    weights = smooth((times - 1.3) / .4 if kind == 1 else 1 - times / .4)
    for name, angle in [('Spine', 4), ('Spine1', 4), ('Spine2', 4), ('Neck', 6), ('Head', 6)]:
        apply_world_rotation(local, 'Bip01 ' + name, Rotation.from_euler('x', (angle * weights)[:, None], degrees=True).as_matrix())
    for crank in np.linspace(0, 2*np.pi, 4, endpoint=False):
        for frame, time in enumerate(times):
            values = [kind, clip == 'MountRight', time, crank]
            for name in names:
                rotation, position = local[name]
                point = position[frame] + ([0, -26, 6] if parents[name] not in index else [0, 0, 0])
                values.extend(rotation[frame].flat)
                values.extend(point)
            rows.append(' '.join(f'{value:.9g}' for value in values))
with tempfile.TemporaryDirectory(prefix='cycle-transition-pose-') as directory:
    cpp, exe = Path(directory) / 'pose.cpp', Path(directory) / 'pose'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-no-pie',
                    '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], input='\n'.join(rows), text=True, check=True)
