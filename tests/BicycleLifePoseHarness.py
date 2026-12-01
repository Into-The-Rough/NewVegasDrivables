"""Apply life and arm contact through the production bone ledger on the fitted KFs."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

import numpy as np

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from cycle_polish_geometry import bind, parents, presentation, sample


def function(text, name):
    match = re.search(r'\b' + name + r'\([^;{]*\)\s*\{', text)
    start = text.rfind('\n', 0, match.start()) + 1
    end, depth = text.index('{', match.start()) + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


ledger = root / 'tests/RiderBoneLedgerHarness.py'
context = {'__file__': str(ledger)}
exec(compile(ledger.read_text().split('with tempfile.TemporaryDirectory()')[0], str(ledger), 'exec'), context)
fixture = context['code'].split('using namespace Drivables;\nstatic float Ortho')[0]
fixture = '#include <array>\n#include "dynamics/BicycleLife.h"\n' + fixture
fixture = fixture.replace('struct BicycleRider {',
                          'struct BicycleRider {BicycleLife::State life;NiMatrix33 rotation={1,0,0,0,1,0,0,0,1};')
source = (root / 'drivables/RiderAnim.cpp').read_text()
fixture += 'namespace Drivables {\n'
fixture += re.search(r'constexpr float kBicycleWristBack[^;]+;', source)[0]
fixture += '\n'.join(function(source, name) for name in
                     ('BuildAxisAngle', 'ApplyRiderWorldDelta', 'ApplyBicycleLifePose', 'BicycleWristTarget'))
fixture += re.search(r'constexpr float kBarElbowForward[^;]+;', source)[0]
fixture += re.search(r'constexpr float kWideElbowForward[^;]+;', source)[0]
fixture += function(source, 'SolveBicycleRiderArm') + '\n}\n'
names = list(bind)
index = {name: i for i, name in enumerate(names)}
fields = [('spine', 'Spine'), ('spine1', 'Spine1'), ('spine2', 'Spine2'), ('neck', 'Neck'), ('head', 'Head')]
for part, field in [('Clavicle', 'clavicle'), ('UpperArm', 'upperArm'), ('Forearm', 'forearm'), ('Hand', 'hand')]:
    fields += [(field + side, side + ' ' + part) for side in 'LR']
assignments = '\n'.join(f'r.nodes.{field}=&bones[{index["Bip01 " + name]}];' for field, name in fields)
fixture += r'''
using namespace Drivables;
int main(){
 unsigned count;assert(scanf("%u",&count)==1);std::vector<NiAVObject> bones(count);
 for(unsigned i=0;i<count;++i){int p;assert(scanf("%d",&p)==1);if(p>=0){bones[i].m_parent=&bones[p];bones[p].children.push_back(&bones[i]);}}
 BicycleRider r;r.nodesResolved=true;r.nodesEpoch=SeatNodeEpoch::g_current;
''' + assignments + r'''
 BicycleLife::Input input;input.dt=1.f/60;input.identity=12345;input.speed=5;input.grounded=input.ownsPose=true;
 unsigned frames=0;float worst=0,worstRepeat=0,minElbow=180,maxElbow=0;
 for(;;){
  float crank;if(scanf("%f",&crank)!=1)break;input.crank=crank;input.throttle=frames%241<160?1:0;input.cadence=90;
  BicycleLife::Step(r.life,input);
  auto continuous=r.life;
  for(auto& bone:bones){
   for(auto& row:bone.m_transformLocal.rotate.cr)for(auto& value:row)assert(scanf("%f",&value)==1);
   auto& p=bone.m_transformLocal.translate;assert(scanf("%f%f%f",&p.x,&p.y,&p.z)==3);
  }
  for(auto& bone:bones)if(!bone.m_parent)UpdateSceneObject((UInt8*)&bone);
  NiMatrix33 before=r.nodes.head->m_transformLocal.rotate,first;
  NiVector3 forward(0,1,0),up(0,0,1),left(-1,0,0),right(1,0,0);
  NiVector3 gripL(-14.34731f,-7.207295f,74.88167f),gripR(14.34731f,-7.207295f,74.88167f);
  for(unsigned response=0;response<4;++response){
  for(unsigned gesture=0;gesture<25;++gesture){
   r.life=continuous;
   r.life.response.braking=response&1?1.f:0.f;
   r.life.response.impact=r.life.response.bump=response&2?1.f:0.f;
   if(gesture){
    unsigned take=gesture-1;
    auto& coast=r.life.coast;
    coast.random=1;coast.playing=true;coast.right=(take/6)%2;
    coast.gesture=take/12?BicycleCoast::Gesture::Grip:BicycleCoast::Gesture::Shoulder;
    const auto* keys=take/12?BicycleCoast::kGrip:BicycleCoast::kShoulder;
    coast.time=keys[take%6].time*(take/12?2.8f:3.6f);
   }
   input.dt=.000001f;BicycleLife::Step(r.life,input);input.dt=1.f/60;
  for(int pass=0;pass<2;++pass){
   ++s_frame;BeginRiderBonePass(r);ApplyBicycleLifePose(r);
   float a=SolveBicycleRiderArm(r,r.nodes.upperArmL,r.nodes.forearmL,r.nodes.handL,
    BicycleWristTarget(r.nodes.forearmL,gripL,up),forward,up,left,true);
   float b=SolveBicycleRiderArm(r,r.nodes.upperArmR,r.nodes.forearmR,r.nodes.handR,
    BicycleWristTarget(r.nodes.forearmR,gripR,up),forward,up,right,true);
   worst=std::fmax(worst,std::fmax(a,b));assert(a<.02f&&b<.02f);
   for(auto chain:{std::array<NiAVObject*,3>{r.nodes.upperArmL,r.nodes.forearmL,r.nodes.handL},
                   std::array<NiAVObject*,3>{r.nodes.upperArmR,r.nodes.forearmR,r.nodes.handR}}){
    auto upper=VectorSub(chain[0]->m_transformWorld.translate,chain[1]->m_transformWorld.translate);
    auto lower=VectorSub(chain[2]->m_transformWorld.translate,chain[1]->m_transformWorld.translate);
    float angle=std::acos(VectorDot(upper,lower)/(VectorLength(upper)*VectorLength(lower)))*57.2957795f;
    assert(angle>80&&angle<155);minElbow=std::fmin(minElbow,angle);maxElbow=std::fmax(maxElbow,angle);
   }
   if(!pass)first=r.nodes.head->m_transformLocal.rotate;
   else for(int i=0;i<3;++i)for(int j=0;j<3;++j)
    worstRepeat=std::fmax(worstRepeat,std::fabs(first.cr[i][j]-r.nodes.head->m_transformLocal.rotate.cr[i][j]));
  }
  ReleaseRiderBones(r);
  for(int i=0;i<3;++i)for(int j=0;j<3;++j)assert(std::fabs(before.cr[i][j]-r.nodes.head->m_transformLocal.rotate.cr[i][j])<.00001f);
  }
  }
  r.life=continuous;
  ++frames;
 }
 assert(frames==723&&worstRepeat<.00001f);
 printf("PASS %u fitted poses with four braking/bump bounds and 24 authored gesture poses, %u production arm solves, maximum wrist residual %.6f, repeated head-pose gap %.8f and complete bone release\n",frames,frames*16*25,worst,worstRepeat);
 printf("Elbow angles with life applied: %.3f..%.3f degrees\n",minElbow,maxElbow);
}
'''
rows = [str(len(names)), ' '.join(str(index[parents[name]]) if parents[name] in index else '-1' for name in names)]
for clip in ('Seated', 'Standing', 'Rest'):
    path = root / 'mod/meshes/characters/_male/idleanims/drivables/cyclist_pack' / ('SpecialIdle_DrvCy_' + clip + '.kf')
    local = presentation(sample(path, 241))
    for frame in range(241):
        values = [frame * 2 * np.pi / 240]
        for name in names:
            rotation, position = local[name]
            point = position[frame] + ([0, -26, 6] if parents[name] not in index else [0, 0, 0])
            values.extend(rotation[frame].flat)
            values.extend(point)
        rows.append(' '.join(f'{value:.9g}' for value in values))
with tempfile.TemporaryDirectory(prefix='bicycle-life-pose-') as directory:
    cpp, exe = Path(directory) / 'test.cpp', Path(directory) / 'test'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-no-pie',
                    '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], input='\n'.join(rows), text=True, check=True)
