"""Exercise the production horn and startup observer with asynchronous engine stubs."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def body(name):
    return "\n".join(line for line in (ROOT / "audio" / name).read_text().splitlines()
                     if not line.startswith("#include"))


stub = r'''
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include "audio/StartupTrace.h"
#include "audio/VehicleHorn.h"
static unsigned now=0, nextKey=1, acquisitions=0, plays=0, stops=0, fades=0, queries=0;
static unsigned fadeKey=0, fadeMs=0, stopKey=0;
static unsigned lastFlags=0;
static bool available=true, fail=false, playing[256]={};
static std::vector<std::string> logs;
unsigned GetTickCount(){return now;}
void Log(const char* format,...){char text[1024];va_list args;va_start(args,format);
    vsnprintf(text,sizeof text,format,args);va_end(args);logs.emplace_back(text);}
bool contains(const char* text){for(const auto& line:logs)if(line.find(text)!=std::string::npos)return true;return false;}
struct Sound {
    unsigned soundKey=0xFFFFFFFF; unsigned char success=0; unsigned state=0;
    void Play(){++plays;state=1;}
    bool IsPlaying(){++queries;assert(!success);return playing[soundKey];}
};
struct BSWin32Audio{static void* Get(){return available?reinterpret_cast<void*>(1):nullptr;}};
struct BSGameSound {enum {kFlag_2D=1,kFlag_UnkBit8=0x100,kFlag_Loop=0x10};};
struct BSAudioManager {
    static BSAudioManager* Get(){static BSAudioManager manager;return &manager;}
    void InitSoundPath(Sound& sound,const char*,unsigned flags){
        ++acquisitions;assert(flags==0x111||flags==0x101);lastFlags=flags;if(!fail)sound.soundKey=nextKey++;
    }
};
static float lastDb=0;
namespace Drivables::SoundPlayback {
bool StartCue(Sound& sound,const char* path,float db,bool loop){
    if(!path||!*path||!BSWin32Audio::Get())return false;
    BSAudioManager::Get()->InitSoundPath(sound,path,BSGameSound::kFlag_2D|BSGameSound::kFlag_UnkBit8|(loop?BSGameSound::kFlag_Loop:0));
    if(sound.soundKey==0xFFFFFFFF)return false;
    lastDb=db;sound.Play();return true;
}
bool StartCueLoop(Sound& sound,const char* path,float db){return StartCue(sound,path,db,true);}
bool PickFromFolder(const char* folder,char (&path)[260]){snprintf(path,sizeof path,"%spicked.wav",folder);return true;}
}
template<class R>R ThisCall(unsigned address,Sound* sound){
    assert(address==0xAD88F0);++stops;stopKey=sound->soundKey;return true;
}
template<class R>R ThisCall(unsigned address,Sound* sound,unsigned milliseconds){
    assert(address==0xAD8DA0);++fades;fadeKey=sound->soundKey;fadeMs=milliseconds;
    sound->soundKey=0xFFFFFFFF;return true;
}
'''

tests = r'''
int main(){
    assert(VehicleHorn::Press(1,"horn_loop.wav",nullptr,-6));
    assert(VehicleHorn::Looping()&&acquisitions==1&&plays==1&&lastDb==-6);
    for(unsigned frame=0;frame<600;++frame)assert(!VehicleHorn::Press(1,"horn_loop.wav",nullptr,-6));
    assert(acquisitions==1&&plays==1&&queries==0);
    VehicleHorn::Release();
    assert(!VehicleHorn::Looping()&&fades==1&&fadeKey==1&&fadeMs==40);
    VehicleHorn::Release();assert(fades==1);
    assert(VehicleHorn::Press(1,"horn_loop.wav",nullptr,-6)&&acquisitions==2);
    VehicleHorn::Reset();assert(stops==1&&stopKey==2&&!VehicleHorn::Looping());
    assert(VehicleHorn::Press(1,"horn_loop.wav",nullptr,-6));
    assert(VehicleHorn::Press(2,"other_loop.wav",nullptr,-6)&&stops==2&&acquisitions==4);
    VehicleHorn::Reset();
    unsigned before=acquisitions;
    assert(VehicleHorn::Press(3,nullptr,nullptr,-6)&&!VehicleHorn::Looping());
    assert(!VehicleHorn::Press(3,nullptr,nullptr,-6)&&acquisitions==before);
    VehicleHorn::Release();assert(VehicleHorn::Press(3,nullptr,nullptr,-6));
    VehicleHorn::Reset();fail=true;
    assert(VehicleHorn::Press(1,"missing.wav",nullptr,-6)&&!VehicleHorn::Looping());
    before=acquisitions;
    for(unsigned frame=0;frame<600;++frame)assert(!VehicleHorn::Press(1,"missing.wav",nullptr,-6));
    assert(acquisitions==before);VehicleHorn::Release();fail=false;
    assert(VehicleHorn::Press(1,"horn_loop.wav",nullptr,-6)&&VehicleHorn::Looping());VehicleHorn::Reset();
    available=false;before=acquisitions;
    assert(VehicleHorn::Press(1,"horn_loop.wav",nullptr,-6)&&!VehicleHorn::Looping()&&acquisitions==before);
    VehicleHorn::Reset();available=true;
    before=acquisitions;unsigned fadesBefore=fades;
    assert(VehicleHorn::Press(4,nullptr,"siren.wav",-6)&&!VehicleHorn::Looping()&&acquisitions==before+1&&lastFlags==0x101);
    unsigned blast=nextKey-1;VehicleHorn::Release();assert(fades==fadesBefore);
    assert(VehicleHorn::Press(4,nullptr,"siren.wav",-6)&&fades==fadesBefore+1&&fadeKey==blast&&acquisitions==before+2);
    VehicleHorn::Release();
    assert(VehicleHorn::Press(4,nullptr,"bells\\",-6)&&fades==fadesBefore+2&&contains("bells\\picked.wav"));
    VehicleHorn::Release();unsigned stopsBefore=stops;VehicleHorn::Silence();assert(stops==stopsBefore+1);
    assert(VehicleHorn::Press(1,"horn_loop.wav","horn.wav",-6)&&VehicleHorn::Looping()&&lastFlags==0x111);
    VehicleHorn::Silence();fail=true;before=acquisitions;
    assert(VehicleHorn::Press(1,"missing.wav","horn.wav",-6)&&acquisitions==before+2);
    VehicleHorn::Silence();fail=false;
    puts("PASS horn hold, cold queue, release, retrigger, teardown, vehicle switch, bell, one blast voice and failure fallback");

    unsigned mutations=plays+stops+fades+acquisitions;
    logs.clear();now=100;StartupTrace::Begin(7,true);
    StartupTrace::Track(100,"start.wav","profile one-shot",1);
    StartupTrace::Event(100,"play queued");
    now=120;StartupTrace::Tick(true,1,false,0,false,1.05f);
    assert(!contains("first playing")&&!contains("not playing"));
    now=1120;StartupTrace::Tick(true,1,false,0,false,.1f);assert(contains("still pending"));
    now=1500;playing[100]=true;StartupTrace::Tick(true,1,false,0,true,0);
    assert(contains("first playing")&&contains("age 1400ms"));
    StartupTrace::Gain(100,.4f);StartupTrace::Event(100,"stop handoff",true);
    now=1520;playing[100]=false;StartupTrace::Tick(true,1,false,0,true,0);
    assert(contains("not playing")&&contains("stop handoff"));
    StartupTrace::Tick(true,2,true,0,true,0);assert(contains("menu-mode 2 pip-boy 1"));
    now=8100;StartupTrace::Tick(true,1,false,0,true,0);assert(!StartupTrace::Active());
    before=queries;size_t count=logs.size();
    StartupTrace::Tick(true,1,false,0,true,0);StartupTrace::Gain(100,1);
    StartupTrace::Track(101,"ignored.wav","loop",0);StartupTrace::Event(100,"ignored");
    assert(queries==before&&logs.size()==count);
    assert(plays+stops+fades+acquisitions==mutations);
    now=9000;StartupTrace::Begin(8,false);
    for(unsigned key=100;key<140;++key)StartupTrace::Track(key,"loop.wav","loop",0);
    before=queries;now+=20;StartupTrace::Tick(true,1,false,0,true,0);
    assert(queries-before==24&&contains("capacity reached"));
    StartupTrace::End("load reset");before=queries;
    StartupTrace::Tick(false,0,false,0,false,0);assert(queries==before);
    puts("PASS startup pending/playing/stop timing, menu edges, bounded window, capacity and observer-only contract");
}
'''

with tempfile.TemporaryDirectory(prefix="drivables-audio-test-") as directory:
    path = Path(directory)
    source = path / "harness.cpp"
    source.write_text(stub + body("VehicleHorn.cpp") + body("StartupTrace.cpp") + tests)
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        binary = path / "harness"
        subprocess.run(["g++", "-std=c++17", *flags, "-I", str(ROOT), str(source), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
