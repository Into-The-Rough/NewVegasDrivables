"""Replay NPC engine ownership and the production mixer/router with queued native voices."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def body(path):
    return '\n'.join(line for line in (ROOT / path).read_text().splitlines()
                     if not line.startswith(('#include', '#pragma')))


def function(text, name):
    start = text.index(name)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


backend = (ROOT / 'audio/FnvAudioBackend.cpp').read_text()
stub = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "src/NpcEngineAudio.h"
#include "audio/FnvAudioBackend.h"
#include "audio/VehicleAudioRouter.h"
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=int;
struct NiVector3 {float x=0,y=0,z=0;};
struct Cell {void* worldSpace=reinterpret_cast<void*>(1);} exterior,adjacent,interior{nullptr};
struct TESObjectREFR {
 uint32_t refID=0;NiVector3 position;Cell* parentCell=&exterior;
 bool deleted=false,disabled=false,loaded=true;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}
 void* GetRefNiNode(){return loaded?this:nullptr;}
};
struct PlayerCharacter:TESObjectREFR {static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
static TESObjectREFR vehicles[10];
static bool available=true,failAcquire=false;
static unsigned nextKey=1,acquires=0,plays=0,stops=0,positionWrites=0,playerStops=0;
struct NativeVoice {
 std::string path;uint32_t flags=0;NiVector3 position;
 float gain=-1,speed=-1;bool placed=false,queued=false,stopped=false;
};
static std::map<unsigned,NativeVoice> voices;
struct Sound {
 unsigned soundKey=0xFFFFFFFF;
 void Play(){auto& v=voices.at(soundKey);assert(v.placed&&v.gain>=0&&v.speed>0);v.queued=true;++plays;}
 bool IsPlaying(){return soundKey!=0xFFFFFFFF&&voices.at(soundKey).queued&&!voices.at(soundKey).stopped;}
 void SetPos(const NiVector3& at){voices.at(soundKey).position=at;++positionWrites;}
 void SetSpeed(float speed){assert(std::isfinite(speed)&&speed>0);voices.at(soundKey).speed=speed;}
};
struct BSGameSound {enum {kFlag_3D=2,kFlag_UnkBit7=0x80,kFlag_UnkBit8=0x100,kFlag_Loop=0x10};};
struct BSWin32Audio {static void* Get(){return available?reinterpret_cast<void*>(1):nullptr;}};
struct BSAudioManager {
 static BSAudioManager* Get(){static BSAudioManager a;return &a;}
 void InitSoundPath(Sound& h,const char* path,unsigned flags){
  ++acquires;assert(flags==0x192);if(failAcquire)return;
  h.soundKey=nextKey++;voices[h.soundKey].path=path;voices[h.soundKey].flags=flags;
 }
};
namespace Drivables {
 void Log(const char*,...){}
 TESObjectREFR* ResolveVehicleRef(uint32_t id){for(auto& v:vehicles)if(v.refID==id)return &v;return nullptr;}
 namespace VehicleAddons {const std::vector<VehicleAudio::Profile>& AudioProfiles(){static std::vector<VehicleAudio::Profile> p;return p;}}
 namespace SoundPlayback {
  void PlaceSound(Sound& h,const NiVector3& at){h.SetPos(at);voices.at(h.soundKey).placed=true;}
  void SetVolume(Sound& h,float gain){assert(std::isfinite(gain)&&gain>=0&&gain<=1);voices.at(h.soundKey).gain=gain;}
  void StopLoopHandle(bool trace,Sound& h){assert(!trace);if(h.soundKey==0xFFFFFFFF)return;
   auto& v=voices.at(h.soundKey);assert(!v.stopped);v.stopped=true;++stops;h=Sound();}
 }
}
namespace VehicleAudio {
 ParseResult s_registry;
 bool s_registryLoaded=false;
 const Profile* s_selected=nullptr;
 void HardStop(){++playerStops;}
 void ConfigureDevice(){}
 void Log(const char*,...){}
 unsigned SampleFlags(const char*,unsigned flags){return flags;}
'''
stub += function(backend, 'const Profile* LookupProfile(')
stub += function(backend, 'bool LoadRegistry(') + '\n}\n'

tests = r'''
using namespace Drivables;
using namespace Drivables::NpcEngineAudio;
static unsigned Live(){unsigned n=0;for(auto& pair:voices)if(!pair.second.stopped)++n;return n;}
static std::set<unsigned> Keys(uint32_t token){
 std::set<unsigned> result;auto* entry=Find(token);if(!entry)return result;
 for(auto& h:entry->handles)if(h.soundKey!=0xFFFFFFFF)result.insert(h.soundKey);return result;
}
static float TotalGain(uint32_t token){float g=0;for(auto key:Keys(token))g+=voices.at(key).gain;return g;}
int main(int argc,char** argv){
 assert(argc==2);assert(VehicleAudio::LoadRegistry(argv[1]));
 assert(VehicleAudio::s_registry.rejected.empty());
 auto* highwayman=VehicleAudio::LookupProfile("highwayman");
 auto* bike=VehicleAudio::LookupProfile("drivables:motorcycle");assert(highwayman&&bike&&bike!=highwayman);
 VehicleAudio::s_selected=highwayman;unsigned playerBefore=playerStops;
 for(unsigned i=0;i<10;++i){vehicles[i].refID=i+1;vehicles[i].position={float(200+i*200),100,0};}
 VehicleAudio::SessionInput car,bicycle;car.dt=bicycle.dt=1.f/75;
 car.rpm=1800;car.throttle=.7f;car.torqueNorm=.6f;
 bicycle=car;bicycle.rpm=3500;
 uint32_t a=0,b=0;
 for(unsigned i=0;i<90;++i){Update(a,1,"highwayman",true,car);Update(b,2,"motorcycle",true,bicycle);}
 assert(a&&b&&a!=b&&TotalGain(a)>0&&TotalGain(b)>0);
 auto carKeys=Keys(a),bikeKeys=Keys(b);assert(!carKeys.empty()&&!bikeKeys.empty());
 for(auto key:carKeys){assert(!bikeKeys.count(key));assert(voices[key].queued&&voices[key].placed);}
 for(auto key:bikeKeys)assert(voices[key].queued&&voices[key].placed);
 assert(VehicleAudio::s_selected==highwayman&&playerStops==playerBefore);
 unsigned before=acquires;
 for(unsigned i=0;i<150;++i){Update(a,1,"highwayman",true,car);Update(b,2,"motorcycle",true,bicycle);}
 assert(acquires==before);
 vehicles[0].position.x+=300;for(unsigned i=0;i<8;++i)Update(a,1,"highwayman",true,car);
 for(auto key:Keys(a))assert(voices[key].position.x==vehicles[0].position.x);
 before=acquires;float bikeGain=TotalGain(b);
 for(unsigned i=0;i<30;++i)Pause(1,car.dt);
 assert(TotalGain(a)==0&&TotalGain(b)==bikeGain&&acquires==before);
 for(unsigned i=0;i<30;++i)Update(a,1,"highwayman",true,car);
 assert(TotalGain(a)>0&&acquires==before);
 uint32_t oldA=a;Stop(a);assert(!a&&Find(b)&&!Find(oldA));
 for(auto key:carKeys)assert(voices[key].stopped);
 for(auto key:bikeKeys)assert(!voices[key].stopped);
 before=stops;Stop(oldA);assert(stops==before);
 puts("PASS simultaneous profiles, queued voices, position updates, pause/resume and independent teardown");

 vehicles[0].position.x=3600;Update(a,1,"highwayman",true,car);assert(!a);
 vehicles[0].position.x=3000;Update(a,1,"highwayman",true,car);assert(a);
 vehicles[0].position.x=3600;Update(a,1,"highwayman",true,car);assert(a);
 vehicles[0].position.x=4100;Update(a,1,"highwayman",true,car);assert(!a&&Find(b));
 vehicles[0].position.x=500;Update(a,1,"highwayman",true,car);assert(a);
 vehicles[0].parentCell=&adjacent;Update(a,1,"highwayman",true,car);assert(a);
 vehicles[0].parentCell=&interior;Update(a,1,"highwayman",true,car);assert(!a);
 vehicles[0].parentCell=&exterior;Update(a,1,"highwayman",true,car);assert(a);
 vehicles[0].loaded=false;Update(a,1,"highwayman",true,car);assert(!a);
 vehicles[0].loaded=true;Update(a,1,"highwayman",true,car);assert(a);
 vehicles[0].disabled=true;Update(a,1,"highwayman",true,car);assert(!a);
 vehicles[0].disabled=false;Update(a,1,"highwayman",true,car);assert(a);
 vehicles[0].deleted=true;Update(a,1,"highwayman",true,car);assert(!a);
 vehicles[0].deleted=false;Update(a,1,"highwayman",true,car);assert(a);
 oldA=a;Update(a,3,"motorcycle",true,bicycle);assert(a!=oldA&&!Find(oldA)&&Find(a)->vehicleID==3);
 oldA=a;uint32_t replacement=0;Update(replacement,3,"motorcycle",true,bicycle);
 assert(replacement&&replacement!=oldA&&!Find(oldA));
 before=stops;Stop(oldA);assert(stops==before&&Find(replacement));
 Update(replacement,3,"missing-profile",true,bicycle);assert(!replacement);
 puts("PASS distance hysteresis, adjacent cells, lost scene/actor, replacement and stale copied tokens");

 Reset();assert(!Live());uint32_t tokens[10]={};
 for(unsigned i=0;i<kCapacity;++i){vehicles[i].position={float(1000+i*400),0,0};Update(tokens[i],i+1,"highwayman",true,car);assert(tokens[i]);}
 vehicles[kCapacity].position={3300,0,0};Update(tokens[kCapacity],kCapacity+1,"motorcycle",true,bicycle);assert(!tokens[kCapacity]);
 uint32_t farToken=tokens[kCapacity-1];vehicles[kCapacity].position={100,0,0};
 Update(tokens[kCapacity],kCapacity+1,"motorcycle",true,bicycle);
 assert(tokens[kCapacity]&&!Find(farToken));
 before=stops;Stop(farToken);assert(stops==before&&Find(tokens[kCapacity]));
 assert(Live()<=kCapacity*VehicleAudio::kDeviceSlots);
 Reset();assert(!Live());
 vehicles[0].position={500,0,0};a=0;failAcquire=true;
 for(unsigned i=0;i<90;++i)Update(a,1,"highwayman",true,car);
 before=acquires;for(unsigned i=0;i<90;++i)Update(a,1,"highwayman",true,car);
 assert(acquires==before&&!Live());failAcquire=false;Stop(a);
 Update(a,1,"highwayman",true,car);assert(Live());oldA=a;
 assert(VehicleAudio::LoadRegistry(argv[1]));assert(!Live()&&!Find(oldA));
 Update(a,1,"highwayman",true,car);assert(a&&a!=oldA&&Live());
 before=stops;Stop(oldA);assert(stops==before&&Find(a));
 Reset();assert(!Live());
 std::printf("PASS bounded nearest engines, failed acquire suppression and registry invalidation; storage %zu bytes\n",sizeof(s_entries));
}
'''

with tempfile.TemporaryDirectory(prefix='npc-engine-audio-') as directory:
    path = Path(directory)
    source = path / 'harness.cpp'
    source.write_text(stub + body('src/NpcEngineAudio.cpp') + tests)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
        binary = path / 'harness'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(source),
                        str(ROOT / 'audio/VehicleAudioProfile.cpp'), str(ROOT / 'audio/VehicleAudioMixer.cpp'),
                        str(ROOT / 'audio/VehicleAudioRouter.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary), str(ROOT / 'config/NewVegasDrivablesAudio.ini')], check=True)
