"""The roadside raiders can start a fight, stand at the roadside, and the crowd keeps their ground clear."""
from pathlib import Path
import math
import re
import struct
import subprocess
import sys
import tempfile
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import place_race_raiders as tool
source=r"""
#include "dynamics/RaceCore.h"
#include <cassert>
using namespace RaceCore;
int main(){
 //a post 362 units back from the road edge, the firing line runs along +x
 Post post; post.x=0; post.y=0; post.edgeX=362; post.edgeY=0;
 //beside the post, beside the line and at the edge the ground is kept, past the keep out it is free
 assert(!ClearOfPost(post,0,100,260)&&!ClearOfPost(post,180,-200,260)&&!ClearOfPost(post,362,259,260));
 assert(ClearOfPost(post,180,261,260)&&ClearOfPost(post,-261,0,260)&&ClearOfPost(post,362+261,0,260));
 //a post with no line is a circle
 Post point; point.x=point.edgeX=50; point.y=point.edgeY=50;
 assert(!ClearOfPost(point,50,300,260)&&ClearOfPost(point,50,311,260));
 Track* track=new Track; assert(track->postCount==0&&kMaxPosts>=48); delete track;
 return 0;
}
"""
with tempfile.TemporaryDirectory(prefix='race-raider-posts-') as tmp:
 cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';cpp.write_text(source)
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(ROOT),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
total=0
for name in tool.COURSES:
 rows=(ROOT/f'mod/config/drivables/races/{name}.txt').read_text().splitlines()
 half=float(next(r for r in rows if r.startswith('track ')).split()[3])
 points=[[float(v) for v in r.split()[1:3]] for r in rows if r.startswith('point ')]
 posted={0x01000000|int(r.split()[1],16):0x01000000|int(r.split()[2],16) for r in rows if r.startswith('course_ref ') and r.split()[3]=='1'}
 npc=(ROOT/f'dist/world_blobs/{name}_NPC.bin').read_bytes()
 wrld=(ROOT/f'dist/world_blobs/{name}_WRLD.bin').read_bytes()
 raiders,covers={},[]
 for signature,form,flags,pos,size,_ in tool.walk(wrld):
  if form not in posted: continue
  data=struct.unpack('<6f',next(v for n,v,_ in tool.fields(wrld,pos,size,flags) if n==b'DATA'))
  if signature==b'ACHR': raiders[form]=data
  else: covers.append(data)
 assert len(raiders)==len(covers)==len(posted)//2
 #Actor::StartCombat 0x89FCF0 leaves a zero speed actor without a fight past arm's reach, and a frenzied one turns on its partner
 bases={posted[form] for form in raiders}
 armed=0
 for signature,form,flags,pos,size,_ in tool.walk(npc):
  values={n:v for n,v,_ in tool.fields(npc,pos,size,flags)}
  if form in bases:
   assert struct.unpack_from('<H',values[b'ACBS'],14)[0]==tool.SPEED>0 and values[b'AIDT'][0]==tool.AGGRESSION==2
   armed+=1
 assert armed==len(bases)==2
 posts=[[float(v) for v in r.split()[1:]] for r in rows if r.startswith('post ')]
 assert len(posts)==len(raiders)<=48
 for (x,y,ex,ey),form in zip(posts,sorted(raiders)):
  data=raiders[form]
  assert math.dist((x,y),data[:2])<0.02
  #off the road by no more than the furthest allowed post, its edge on the road's own edge, its cover between the two
  off=min(math.dist((x,y),p) for p in points)
  assert tool.LATERALS[0]-1<=off<=tool.LATERALS[-1]+40,(name,off)
  assert abs(min(math.dist((ex,ey),p) for p in points)-half)<40
  cover=min(covers,key=lambda c:math.dist(c[:2],(x,y)))
  assert abs(math.dist(cover[:2],(x,y))-tool.COVER)<0.1
  assert half+tool.COVER_CLEAR<=min(math.dist(cover[:2],p) for p in points)<off
  #facing the road
  assert abs(math.remainder(math.atan2(ex-x,ey-y)-data[5],math.tau))<0.01
 total+=len(posts)
flat=lambda path:re.sub(r'\s+','',(ROOT/path).read_text())
racing=flat('drivables/Racing.cpp')
assert 'elseif(!strncmp(line,"post",5)){Postpost;valid=sscanf_s(line+5,"%f%f%f%f",&post.x,&post.y,&post.edgeX,&post.edgeY)==4' in racing
assert 's_track.postCount<kMaxPosts;if(valid)s_track.posts[s_track.postCount++]=post;}' in racing
crowd=flat('drivables/RaceCrowd.cpp')
assert 'for(unsignedi=0;clear&&i<track.postCount;i++)clear=RaceCore::ClearOfPost(track.posts[i],s.position.x,s.position.y,kPostKeepOut);' in crowd
#the keep out reaches past the sandbags' half length
assert 'constexprfloatkPostKeepOut=260.0f;' in crowd
print(f'PASS race raider posts: {total} raiders armed and at the roadside, cover and firing line kept clear of the crowd')
