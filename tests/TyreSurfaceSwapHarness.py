"""Drive the production tyre loop runtime through surface, airborne and skid edges and check no loop stops while audible."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def strip(text):
    return '\n'.join(x for x in text.splitlines() if not x.startswith('#include') and x != '#pragma once')


prefix = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <strings.h>
#include <string>
#include <utility>
#include <vector>
#define _stricmp strcasecmp
#include "drivables/Config.h"
#include "audio/AudioFrameState.h"
#include "audio/TyreAudioState.h"
#include "audio/RotorcraftAudioState.h"
struct NiVector3;
struct Sound {unsigned soundKey=0xFFFFFFFF;};
void Log(const char*,...){}
''' + strip((ROOT / 'audio/SessionAudio.h').read_text()) + strip((ROOT / 'audio/BankLoopRuntime.h').read_text()) + r'''
namespace Drivables {
using SoundHandle=Sound;
unsigned nextKey=1;
struct Voice {std::string path;float db=-100;bool playing=false;};
std::map<unsigned,Voice> voices;
int starts=0,audibleStops=0,stops=0;
void StartLoopFile(SoundHandle* h,const char* path,float v){h->soundKey=nextKey++;voices[h->soundKey]={path,v>0?20*std::log10(v):-100.0f,true};starts++;}
void StopLoopHandle(SoundHandle& h){if(h.soundKey==0xFFFFFFFF)return;Voice& v=voices[h.soundKey];stops++;if(v.playing&&v.db>-60)audibleStops++;v.playing=false;h=Sound();}
void SetLoopVolDb(SoundHandle& h,float db){if(h.soundKey!=0xFFFFFFFF)voices[h.soundKey].db=db;}
void SetLoopPitchPct(SoundHandle&,float){}
bool SoundDisabled(const char* p){return !*p||!strcasecmp(p,"none");}
float Approach(float current,float target,float rate,float dt){float t=rate*dt;if(t>1)t=1;return current+(target-current)*t;}
float Remap(float value,float inA,float inB,float outA,float outB){float t=(value-inA)/(inB-inA);if(t<0)t=0;if(t>1)t=1;return outA+(outB-outA)*t;}
}
int rand(){return 7;}
'''

checks = r'''
using namespace Drivables;
static float Power(SessionAudio::State& s){
 float p=0;Sound* road[]={&s.sndRoad,&s.sndRoadFast,&s.sndRoadDetail,&s.sndRoadOut,&s.sndRoadFastOut,&s.sndRoadDetailOut};
 for(Sound* h:road)if(h->soundKey!=0xFFFFFFFF&&voices[h->soundKey].playing){float g=voices[h->soundKey].db<=-60?0:std::pow(10.0f,voices[h->soundKey].db/20);p+=g*g;}
 return p;
}
int main(){
 Config config;config.sndRoll=1;config.sndRollCap=1;config.mass=1400;
 SessionAudio::State state;
 SessionAudio::MixInput input;input.engineOn=true;input.profileAudio=true;input.speed=10*70.0f;input.load=4000;
 SessionAudio::StartBeds(state,config,true,1,1);
 const float dt=1.0f/74;
 auto run=[&](int frames){for(int i=0;i<frames;i++)SessionAudio::UpdateMix(state,config,input,dt);};
 run(74);
 int startsBefore=starts;float steady=Power(state);
 SessionAudio::SetRoadLoopSurface(state,config,2);run(30);
 bool sameFilesKept=starts==startsBefore;
 float worstPowerStep=0,previous=Power(state);
 auto watch=[&](int frames){for(int i=0;i<frames;i++){SessionAudio::UpdateMix(state,config,input,dt);float p=Power(state);worstPowerStep=std::max(worstPowerStep,std::fabs(p-previous)/steady);previous=p;}};
 SessionAudio::SetRoadLoopSurface(state,config,0);watch(5);
 SessionAudio::SetRoadLoopSurface(state,config,1);watch(4);
 SessionAudio::SetRoadLoopSurface(state,config,0);watch(40);
 bool retired=state.sndRoadOut.soundKey==0xFFFFFFFF&&!state.tyreAudio.surfaceFading;
 float worstDropDb=0;
 auto fall=[&](int frames){for(int i=0;i<frames;i++){float before=Power(state);SessionAudio::UpdateMix(state,config,input,dt);float after=Power(state);
  if(before>1e-4f)worstDropDb=std::max(worstDropDb,after>1e-9f?10*std::log10(before/after):100.0f);}};
 input.airborne=true;fall(30);
 bool airFaded=Power(state)<1e-6f;
 input.airborne=false;run(60);
 input.wheel[0].slipPower=8000;input.wheel[0].surface=0;run(30);
 bool skidding=state.sndDirt.soundKey!=0xFFFFFFFF&&voices[state.sndDirt.soundKey].db>-40;
 input.airborne=true;run(90);
 bool skidGone=state.sndDirt.soundKey==0xFFFFFFFF;
 std::printf("tyre surface swap: same-file surface kept %d, worst crossfade power step %.3f, worst airborne drop %.1f dB, retired %d, airborne fade %d, skid %d->%d, stops %d audible %d, cuts %u\n",
  sameFilesKept,worstPowerStep,worstDropDb,retired,airFaded,skidding,skidGone,stops,audibleStops,SessionAudio::TyreAudibleCuts());
 bool pass=sameFilesKept&&worstPowerStep<0.1f&&worstDropDb<8&&retired&&airFaded&&skidding&&skidGone&&audibleStops==0&&SessionAudio::TyreAudibleCuts()==0;
 std::puts(pass?"PASS":"FAIL");
 return pass?0:1;
}
'''

with tempfile.TemporaryDirectory(prefix='tyre-swap-') as tmp:
    cpp = Path(tmp) / 'test.cpp'
    cpp.write_text(prefix + strip((ROOT / 'audio/BankLoopRuntime.cpp').read_text()) + checks)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']]:
        exe = Path(tmp) / 'test'
        subprocess.run(['g++', '-std=c++17', '-I', str(ROOT), *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
