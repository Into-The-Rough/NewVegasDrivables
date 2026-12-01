"""Exercise cue routing, source isolation, and the staged short recordings."""
from pathlib import Path
from tempfile import TemporaryDirectory
import hashlib
import json
import subprocess
import wave

ROOT = Path(__file__).resolve().parents[1]
source = '\n'.join(line for line in (ROOT/'audio/ContextActionAudio.cpp').read_text().splitlines()
                   if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <strings.h>
#define _stricmp strcasecmp
#include "drivables/Config.h"
#include "drivables/HorseVoice.h"
#include "audio/ContextActionAudio.h"
#include "audio/SoundPlayback.h"
#include "audio/LoopApi.h"
template<size_t N>void strcpy_s(char(&out)[N],const char* text){assert(strlen(text)<N);strcpy(out,text);}
struct NiVector3 {float x=1,y=2,z=3;};
struct TESObjectREFR {NiVector3 position;bool deleted=false,disabled=false;bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}} vehicle;
bool exists=true,mutate=false;unsigned plays=0,voices=0;std::string path;NiVector3 heard;float heardGain;
namespace Drivables {
TESObjectREFR* ResolveVehicleRef(unsigned id){return id==1&&exists?&vehicle:nullptr;}
void Log(const char*,...){}
namespace HorseVoice {bool Play(unsigned id,const char*,float,Priority,float){assert(id==1);++voices;return true;}}
namespace SoundPlayback {
 float ListenerGainTo(const NiVector3&){return .5f;}
 void PlayOneShotVol(const Source& source,const char* file,float volume,const NiVector3* at){
  assert(source.ai&&!source.driving&&!source.passive&&!source.playerBank);
  assert(source.bankGain==.5f&&source.loadGain==1&&source.vehicleID==0);
  if(mutate){vehicle={};vehicle.position={9,9,9};exists=false;}
  heard=*at;path=file;heardGain=volume*source.bankGain;++plays;
 }
 void PlayRandomFromFolder(const Source& source,const char* file,float volume,const NiVector3* at,bool vary){assert(!vary);PlayOneShotVol(source,file,volume,at);}
}
}
'''
checks = r'''
using namespace Drivables;
using namespace ContextActionAudio;
void Fresh(){vehicle={};exists=true;mutate=false;plays=voices=0;path.clear();}
int main(){
 Fresh();Play(1,Cue::Repair);assert(plays==1&&path==Path(Cue::Repair)&&heardGain==.4f);
 Fresh();exists=false;Play(1,Cue::Repair);assert(!plays);
 Fresh();vehicle.deleted=true;Play(1,Cue::Repair);assert(!plays);
 Fresh();vehicle.disabled=true;Play(1,Cue::Repair);assert(!plays);
 Fresh();mutate=true;Play(1,Cue::Wash);assert(plays==1&&heard.x==1&&heard.y==2&&heard.z==3);
 Config c;
 Fresh();Boarding(1,c,true,true);assert(!plays);
 Fresh();Boarding(1,c,true,false);assert(!plays);
 Fresh();c.motorcycle=1;strcpy(c.sndDoorEnter,"none");Boarding(1,c,true,true);assert(plays==1&&path==Path(Cue::Motorcycle));
 Fresh();c={};c.livingMount=1;Boarding(1,c,true,true);assert(plays==1&&path==Path(Cue::Mount));
 Fresh();Boarding(1,c,false,false);assert(plays==1&&path==Path(Cue::Dismount));
 Fresh();c={};c.deckPropulsion=1;Boarding(1,c,true,false);assert(path==Path(Cue::Skateboard));
 Fresh();c={};c.tracked=1;Boarding(1,c,true,false);assert(path==Path(Cue::HatchOpen));
 Fresh();Boarding(1,c,false,false);assert(path==Path(Cue::HatchClose));
 Fresh();c={};c.bicycle=1;strcpy(c.sndDoorEnter,"Data\\Sound\\fx\\drivables\\bicycle\\get_on\\");Boarding(1,c,true,false);assert(path==c.sndDoorEnter);
 Fresh();strcpy(c.sndDoorEnter,"none");Boarding(1,c,true,false);assert(path==Path(Cue::Bicycle));
 Fresh();Acknowledge(1);assert(voices==1&&!plays);
 assert(std::string(Path(Cue::Cart))!=Path(Cue::Trailer));
 assert(Path(static_cast<Cue>(999))==nullptr);
 puts("context audio: routing, existing doors, bank independence and copied source position passed");
}
'''
with TemporaryDirectory() as temp:
    cpp=Path(temp)/'audio.cpp';exe=Path(temp)/'audio'
    cpp.write_text(fixture+source+checks)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
manifest=json.loads((ROOT/'assets/source/contextual-audio/selection.json').read_text())
for clip in manifest['clips']:
    file=ROOT/'mod'/clip['file']
    assert hashlib.sha256(file.read_bytes()).hexdigest()==clip['sha256'],file
    with wave.open(str(file)) as audio:
        assert audio.getnchannels()==1 and audio.getsampwidth()==2 and audio.getframerate()==44100,file
        assert 0<audio.getnframes()/audio.getframerate()<=2,file
    assert file.name in source,file
    assert clip['original'] and clip['rights'],file
print(f"{len(manifest['clips'])} staged recordings: PCM format, duration, hashes, source credit and cue mapping passed")
