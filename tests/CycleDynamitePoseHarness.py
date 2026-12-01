"""Check throw reach against the shipped seated rig and preview its joint motion."""
import json
import math
import subprocess
import sys
from pathlib import Path
from PIL import Image, ImageDraw

ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT.parent/'MorbidMotionsFNV/tools')]
from build_cyclist_animation_pack import SKELETON, MOD_ROOT
from validate_fnv_kf_pack import _load
from validate_hap_rider_kf import animation_pose

out=ROOT/'build/cycle_dynamite_20260916';out.mkdir(parents=True,exist_ok=True)
rig=_load(SKELETON)
clip=_load(MOD_ROOT/'SpecialIdle_DrvCy_RideLoop_Medium_01.kf').roots[0]
names=['Bip01 Pelvis','Bip01 Spine','Bip01 Spine1','Bip01 Spine2','Bip01 Neck','Bip01 Head',
       'Bip01 L UpperArm','Bip01 L Forearm','Bip01 L Hand','Bip01 R UpperArm','Bip01 R Forearm','Bip01 R Hand',
       'Bip01 L Thigh','Bip01 L Calf','Bip01 L Foot','Bip01 R Thigh','Bip01 R Calf','Bip01 R Foot']
samples=[]
for direction in [1,-1]:
    for frame in range(69):
        t=frame/60
        phase,age=(2,t) if t<.25 else (3,t-.25) if t<.55 else (4,t-.55) if t<.85 else (5,t-.85)
        pose=animation_pose(rig,clip,t % clip.stop_time)
        points=[pose(n.encode())[1] for n in names]
        samples.append(dict(direction=direction,phase=phase,age=age,points=points))

def vec(v): return '{'+','.join(f'{x:.8f}f' for x in v)+'}'
cpp=r'''
#include "dynamics/RaceDynamite.h"
#include "dynamics/RiderIK.h"
#include <cassert>
#include <cstdio>
struct Sample{int dir,phase;float age;RiderIK::Vec3 shoulder,elbow,hand;};
Sample samples[]={
'''+',\n'.join('{'+f'{s["direction"]},{s["phase"]},{s["age"]:.8f}f,'+','.join(vec(s['points'][n]) for n in [6,7,8])+'}' for s in samples)+r'''
};
int main(){using namespace RiderIK;
 for(auto s:samples){RaceDynamite::Hand h;h.direction=s.dir;h.phase=(RaceDynamite::Phase)s.phase;h.age=s.age;
  auto offset=RaceDynamite::Arm(h);float weight=RaceDynamite::ArmWeight(h);
  float scale=(Length(Sub(s.elbow,s.shoulder))+Length(Sub(s.hand,s.elbow)))/35.5f;
  Vec3 target=AddScaled(s.shoulder,{0,1,0},offset.x*scale);target=AddScaled(target,{1,0,0},offset.y*scale);target=AddScaled(target,{0,0,1},offset.z*scale);
  target=AddScaled(s.hand,Sub(target,s.hand),weight);
  TwoBone result;assert(SolveTwoBone(s.shoulder,s.elbow,s.hand,target,ArmPole(s.shoulder,{1,0,0},{0,0,1},{0,1,0}),{0,1,0},result));
  assert(fabs(result.solveDistance-Length(Sub(target,s.shoulder)))<.01f);
  assert(fabs(Length(Sub(result.joint,s.shoulder))-Length(Sub(s.elbow,s.shoulder)))<.01f);
  assert(fabs(Length(Sub(target,result.joint))-Length(Sub(s.hand,s.elbow)))<.01f);
  printf("%f %f %f %f %f %f\n",result.joint.x,result.joint.y,result.joint.z,target.x,target.y,target.z);
 }
}
'''
(out/'pose.cpp').write_text(cpp)
subprocess.run(['g++','-std=c++17','-O1','-I'+str(ROOT),str(out/'pose.cpp'),'-o',str(out/'pose')],check=True)
data=subprocess.check_output([str(out/'pose')],text=True).splitlines()
for s,line in zip(samples,data):
    values=list(map(float,line.split()));s['solved']=values

edges=[(0,1),(1,2),(2,3),(3,4),(4,5),(3,6),(6,7),(7,8),(3,9),(9,10),(10,11),
       (0,12),(12,13),(13,14),(0,15),(15,16),(16,17)]
frames=[]
for frame in range(69):
    im=Image.new('RGB',(1000,640),(22,26,30));draw=ImageDraw.Draw(im)
    for row in range(2):
        s=samples[row*69+frame];p=[list(v) for v in s['points']];p[7]=s['solved'][:3];p[8]=s['solved'][3:]
        for col in range(2):
            def project(v): return (int(col*500+235+v[col]*3),int(row*320+200-v[2]*3))
            for a,b in edges:draw.line([project(p[a]),project(p[b])],fill=(240,160,55) if a in (6,7) else (144,160,172),width=4)
            hand=project(p[8]);draw.ellipse((hand[0]-4,hand[1]-4,hand[0]+4,hand[1]+4),fill=(255,100,60))
            draw.text((col*500+18,row*320+14),('FORWARD' if row==0 else 'BACKWARD')+' / '+('SIDE' if col==0 else 'FRONT'),fill='white')
            draw.text((col*500+18,row*320+35),f'{frame/60:.2f}s  '+['empty','armed','prepare','lit hold','release','return'][s['phase']],fill='white')
    frames.append(im)
frames[0].save(out/'throw_pose.gif',save_all=True,append_images=frames[1:],duration=17,loop=0)
frames[45].save(out/'throw_pose.png')
(out/'pose.json').write_text(json.dumps(samples,indent=2)+'\n')
print('138 seated pose samples: left arm reachable with preserved bone lengths; cycling torso/right arm/legs retained. Preview: throw_pose.gif')
