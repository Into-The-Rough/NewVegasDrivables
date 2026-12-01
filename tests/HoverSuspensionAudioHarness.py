"""Check the production audio gate against legacy profiles and stale sound overrides."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HavokPhysics.cpp').read_text()
start = source.index('\tvoid PlaySuspensionThud(')
end = source.index('\n\tTESObjectREFR* HkWorldObjGetParentRef', start)
function = source[start:end]
header = (root / 'drivables/SuspensionAudioApi.h').read_text()
start = header.index('\tenum SuspensionSoundKind')
enum = header[start:header.index('};', start) + 2]
code = r'''
#include "drivables/Config.h"
#include <cassert>
#include <cstring>
#include <cstdio>
using namespace Drivables;
Config s_cfg;
bool rolled=false;
const char* played=nullptr;
float gain=0;
bool HkRolled(){return rolled;}
bool SoundDisabled(const char* path){return !strcmp(path,"none");}
void PlayAttachedVehicleSound(const char* path,float vol){played=path;gain=vol;}
'''
code += enum + '\n' + function
code += r'''
int main(){
 int checks=0;
 for(int flags=0;flags<16;++flags){
  s_cfg.hoverBike=!!(flags&1);s_cfg.motorcycle=!!(flags&2);
  s_cfg.rotorcraftPresentation=!!(flags&4);s_cfg.fixedWing=!!(flags&8);
  for(int state=0;state<8;++state){
   rolled=!!(state&1);
   strcpy(s_cfg.sndBump,state&2?"none":"bump");
   strcpy(s_cfg.sndHardBump,state&2?"none":"hard");
   strcpy(s_cfg.sndLanding,state&2?"none":"landing");
   strcpy(s_cfg.sndSuspension,state&4?"none":"fallback");
   for(int kind=0;kind<3;++kind){
    played=nullptr;gain=0;
    PlaySuspensionThud(.37f,static_cast<SuspensionSoundKind>(kind));
    if(flags==3 || rolled || ((state&2)&&(state&4))) assert(!played);
    else{
     const char* expected=state&2?"fallback":kind==0?"bump":kind==1?"hard":"landing";
     assert(played && !strcmp(played,expected) && gain==.37f);
    }
    ++checks;
   }
  }
 }
 printf("PASS %d suspension audio cases: hover silent, legacy selection/gain/fallback preserved\n",checks);
}
'''
with tempfile.TemporaryDirectory(prefix='hover-audio-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(code)
    exe = path / 'test'
    subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(root),
                    str(path / 'test.cpp'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
