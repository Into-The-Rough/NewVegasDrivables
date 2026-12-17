#!/usr/bin/env python3
"""Check production cue routing against native sound flags and follow-before-play contracts."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'audio/SoundPlayback.cpp').read_text()


def function(signature):
    start = source.index(signature)
    opening = source.index('{', start)
    end, depth = opening + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#define __thiscall
using UInt32 = unsigned;
#include "audio/SoundPlayback.h"
struct NiVector3 { float x, y, z; };
struct NiNode { NiVector3 world{100,200,300}; const NiVector3& WorldTranslate(){return world;} };
struct TESObjectREFR { NiNode* root=nullptr; NiNode* GetRefNiNode(){return root;} };
struct Session { bool passiveMotion=false; } s_playerSession, npcSession;
Session* s_cur=&s_playerSession;
bool s_aiDriving=false, s_driving=false;
float loadGain=1;
float s_aiAudioGain=1;
UInt32 s_vehRefID=77;
TESObjectREFR vehicle;
TESObjectREFR* resolved=&vehicle;
TESObjectREFR* ResolveVehicleRef(unsigned){return resolved;}
bool SoundDisabled(const char* path){return !*path || !std::strcmp(path,"none");}
void Log(const char*,...){}
struct Call {
 unsigned flags=0, acquired=0, played=0, positioned=0, distances=0, pitch=0;
 float gain=1, nearDistance=0, farDistance=0;
 NiNode* follow=nullptr;
 NiVector3 at{};
 std::string order;
} call;
bool managerAvailable=true, failAcquire=false, failPick=false;
struct Sound {
 unsigned soundKey=0xffffffff;
 void SetPos(const NiVector3& at);
 void SetNiNode(NiNode* node){assert(soundKey!=0xffffffff);call.follow=node;call.order+='f';}
 void SetSpeed(float){++call.pitch;}
};
using SoundHandle=Sound;
struct BSWin32Audio {
 static BSWin32Audio* Get(){static BSWin32Audio a;return managerAvailable?&a:nullptr;}
};
struct BSAudioManager {
 static BSAudioManager* Get(){static BSAudioManager a;return &a;}
 void InitSoundPath(SoundHandle& h,const char*,unsigned flags){
  ++call.acquired;call.flags=flags;call.order+='i';if(!failAcquire)h.soundKey=123;
 }
};
bool PickSoundFile(BSWin32Audio* audio,const char*,char (&path)[260]){
 if(!audio||failPick)return false;
 std::strcpy(path,"Data\\Sound\\fx\\drivables\\variants\\test.wav");return true;
}
void Position(SoundHandle*,float x,float y,float z){++call.positioned;call.at={x,y,z};call.order+='p';}
void Sound::SetPos(const NiVector3& at){Position(this,at.x,at.y,at.z);}
void Distance(SoundHandle*,float nearDistance,float farDistance){
 ++call.distances;call.nearDistance=nearDistance;call.farDistance=farDistance;call.order+='d';
}
void Volume(SoundHandle*,float gain){call.gain=gain;call.order+='v';}
bool Play(SoundHandle* h,bool immediate){assert(h->soundKey!=0xffffffff&&!immediate);++call.played;call.order+='s';return true;}
const uintptr_t kAddr_SoundSetPosition=(uintptr_t)&Position,kAddr_SoundSetMinMaxDistance=(uintptr_t)&Distance;
const uintptr_t kAddr_SoundSetVolume=(uintptr_t)&Volume,kAddr_SoundPlay=(uintptr_t)&Play;
constexpr unsigned kSoundFlagsOneShot=0x101,kSoundFlagsOneShot3D=0x182;
constexpr float kListenerNearDistance=300,kListenerFarDistance=4000;
namespace StartupTrace {
 void Track(unsigned,const char*,const char*,float){}
 void Event(unsigned,const char*){}
 void Backfire(unsigned,unsigned,bool,bool,float,bool){}
}
namespace Drivables::HorseVoice { const char* Route(TESObjectREFR*,const char* path,char(&)[260],bool=false){return path;} }
namespace Drivables::SoundPlayback {
FUNCTIONS
}
Drivables::SoundPlayback::Source Source(){return {s_vehRefID,s_aiDriving,s_driving,s_cur->passiveMotion,s_aiAudioGain,loadGain,s_cur==&s_playerSession};}
void PlayOneShotVol(const char* file,float vol,const NiVector3* at){Drivables::SoundPlayback::PlayOneShotVol(Source(),file,vol,at);}
void PlayRandomFromFolder(const char* folder,float vol,const NiVector3* at){Drivables::SoundPlayback::PlayRandomFromFolder(Source(),folder,vol,at);}
void PlayAttachedVehicleSound(const char* path,float vol){Drivables::SoundPlayback::PlayAttachedVehicleSound(Source(),path,vol);}
void PlayAttachedVehicleSoundFixedPitch(const char* path,float vol){Drivables::SoundPlayback::PlayAttachedVehicleSound(Source(),path,vol,false);}
void Reset(){
 call={};s_cur=&s_playerSession;s_playerSession={};npcSession={};s_aiDriving=false;
 s_aiAudioGain=1;managerAvailable=true;failAcquire=failPick=false;resolved=&vehicle;
}
void CheckFollow(NiNode& node){
 assert(call.flags==0x182&&call.follow==&node&&call.played==1);
 assert(call.positioned==1&&call.at.x==node.world.x&&call.at.z==node.world.z);
 assert(call.distances==1&&call.nearDistance==300&&call.farDistance==4000);
 assert(call.order.find('f')<call.order.find('s'));
}
int main(){
 NiNode node;vehicle.root=&node;
 const char* file="Data\\Sound\\fx\\drivables\\motorcycle\\drama\\bang.wav";
 const char* folder="Data\\Sound\\fx\\drivables\\variants\\";
 for(const char* path:{file,folder}){
  Reset();s_aiAudioGain=.02f;PlayAttachedVehicleSound(path,.6f);
  assert(call.flags==0x101&&call.played==1&&!call.follow&&!call.positioned&&!call.distances);
  assert(std::fabs(call.gain-.6f)<.0001f&&s_aiAudioGain==.02f);
  Reset();s_cur=&npcSession;s_aiDriving=true;s_aiAudioGain=.02f;
  PlayAttachedVehicleSound(path,.6f);CheckFollow(node);
  assert(std::fabs(call.gain-.6f)<.0001f&&s_aiAudioGain==.02f);
  Reset();s_cur=&npcSession;npcSession.passiveMotion=true;
  PlayAttachedVehicleSound(path,.6f);CheckFollow(node);
  Reset();s_playerSession.passiveMotion=true;
  PlayAttachedVehicleSound(path,.6f);CheckFollow(node);
  Reset();s_cur=&npcSession;resolved=nullptr;PlayAttachedVehicleSound(path,1);
  assert(!call.acquired&&!call.played);
  Reset();s_cur=&npcSession;vehicle.root=nullptr;PlayAttachedVehicleSound(path,1);
  assert(!call.acquired&&!call.played);vehicle.root=&node;
  Reset();failAcquire=true;PlayAttachedVehicleSound(path,1);
  assert(!call.played&&!call.follow&&!call.positioned);
  Reset();managerAvailable=false;PlayAttachedVehicleSound(path,1);assert(!call.acquired);
 }
 Reset();PlayAttachedVehicleSoundFixedPitch(folder,.7f);assert(!call.pitch&&call.played==1);
 Reset();PlayAttachedVehicleSound(folder,.7f);assert(call.pitch==1);
 Reset();failPick=true;PlayAttachedVehicleSound(folder,1);assert(!call.acquired);
 Reset();PlayAttachedVehicleSound(nullptr,1);PlayAttachedVehicleSound("",1);PlayAttachedVehicleSound("none",1);
 assert(!call.acquired);
 NiVector3 impact{9,8,7};
 Reset();s_aiAudioGain=.5f;PlayOneShotVol(file,.6f,&impact);
 assert(call.flags==0x182&&!call.follow&&call.at.x==9&&std::fabs(call.gain-.3f)<.0001f);
 Reset();PlayRandomFromFolder(folder,.6f,&impact);
 assert(call.flags==0x182&&!call.follow&&call.at.x==9&&call.pitch==1);
 Reset();PlayOneShotVol(file,.6f,nullptr);assert(call.flags==0x101&&!call.positioned&&!call.follow);
 std::puts("PASS vehicle cue routes: player 2D, NPC/coasting follow-3D, native distances, independent gains, failures, fixed impacts");
}
'''
signatures = [
    'static const char* MountCue(', 'void PlaceSound(', 'static void PlayOneShotVolMode(',
    'void PlayOneShotVol(', 'static void PlayRandomFromFolderMode(',
    'void PlayRandomFromFolder(', 'void PlayAttachedVehicleSound(',
]
fixture = fixture.replace('FUNCTIONS', '\n'.join(function(s) for s in signatures))
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'routing.cpp').write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', '-I', str(ROOT), str(path / 'routing.cpp'),
                    '-o', str(path / 'routing')], check=True)
    subprocess.run([str(path / 'routing')], check=True)
