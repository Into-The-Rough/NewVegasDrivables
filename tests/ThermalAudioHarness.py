#!/usr/bin/env python3
"""exercise production thermal audio ownership against the verified sound-handle contract."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/ThermalView.cpp").read_text()


def section(first, last):
    start = source.index(first)
    return source[start:source.index(last, start)]


fixture = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
using UInt32 = uint32_t;
using UInt8 = uint8_t;
struct TESObjectREFR {};
struct TESForm { int typeID; };
#include "drivables/ThermalView.h"
struct Sound {
 UInt32 soundKey=0xFFFFFFFF;
 UInt8 byte04=0;
 UInt32 unk08=0;
 void Play();
};
struct Voice { bool playing=false; bool loop=false; const char* path=nullptr; };
Voice voices[4096];
unsigned nextKey=0, plays=0, stops=0, queries=0, inits=0;
bool audioAvailable=true;
struct BSGameSound { enum { kFlag_2D=1, kFlag_Loop=0x10, kFlag_UnkBit8=0x100 }; };
struct BSAudioManager {
 static BSAudioManager* Get() { static BSAudioManager manager; return &manager; }
 void InitSoundPath(Sound& sound, const char* path, UInt32 flags) {
  ++inits;
  if (!audioAvailable) return;
  if ((flags & ~0x10u)!=0x101 || ++nextKey>=4096) std::abort();
  sound.soundKey=nextKey;
  voices[nextKey]={false, (flags & 0x10u)!=0, path};
 }
};
void Sound::Play() { ++plays; voices[soundKey].playing=true; unk08=1; }
template<class R> R ThisCall(UInt32 address, Sound* sound) {
 if (sound->soundKey==0xFFFFFFFF) std::abort();
 auto& voice=voices[sound->soundKey];
 if (address==0xAD88F0) { ++stops; voice.playing=false; sound->unk08=2; return false; }
 if (address==0xAD8930) { ++queries; if (sound->byte04) std::abort(); return voice.playing; }
 std::abort();
}
template<class R=void, class... Args> R CdeclCall(UInt32, Args...) { return R(); }
namespace PostFx {
 bool Prepare() { return true; }
 bool Ready() { return true; }
 void SetThermal(bool, bool, float, float) {}
}
namespace ThermalView {
enum { kOff, kWhiteHot, kBlackHot };
int s_mode=kOff;
bool s_pipShown=false;
UInt32 s_lockID=0, s_designatedID=0, s_candidateID=0, s_coolingCount=0;
float s_candidateTime=0, s_lockLost=0, s_diag=0, s_flash=0, s_pulse=0, s_killTimer=0;
void* s_imodInstance=nullptr;
constexpr UInt32 kThermalImodLow=0, kFunc_ApplyImod=0, kFunc_RemoveImodInstance=0;
constexpr int kFormType_TESImageSpaceModifier=0;
void Log(const char*,...) {}
UInt8* HighlightData() { return (UInt8*)1; }
void ClearHighlights() {}
void HideLockHud() {}
UInt32 SharedVehicleForm(UInt32 id) { return id; }
TESForm* LookupForm(UInt32) { return nullptr; }
'''

tests = r'''
int failures=0;
void Check(bool good,const char* name) {
 printf("%s %s\n",good?"PASS":"FAIL",name); failures+=!good;
}
bool AnyVoice() {
 for (unsigned i=1;i<=nextKey;++i) if (voices[i].playing) return true;
 return false;
}
int Run() {
 TESObjectREFR bird;
 UpdateAudio(true, 1.f/60);
 Check(plays==0 && !strcmp(ModeLabel(),"IR OFF"),"inactive thermal starts no sound");
 Toggle(&bird);
 Check(plays==1 && !strcmp(ModeLabel(),"IR WHT"),"activation starts one camera cue");
 UpdateAudio(true, 1.f/60);
 auto hum=s_humSound.soundKey;
 Check(voices[hum].loop && plays==2,"active thermal owns one looping hum");
 for(int i=0;i<600;++i) UpdateAudio(true, 1.f/60);
 Check(plays==2 && queries<=4,"held mode neither restarts the hum nor polls each frame");
 s_candidateID=12; s_candidateTime=.07f;
 UpdateAcquisitionCue(false);
 Check(plays==2,"a fleeting target produces no acquisition cue");
 s_candidateTime=.09f; UpdateAcquisitionCue(false);
 auto acquisition=s_targetSound.soundKey;
 Check(plays==3 && s_targetCue==kAcquireCue,"stable candidate produces one acquisition cue");
 for(int i=0;i<600;++i) {
  UpdateAudio(true, 1.f/60); UpdateAcquisitionCue(false);
 }
 Check(plays==3,"holding the same candidate never chatters");
 PlayTargetCue(kLockCue); s_lockID=12;
 Check(!voices[acquisition].playing && s_targetCue==kLockCue,
  "lock replaces the acquisition voice");
 auto locked=s_targetSound.soundKey;
 PlayTargetCue(kKillCue);
 Check(!voices[locked].playing && s_targetCue==kKillCue,"kill replaces the lock voice");
 s_candidateID=13; s_acquireCued=false; s_candidateTime=.1f;
 unsigned prior=plays;
 UpdateAcquisitionCue(false);
 Check(plays==prior,"target changes cannot chatter over the confirmation cue");
 Toggle(&bird);
 Check(!strcmp(ModeLabel(),"IR BLK") && s_humSound.soundKey==hum
  && s_targetSound.soundKey==0xFFFFFFFF,"polarity change keeps one hum and clears old targeting cue");
 UpdateAudio(false,0);
 Check(!AnyVoice(),"a paused menu stops every owned voice even with zero delta");
 PlayTargetCue(kLockCue);
 Check(!AnyVoice(),"target updates cannot play through the menu gate");
 prior=plays;
 UpdateAudio(true,1.f/60);
 Check(plays==prior+1 && s_switchSound.soundKey==0xFFFFFFFF,
  "resuming starts only the hum, without replaying the switch cue");
 hum=s_humSound.soundKey;
 voices[hum].playing=false;
 for(int i=0;i<200;++i) UpdateAudio(true,1.f/60);
 Check(s_humSound.soundKey!=hum && voices[s_humSound.soundKey].playing,
  "an evicted hum voice is recovered through the native query");
 s_cueCooldown=0; s_acquireCued=false;
 UpdateAcquisitionCue(true);
 Check(s_targetCue==kNoCue,"missile camera suppresses acquisition");
 Toggle(&bird);
 Check(!strcmp(ModeLabel(),"IR OFF") && s_humSound.soundKey==0xFFFFFFFF
  && s_switchSound.soundKey!=0xFFFFFFFF,"manual off stops hum and plays the outward camera cue");
 Off("world reset");
 Check(!AnyVoice(),"world reset also stops the manual-off tail while mode is already off");
 Toggle(&bird); UpdateAudio(true,1.f/60); PlayTargetCue(kLockCue); s_designatedID=12;
 Off("ride end");
 Check(!AnyVoice() && s_lockID==0 && s_designatedID==0 && s_candidateID==0,"ride end clears sounds and target state");
 audioAvailable=false;
 Toggle(&bird); prior=inits;
 for(int i=0;i<300;++i) UpdateAudio(true,1.f/60);
 Check(inits-prior<=2,"failed hum load retries at most once per three seconds");
 Off("reload"); audioAvailable=true;
 Toggle(&bird); UpdateAudio(true,std::numeric_limits<float>::quiet_NaN());
 Check(std::isfinite(s_humCheck) && std::isfinite(s_cueCooldown),"invalid real delta cannot poison audio timers");
 Off("end");
 return failures?1:0;
}
}
int main() { return ThermalView::Run(); }
'''

with TemporaryDirectory(prefix="thermal-audio-harness-") as directory:
    cpp = Path(directory) / "test.cpp"
    exe = Path(directory) / "test"
    cpp.write_text(fixture
                   + section("\tenum Cue {", "\n\t//NiCamera")
                   + section("\tbool Active()", "\n\tUInt32 LockTargetID()")
                   + section("\tvoid Toggle(", "\n\tvoid UpdateSensor(")
                   + tests)
    subprocess.run(["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-I", str(ROOT),
                    str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
