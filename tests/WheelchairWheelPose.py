#!/usr/bin/env python3
import configparser
import os
from pathlib import Path
import subprocess
import sys
import tempfile

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable,[sys.executable,*sys.argv],dict(os.environ,PYTHONHASHSEED='0'))
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_vehicle_onebody import load

def block(text, marker):
    start=text.index(marker)
    end=text.index('{',start)+1
    depth=1
    while depth:
        depth+=(text[end]=='{')-(text[end]=='}')
        end+=1
    return text[start:end]

source=(ROOT/'drivables/WheelPose.cpp').read_text()
production=block(source,'\tUInt8* Node(')+'\n'+block(source,'\tvoid Place(')
production=block((ROOT/'drivables/SuspensionRuntime.h').read_text(),'\tinline float SuspensionRenderDroopLimit(')+'\n'+production
root=load(ROOT/'mod/meshes/drivables/wheelchair/wheelchair_onebody.nif').roots[0]
nodes={n.name.decode():n for n in root.tree() if getattr(n,'name',b'')}
parents={id(c):n for n in root.tree() for c in getattr(n,'children',[]) if c}
wheel=[nodes[n] for n in ['WheelFL','WheelFR','WheelRL','WheelRR']]
parser=configparser.ConfigParser(strict=False)
parser.read(ROOT/'config/NewVegasDrivables.ini')
profile=parser['Vehicle12']
fields={'restLenF':'restLengthF','restLenR':'restLengthR','wheelRadF':'wheelRadiusUnitF','wheelRadR':'wheelRadiusUnitR','wheelUpF':'WheelUpF','wheelUpR':'WheelUpR','wheelTravelUpF':'WheelTravelUpF','wheelTravelUpR':'WheelTravelUpR','wheelTravelDownF':'WheelTravelDownF','wheelTravelDownR':'WheelTravelDownR','hkTravelGain':'fHkTravelGain'}
assign='\n'.join(f'config.{field} = {profile.getfloat(key,fallback=-1):.9f}f;' for field,key in fields.items())
fixture=(ROOT/'tests/WheelchairWheelPose.inl').read_text().replace('//PRODUCTION',production).replace('//PROFILE',assign)
fixture=fixture.replace('REST_VALUES',','.join(f'{n.translation.z:.9f}f' for n in wheel))
fixture=fixture.replace('PARENT_VALUES',','.join(f'{parents[id(n)].translation.z:.9f}f' for n in wheel))
with tempfile.TemporaryDirectory(prefix='wheelchair-wheel-pose-') as temp:
    cpp=Path(temp)/'test.cpp';cpp.write_text(fixture)
    for name,flags in [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
        exe=Path(temp)/name
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
