"""exercise authored course selection and native fade ownership without running fnv."""
from pathlib import Path
import json
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/Racing.cpp').read_text()


def function(name):
    start = re.search(r'\bstatic (?:bool|void|TESObjectREFR\*) '+name+r'\([^;{}]*\)\s*\{', source).start()
    brace = source.index('{', start)
    depth = 1
    for end in range(brace+1, len(source)):
        depth += (source[end] == '{')-(source[end] == '}')
        if not depth:
            return source[start:end+1]
    raise AssertionError(name)


fixture = r'''
#include "dynamics/RaceCore.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace RaceCore;
using UInt32=unsigned;
constexpr UInt32 kGetRefWorldspace=0x575D70;
constexpr unsigned kCourseRefs=96,kMaxCourseLevel=3;
constexpr unsigned kRefrEnable=0x573F40,kAddr_RefrDisable=0x574400;
struct NiAVObject { enum { kNiFlag_IgnoreFade=0x8000 }; };
struct BSFadeNode:NiAVObject { unsigned m_flags=0;float currentFade=0,lastFade=0,materialAlpha=0; };
struct NiNode { BSFadeNode* fade=nullptr;BSFadeNode* GetFadeNode(){return fade;} };
struct TESForm { unsigned refID=0; };
struct TESWorldSpace:TESForm {};
TESWorldSpace world;
unsigned s_world=123;
struct TESObjectREFR {
 TESForm* baseForm=nullptr;bool disabled=false;NiNode* node=nullptr;TESWorldSpace* world=nullptr;
 bool GetDisabled(){return disabled;} NiNode* GetRefNiNode(){return node;}
};
struct Owned { unsigned id=0,base=0; };
struct CourseRef { Owned ref;unsigned category=0,tier=1; };
CourseRef s_course[kCourseRefs];
unsigned s_courseCount=0,s_raceObstacles=2,s_raceRaiders=2;bool s_raceJumps=false;
float s_coursePoll=0;
bool s_loaded=true,inWorld=true;
namespace RaceActorPreload{unsigned held[8],heldCount=0;void Hold(const unsigned* bases,unsigned count){heldCount=count;for(unsigned i=0;i<count;++i)held[i]=bases[i];}}
Track s_track;
TESForm bases[kCourseRefs];TESObjectREFR refs[kCourseRefs];
NiNode roots[kCourseRefs];BSFadeNode fades[kCourseRefs];
unsigned enableCalls=0,disableCalls=0,fadeCalls=0,alphaCalls=0;
bool missing=false;
bool InWorld(){return inWorld;}
TESObjectREFR* Ref(unsigned id){return id<s_courseCount && !(missing && id==0)?&refs[id]:nullptr;}
void Log(const char*,...){}
template<class R> R ThisCall(unsigned address,TESObjectREFR* ref){
 if constexpr(std::is_same_v<R,TESWorldSpace*>){assert(address==0x575D70);return ref->world;}
 else {
  if(address==kRefrEnable){++enableCalls;ref->disabled=false;}
  else {assert(address==kAddr_RefrDisable);++disableCalls;ref->disabled=true;}
 }
}
template<class R> R ThisCall(unsigned address,BSFadeNode* node){
 assert(address==0x476AB0);++fadeCalls;node->currentFade=node->lastFade=1;node->m_flags|=0x4000;
 return R();
}
template<class R> R ThisCall(unsigned address,BSFadeNode* node,bool set,unsigned mask){
 assert(address==0x43B370 && set && mask==0x8000);node->m_flags|=mask;return R();
}
template<class R> R CdeclCall(unsigned address,BSFadeNode* node,float value){
 assert(address==0xB6BB30 && value==1);++alphaCalls;node->materialAlpha=value;return R();
}
'''
tests = r'''
void Check(bool good,const char* label){if(!good){puts(label);std::abort();}printf("PASS %s\n",label);}
int main(){
 world.refID=s_world;
 s_courseCount=6;
 for(unsigned i=0;i<s_courseCount;++i){
  s_course[i]={{i,100+i},i/3,1+i%3};bases[i].refID=100+i;refs[i].baseForm=&bases[i];
  roots[i].fade=&fades[i];refs[i].node=&roots[i];fades[i].m_flags=0x200;refs[i].world=&world;
 }
 s_track.count=4;s_track.length=400000;s_track.halfWidth=768;
 s_track.hazardCount=3;
 for(unsigned i=0;i<3;++i)s_track.hazards[i]={10000.f+i*20000,540,179,251,i+1,true};
 for(unsigned debris=0;debris<=3;++debris)for(unsigned raiders=0;raiders<=3;++raiders){
  s_raceObstacles=debris;s_raceRaiders=raiders;Check(ApplyCourse(),"valid course selection applies");
  for(unsigned i=0;i<s_courseCount;++i)assert(refs[i].disabled==(s_course[i].tier>(i/3?raiders:debris)));
  for(unsigned i=0;i<3;++i)assert(s_track.hazards[i].enabled==(i+1<=debris));
  //the kinds of the raiders switched on, each once, are what the preload is handed
  unsigned want=0,seen[8];
  for(unsigned i=0;i<s_courseCount;++i){
   if(s_course[i].category!=1||s_course[i].tier>raiders)continue;
   bool twice=false;for(unsigned k=0;k<want;++k)twice|=seen[k]==s_course[i].ref.base;
   if(!twice)seen[want++]=s_course[i].ref.base;
  }
  assert(RaceActorPreload::heldCount==want);
  for(unsigned k=0;k<want;++k)assert(RaceActorPreload::held[k]==seen[k]);
 }
 unsigned calls=enableCalls+disableCalls;ApplyCourse();
 Check(calls==enableCalls+disableCalls,"repeating a preset does not cycle native references");
 missing=true;s_raceObstacles=0;
 Check(!ApplyCourse() && calls==enableCalls+disableCalls,"missing authored identity fails before mutation");
 missing=false;bases[0].refID=999;
 Check(!ApplyCourse() && calls==enableCalls+disableCalls,"wrong base identity cannot toggle another object");
 bases[0].refID=100;refs[5].world=nullptr;
 Check(!ApplyCourse() && calls==enableCalls+disableCalls,"unattached course reference fails before any mutation");
 refs[5].world=&world;world.refID=999;
 Check(!ApplyCourse() && calls==enableCalls+disableCalls,"wrong course world fails before any mutation");
 world.refID=s_world;
 bases[0].refID=100;s_raceObstacles=3;ApplyCourse();
 UpdateCourse(.1f);
 Check(fadeCalls==6 && alphaCalls==6,"fresh loaded models finish fade through native methods");
 for(auto& n:fades)if(n.currentFade)assert(n.m_flags&0x200);
 for(unsigned i=0;i<100;++i)UpdateCourse(.02f);
 Check(fadeCalls==6,"steady loaded models incur no repeated material traversal");
 fades[0]={};s_coursePoll=0;UpdateCourse(.1f);
 Check(fadeCalls==7,"a recloned model has its cleared fade flag repaired");
 s_coursePoll=0;inWorld=false;fades[0]={};UpdateCourse(.1f);
 Check(fadeCalls==7,"other worlds are untouched");
 inWorld=true;refs[0].disabled=true;s_coursePoll=0;UpdateCourse(.1f);
 Check(fadeCalls==7,"disabled hazards stay disabled and receive no visual mutation");
 refs[0].disabled=false;refs[0].node=nullptr;s_coursePoll=0;UpdateCourse(.1f);
 Check(fadeCalls==7,"unloaded models are not created or resurrected by the fade path");
 refs[0].node=&roots[0];roots[0].fade=nullptr;s_coursePoll=0;UpdateCourse(.1f);
 Check(fadeCalls==7,"non-fade roots are never treated as larger fade nodes");
 roots[0].fade=&fades[0];s_coursePoll=0;UpdateCourse(std::numeric_limits<float>::quiet_NaN());
 Check(fadeCalls==7,"invalid delta cannot poison the visibility poll");
 s_track.hazardCount=1;s_track.hazards[0]={10000,540,179,251,1,false};
 Car car;car.distance=5000;car.lateral=540;car.halfWidth=100;car.halfLength=180;
 float low=-600,high=600;float pace=HazardCorridor(s_track,car,low,high,40);
 Check(low==-600 && high==600 && pace==40,"disabled debris imposes no phantom steering or braking");
 s_track.hazards[0].enabled=true;HazardCorridor(s_track,car,low,high,40);
 Check(high<540-car.halfWidth,"enabled debris reserves vehicle clearance");
}
'''

with TemporaryDirectory(prefix='race-course-') as tmp:
    cpp, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    cpp.write_text(fixture+function('CourseReference')+function('ApplyCourse')+function('UpdateCourse')+tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I'+str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

catalog = (ROOT/'drivables/RaceSettings.h').read_text()
for key, field in [('iObstacles', 'obstacles'), ('iRaiders', 'raiders')]:
    row = next(line for line in catalog.splitlines() if line.lstrip().startswith('{"'+key+'",'))
    assert ',Choice,0,3,1,2,' in row.replace(' ', '')
    assert 'Nuka-Cola Speedway' in row and 'Mojave Oval' in row
    for slug, mod, label in [('oval', 'Mojave Oval', 'Mojave Oval'), ('ivanpah', 'Nuka-Cola Speedway', 'Nuka-Cola Speedway')]:
        report = Path(sys.argv[1])/slug/'validation.json' if len(sys.argv)>1 else Path('/mnt/d/Modding/VNV/mods')/mod/'docs/deployment.json'
        data = json.loads(report.read_text())
        presets = data['presets'] if 'presets' in data else data['hazards']['presets']
        counts = [presets[str(i)][field] for i in (1, 2, 3)]
        assert label+' has '+' / '.join(map(str, counts)) in row
print('PASS native racing density presets, course-specific counts and defaults')
