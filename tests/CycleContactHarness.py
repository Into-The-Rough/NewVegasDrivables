"""Check production pedal targets against the shipped bones, boots, sockets and fitted KFs."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from cycle_polish_geometry import bind, hierarchy, sample, world
from finalize_cyclist_shoulders import load
from pyffi.formats.nif import NifFormat

parents, sockets = hierarchy(ROOT / 'assets/game/rusty-bicycle/meshes/drivables/bicycle/skeleton.nif')
assert np.max(np.abs(sockets['BicyclePedalL'][1] - [10.1670008, 6.9999991, -8.6706724])) < .0001
assert np.max(np.abs(sockets['BicyclePedalR'][1] - [-8.2831583, -7.0000019, 10.487567])) < .0001
rest = world({name: (rotation[None], position[None]) for name, (rotation, position) in bind.items()})
toe = rest['Bip01 L Toe0'][1][0] - rest['Bip01 L Foot'][1][0]
assert np.max(np.abs(toe - [-1.5857, 11.633, -5.889])) < .001
body = load(ROOT / 'assets/work/wheelchair/rider_sources/vanilla_vaultsuit.nif')
shape = next(block for block in body.get_global_iterator() if isinstance(block, NifFormat.NiGeometry) and block.name == b'UpperBody')
vertices = np.array([v.as_list() for v in shape.get_skin_deformation()[0]])
skin = shape.skin_instance
for index, bone in enumerate(skin.bones):
    if bone.name not in (b'Bip01 L Foot', b'Bip01 R Foot'):
        continue
    indices = [weight.index for weight in skin.data.bone_list[index].vertex_weights if weight.weight > .6]
    height = bone.get_transform(skin.skeleton_root).m_43 - vertices[indices, 2].min()
    assert abs(height - 6.8) < .01

fixture = r'''
#include "dynamics/CycleContact.h"
#include "dynamics/RiderIK.h"
#include <cassert>
#include <cstdio>
int main(){
 for(bool left:{false,true}){
  auto a=CycleContact::Sample(0,left),b=CycleContact::Sample(6.283185307f,left);
  assert(std::fabs(a.up-b.up)<.00001f&&std::fabs(a.back-b.back)<.00001f);
 }
 RiderIK::Vec3 hip,knee,foot,pedal;float angle;int left;unsigned count=0;float minimum=100;
 while(std::scanf("%f%f%f%f%f%f%f%f%f%f%f%f%f%d",&hip.x,&hip.y,&hip.z,&knee.x,&knee.y,&knee.z,
  &foot.x,&foot.y,&foot.z,&pedal.x,&pedal.y,&pedal.z,&angle,&left)==14){
  auto contact=CycleContact::Sample(angle,left!=0);auto target=pedal;target.y-=contact.back;target.z+=contact.up;
  RiderIK::Vec3 forward{0,1,0},up{0,0,1},outward{left?-1.f:1.f,0,0};RiderIK::TwoBone solved;
  assert(RiderIK::SolveTwoBone(hip,knee,foot,target,RiderIK::LegPole(hip,forward,up,outward),forward,solved));
  float distance=RiderIK::Length(RiderIK::Sub(target,hip));
  assert(std::fabs(solved.solveDistance-distance)<.0002f);
  float reserve=RiderIK::Length(RiderIK::Sub(knee,hip))+RiderIK::Length(RiderIK::Sub(foot,knee))-distance;
  assert(reserve>.5f);if(reserve<minimum)minimum=reserve;++count;
 }
 assert(count>30000);std::printf("PASS %u production pedal solves against fitted assets, minimum leg reserve %.4f units\n",count,minimum);
}
'''
fixture = '#include <initializer_list>\n' + fixture
rows = []
for name in ('Seated', 'Standing', 'Rest'):
    path = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/cyclist_pack' / ('SpecialIdle_DrvCy_' + name + '.kf')
    pose = world(sample(path, 241))
    for left in (True, False):
        side = 'L' if left else 'R'
        hip, knee, foot = [pose['Bip01 ' + side + ' ' + part][1] + [0, -26, 6] for part in ('Thigh', 'Calf', 'Foot')]
        spindle = sockets['BicyclePedal' + side][1]
        for held in np.linspace(0, 1, 73) if name == 'Rest' else [None]:
            angles = np.full(241, held * 2 * np.pi) if held is not None else np.linspace(0, 2 * np.pi, 241)
            angles -= 2.2769282
            x = np.cos(angles) * spindle[0] + np.sin(angles) * spindle[2]
            z = -np.sin(angles) * spindle[0] + np.cos(angles) * spindle[2]
            pedals = np.column_stack((np.full(241, -spindle[1]), x - 8.48044014, z + 20.0797329))
            for values in np.column_stack((hip, knee, foot, pedals, angles, np.full(241, int(left)))):
                rows.append(' '.join(f'{value:.9g}' for value in values))
with TemporaryDirectory(prefix='cycle-contact-') as directory:
    source, executable = Path(directory) / 'test.cpp', Path(directory) / 'test'
    source.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-I', str(ROOT), str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], input='\n'.join(rows), text=True, check=True)
