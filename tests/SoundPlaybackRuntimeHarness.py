#!/usr/bin/env python3
"""Replay native sound ownership and call order against the frozen production core."""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BASELINE = "78c93a79"
old = subprocess.check_output(["git", "show", f"{BASELINE}:Drivables.cpp"], cwd=ROOT, text=True)
live = (ROOT / "audio/SoundPlayback.cpp").read_text()


def block(source, signature):
    start = source.index(signature)
    end, depth = source.index("{", start) + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


constants = old[old.index("\tconstexpr UInt32 kAddr_AudioGetHandle"):
                old.index("\n\tconstexpr float kClutchVolume")]
history = old[old.index("\tstruct SoundFolderHistory"):
              old.index("\n\tstatic void PlayRandomFromFolderMode(")]
signatures = ["static void PlaceSound(", "static void PlayOneShotVolMode(",
              "void PlayOneShotVol(", "static void PlayRandomFromFolderMode(",
              "void PlayRandomFromFolder(", "static void PlayVehicleSoundMode(",
              "void PlayVehicleSound(", "static void PlayAttachedVehicleSoundMode(",
              "void PlayAttachedVehicleSound(", "static void PlayAttachedVehicleSoundFixedPitch(",
              "void StartLoopFile(", "void StopLoopHandle(", "static float DbToLin(",
              "void SetLoopVolDb(", "void SetLoopPitchPct(", "static void StartLoop3DAt("]
legacy = ("namespace Legacy {\n" + constants + "\n" + history + "\n"
          + "\n".join(block(old, signature) for signature in signatures) + "\n}\n")
current = live[live.index("namespace Drivables::SoundPlayback"):]
#mount cue routing is replayed by HorseVoiceHarness, this replay keeps the frozen resolve order
route = "HorseVoice::Route(ResolveVehicleRef(source.vehicleID), path, out)"
assert route in current
current = current.replace(route, "HorseVoice::Route(nullptr, path, out)")
assert all(name in current for name in ["void StartLoopFile(", "void PlayVehicleSound(",
                                       "struct SoundFolderHistory", "void SetLoopVolDb("])
assert "s_cur" not in current and "CoreState.h" not in live


def stub_addresses(source):
    mappings = {"0xAD7480": "AcquireLoop", "0xAD8830": "Play", "0xAD89E0": "Volume",
                "0xAD8B60": "Position", "0xAD8BE0": "Distance", "0xAD88F0": "Stop"}
    for address, target in mappings.items():
        source = re.sub(r"\b" + address + r"\b", "(uintptr_t)&" + target, source)
    source = re.sub(r"constexpr UInt32 (kAddr_\w+)", r"const uintptr_t \1", source)
    return source


fixture = r'''
#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#ifdef _MSC_VER
#define NATIVE_CALL __fastcall
#define NATIVE_EDX , void*
#define NATIVE_DUMMY , nullptr
#else
#include <strings.h>
#define __thiscall
#define NATIVE_CALL
#define NATIVE_EDX
#define NATIVE_DUMMY
#define _stricmp strcasecmp
template<size_t N> void strcpy_s(char (&out)[N],const char* value){assert(std::strlen(value)<N);std::strcpy(out,value);}
#endif
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include "internal/base_defs.h"
#else
using UInt32=unsigned;
#endif
struct NiVector3 { float x=0,y=0,z=0; };
struct NiNode {
    unsigned id=1;
    NiVector3 world{100,200,300};
    const NiVector3& WorldTranslate(){return world;}
};
struct TESObjectREFR {
    unsigned refID=77;
    NiVector3 position{500,200,300};
    NiNode* root=nullptr;
    NiNode* GetRefNiNode();
};
struct PlayerCharacter { NiVector3 position; static PlayerCharacter* GetSingleton(); };
struct Bank { UInt32 id=77; bool ai=false,driving=false,passiveMotion=false;float gain=1,load=1; } player,npc;
Bank* active=&player;
std::vector<std::string> calls;
unsigned mutation=0,pickerCalls=0,nextKey=1;
bool managerAvailable=true,playerAvailable=true,resolveAvailable=true,failAcquire=false,acceptPlay=true,failPick=false;
NiNode node;
TESObjectREFR vehicle;
PlayerCharacter pc;
void Note(const char* format,...){char text[1024];va_list args;va_start(args,format);std::vsnprintf(text,sizeof text,format,args);va_end(args);calls.emplace_back(text);}
void Mutate(unsigned stage){
    if(mutation!=stage)return;
    active->gain=.37f;active->load=.21f;active->ai=!active->ai;
    active->driving=!active->driving;active->id=91;active->passiveMotion=!active->passiveMotion;
}
NiNode* TESObjectREFR::GetRefNiNode(){Note("root %u",root?root->id:0);return root;}
PlayerCharacter* PlayerCharacter::GetSingleton(){Note("player");return playerAvailable?&pc:nullptr;}
TESObjectREFR* ResolveVehicleRef(unsigned id){Note("resolve %u",id);Mutate(2);return resolveAvailable?&vehicle:nullptr;}
TESObjectREFR* ResolveVehicleRef(){return ResolveVehicleRef(active->id);}
float PlayerLoadAudioGain(){return active->load;}
bool SoundDisabled(const char* path){return !path[0]||!_stricmp(path,"none");}
void Log(const char* format,...){char text[1024];va_list args;va_start(args,format);std::vsnprintf(text,sizeof text,format,args);va_end(args);Note("log %s",text);}
struct Sound {
    unsigned soundKey=~0u;unsigned char byte04=0;unsigned unk08=0;
    void SetPos(const NiVector3& at);
    void SetNiNode(NiNode* follow){Note("follow %u %u",soundKey,follow->id);Mutate(4);}
    void SetSpeed(float speed){Note("speed %u %.9g",soundKey,speed);Mutate(7);}
};
using SoundHandle=Sound;
void NATIVE_CALL Position(Sound* h NATIVE_EDX,float x,float y,float z){Note("position %u %.9g %.9g %.9g",h->soundKey,x,y,z);Mutate(5);}
void Sound::SetPos(const NiVector3& at){Position(this NATIVE_DUMMY,at.x,at.y,at.z);}
void NATIVE_CALL Distance(Sound* h NATIVE_EDX,float nearDistance,float farDistance){Note("distance %u %.9g %.9g",h->soundKey,nearDistance,farDistance);}
void NATIVE_CALL Volume(Sound* h NATIVE_EDX,float gain){Note("volume %u %.9g",h->soundKey,gain);Mutate(6);}
bool NATIVE_CALL Play(Sound* h NATIVE_EDX,bool immediate){Note("play %u %u",h->soundKey,immediate);h->unk08=1;Mutate(8);return acceptPlay;}
bool NATIVE_CALL Stop(Sound* h NATIVE_EDX){Note("stop %u",h->soundKey);h->unk08=2;Mutate(9);return true;}
bool Pick(char* path){
    Note("pick %s",path);++pickerCalls;Mutate(1);
    if(failPick && pickerCalls%2)return false;
    std::strcat(path,pickerCalls%3?"same.wav":"other.wav");return true;
}
struct BSWin32Audio {
    bool (*PickSoundFileFromFolder)(char*)=Pick;
    static BSWin32Audio* Get(){static BSWin32Audio audio;Note("audio");return managerAvailable?&audio:nullptr;}
};
struct BSGameSound { enum {kFlag_2D=1,kFlag_3D=2,kFlag_UnkBit7=0x80,kFlag_UnkBit8=0x100,kFlag_Loop=0x10}; };
struct BSAudioManager {
    static BSAudioManager* Get(){static BSAudioManager a;Note("manager");return &a;}
    void InitSoundPath(Sound& h,const char* path,unsigned flags){Note("shot %s %x",path,flags);if(!failAcquire)h.soundKey=nextKey++;Mutate(3);}
};
void NATIVE_CALL AcquireLoop(void* audio NATIVE_EDX,Sound* h,const char* path,unsigned flags,void* optional){
    assert(audio&&!optional);Note("loop %s %x",path,flags);
    if(!failAcquire)h->soundKey=nextKey++;Mutate(3);
}
const uintptr_t kAddr_SoundSetVolume=(uintptr_t)&Volume,kAddr_SoundStop=(uintptr_t)&Stop;
namespace StartupTrace {
void Track(unsigned key,const char* path,const char* kind,float gain){Note("track %u %s %s %.9g",key,path,kind,gain);}
void Gain(unsigned key,float gain){Note("gain %u %.9g",key,gain);}
void Event(unsigned key,const char* event,bool stop=false){Note("event %u %s %u",key,event,stop);}
void Backfire(unsigned key,unsigned id,bool bang,bool accepted,float gain,bool spatial){Note("backfire %u %u %u %u %.9g %u",key,id,bang,accepted,gain,spatial);}
}
#include "audio/SoundPlayback.h"
#define s_cur active
#define s_playerSession player
#define s_aiDriving active->ai
#define s_driving active->driving
#define s_vehRefID active->id
#define s_aiAudioGain active->gain
LEGACY
#undef s_cur
#undef s_playerSession
#undef s_aiDriving
#undef s_driving
#undef s_vehRefID
#undef s_aiAudioGain
namespace Drivables::HorseVoice { const char* Route(TESObjectREFR*,const char* path,char(&)[260],bool=false){return path;} }
CURRENT
Drivables::SoundPlayback::Source Source(){
    Drivables::SoundPlayback::Source source{active->id,active->ai,active->driving,active->passiveMotion,active->gain,active->load,active==&player};
    assert(&source.vehicleID==&active->id && &source.ai==&active->ai && &source.driving==&active->driving);
    assert(&source.passive==&active->passiveMotion && &source.bankGain==&active->gain && &source.loadGain==&active->load);
    return source;
}
void Compare(const Bank& a,const Bank& b){
    assert(a.id==b.id&&a.ai==b.ai&&a.driving==b.driving&&a.passiveMotion==b.passiveMotion);
    assert(a.gain==b.gain&&a.load==b.load);
}
void CompareHistory(){
    assert(Legacy::s_soundFolderHistoryReplace==Drivables::SoundPlayback::s_soundFolderHistoryReplace);
    for(unsigned i=0;i<32;++i){
        assert(!std::strcmp(Legacy::s_soundFolderHistory[i].folder,Drivables::SoundPlayback::s_soundFolderHistory[i].folder));
        assert(!std::strcmp(Legacy::s_soundFolderHistory[i].last,Drivables::SoundPlayback::s_soundFolderHistory[i].last));
    }
}
int main(){
    vehicle.root=&node;
    const char* file="Data\\Sound\\fx\\drivables\\motorcycle\\drama\\bang.wav";
    NiVector3 at{10,20,30};
    unsigned totalCalls=0;
    for(unsigned episode=0;episode<3600;++episode){
        unsigned route=episode%12;
        unsigned variant=episode/12;
        active=variant%2?&player:&npc;
        *active={77,variant%3==0,variant%5!=0,variant%7==0,(variant%11)*.1f,(variant%13)*.08f};
        Bank before=*active;
        managerAvailable=variant%17!=0;playerAvailable=variant%19!=0;resolveAvailable=variant%23!=0;
        failAcquire=variant%29==0;acceptPlay=variant%31!=0;failPick=variant%37==0;
        mutation=(variant+route)%11;
        vehicle.root=variant%41?&node:nullptr;
        vehicle.position.x=(variant%31)*180.0f;
        char folder[260];std::snprintf(folder,sizeof folder,variant%4?"Data\\Sound\\fx\\drivables\\variants%u\\":"data\\sound\\fx\\drivables\\variants%u\\",(variant/3)%43);
        const char* path=variant%2?folder:file;
        if(variant%47==0)path="none";else if(variant%53==0)path="";
        if(variant%59==0&&(route==0||route==2||route==3))path=nullptr;
        if(variant%61==0)path="Data\\Sound\\fx\\drivables\\hap_horse\\test.wav";
        float volume=(variant%16)*.1f;
        float db=(int)(variant%90)-70.0f;
        Sound initial;if(variant%3)initial.soundKey=55;
        Sound oldHandle=initial,newHandle=initial;
        unsigned pickBefore=pickerCalls;
        calls.clear();nextKey=1;std::srand(episode);
        switch(route){
        case 0:Legacy::PlayOneShotVol(path,volume,variant%4?&at:nullptr);break;
        case 1:Legacy::PlayRandomFromFolderMode(folder,volume,variant%4?&at:nullptr,variant%4!=0);break;
        case 2:Legacy::PlayAttachedVehicleSoundMode(path,volume,variant%4!=0);break;
        case 3:Legacy::StartLoopFile(&oldHandle,path,volume);break;
        case 4:Legacy::PlayVehicleSoundMode(path,volume,variant%4!=0);break;
        case 5:Legacy::SetLoopVolDb(oldHandle,db);break;
        case 6:Legacy::SetLoopPitchPct(oldHandle,db);break;
        case 7:Legacy::StopLoopHandle(oldHandle);break;
        case 8:Note("listener %.9g",Legacy::ListenerGainTo(at));break;
        case 9:Legacy::StartLoop3DAt(&oldHandle,path,volume,at);break;
        case 10:((void(__thiscall*)(SoundHandle*,float,float,float))Legacy::kAddr_SoundSetPosition)(&oldHandle,at.x,at.y,at.z);break;
        case 11:((void(__thiscall*)(SoundHandle*,float))kAddr_SoundSetVolume)(&oldHandle,volume);break;
        }
        auto expected=calls;Bank after=*active;unsigned expectedPicks=pickerCalls,expectedKeys=nextKey;
        *active=before;pickerCalls=pickBefore;nextKey=1;std::srand(episode);calls.clear();
        namespace S=Drivables::SoundPlayback;
        //the replay holds every learned folder list closed, so the native picker answers as it did before
        for(auto& h:S::s_soundFolderHistory)h.quiet=0;
        switch(route){
        case 0:S::PlayOneShotVol(Source(),path,volume,variant%4?&at:nullptr);break;
        case 1:S::PlayRandomFromFolder(Source(),folder,volume,variant%4?&at:nullptr,variant%4!=0);break;
        case 2:S::PlayAttachedVehicleSound(Source(),path,volume,variant%4!=0);break;
        case 3:S::StartLoopFile(Source(),&newHandle,path,volume);break;
        case 4:S::PlayVehicleSound(Source(),path,volume,variant%4!=0);break;
        case 5:S::SetLoopVolDb(Source(),newHandle,db);break;
        case 6:S::SetLoopPitchPct(newHandle,db);break;
        case 7:S::StopLoopHandle(!active->ai,newHandle);break;
        case 8:Note("listener %.9g",S::ListenerGainTo(at));break;
        case 9:S::StartLoop3DAt(&newHandle,path,volume,at);break;
        case 10:S::SetPosition(newHandle,at);break;
        case 11:S::SetVolume(newHandle,volume);break;
        }
        if(calls!=expected){std::fprintf(stderr,"episode %u\n",episode);for(auto& c:expected)std::fprintf(stderr,"old %s\n",c.c_str());for(auto& c:calls)std::fprintf(stderr,"new %s\n",c.c_str());std::abort();}
        Compare(after,*active);CompareHistory();
        assert(oldHandle.soundKey==newHandle.soundKey&&oldHandle.byte04==newHandle.byte04&&oldHandle.unk08==newHandle.unk08);
        assert(expectedPicks==pickerCalls&&expectedKeys==nextKey);totalCalls+=(unsigned)calls.size();
    }
    assert(totalCalls>10000);
    {
        //a folder whose native picks stop turning up new files answers from its learned list, without repeats,
        //and asks the native picker again after sixteen learned picks
        namespace S=Drivables::SoundPlayback;
        managerAvailable=true;failPick=false;mutation=99;
        char path[260],previous[260]="";
        const char* learn="Data\\Sound\\fx\\drivables\\learned\\";
        int native=0;
        for(;native<64;++native){unsigned before=pickerCalls;assert(S::PickFromFolder(learn,path));if(pickerCalls==before)break;}
        assert(native<64);
        std::strcpy(previous,path);
        for(int i=0;i<15;++i){
            unsigned before=pickerCalls;assert(S::PickFromFolder(learn,path));
            assert(pickerCalls==before&&std::strcmp(path,previous));std::strcpy(previous,path);
        }
        unsigned before=pickerCalls;assert(S::PickFromFolder(learn,path));assert(pickerCalls>before);
    }
    {
        //a cue loop is a 2d loop at its own level, played once its level is set
        namespace S=Drivables::SoundPlayback;
        managerAvailable=true;failAcquire=false;calls.clear();
        Sound cue;
        assert(S::StartCueLoop(cue,"Data\\Sound\\fx\\drivables\\siren.wav",-6)&&cue.soundKey!=~0u);
        std::string order;for(auto& c:calls)order+=c+"|";
        size_t shot=order.find("shot Data\\Sound\\fx\\drivables\\siren.wav 111"),volume=order.find("volume "),play=order.find("play ");
        assert(shot!=std::string::npos&&volume>shot&&play>volume&&order.find("0.501187")!=std::string::npos);
        failAcquire=true;Sound missing;assert(!S::StartCueLoop(missing,"x.wav",-6));
        failAcquire=false;managerAvailable=false;Sound silent;assert(!S::StartCueLoop(silent,"x.wav",-6));
        managerAvailable=true;Sound none;assert(!S::StartCueLoop(none,"",-6)&&!S::StartCueLoop(none,nullptr,-6));
    }
    std::printf("PASS sound playback: 3600 episodes, %u ordered calls, folder eviction/retry, cue loop level, trace/fade/gain timing, failures, player/AI/coast and live scalar mutation\n",totalCalls);
}
'''

native = "--native" in sys.argv
work = ROOT / "build/core_to_5000/sound_playback"
if native:
    work.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix="sound-playback-", dir=work if native else None) as temporary:
    cpp = Path(temporary) / "replay.cpp"
    cpp.write_text(fixture.replace("LEGACY", stub_addresses(legacy)).replace("CURRENT", stub_addresses(current)))
    for name, flags in [] if native else [
        ("optimized", ["-O2"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ]:
        binary = Path(temporary) / name
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++17", *flags,
                        "-I", str(ROOT), str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
    if native:
        def windows(path):
            return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()

        for name, flags in [("win32", ["/O2"]), ("win32_rtc", ["/Od", "/RTC1"])]:
            binary = Path(temporary) / (name + ".exe")
            bat = Path(temporary) / (name + ".bat")
            command = subprocess.list2cmdline([
                "cl", "/nologo", "/std:c++17", "/EHsc", *flags, "/I" + windows(ROOT),
                windows(cpp), "/Fe:" + windows(binary)])
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community'
                           '\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
                           + command + '\nexit /b %errorlevel%\n')
            subprocess.run(["/mnt/c/Windows/System32/cmd.exe", "/c", windows(bat)],
                           cwd=temporary, check=True)
            subprocess.run([str(binary)], check=True)
