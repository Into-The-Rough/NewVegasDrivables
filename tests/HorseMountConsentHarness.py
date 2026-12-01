"""Exercise production mount consent for occupied and unattended horses."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HorseOwnership.cpp').read_text()
start = source.index('bool RequestMount(TESObjectREFR* horse)')
end = source.index('\n\tbool RequiresTheftConfirmation(', start)
production = source[start:end]
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
using UInt32=unsigned;
struct TESObjectREFR {UInt32 refID=42;};
struct Actor:TESObjectREFR {} horse;
bool wild=false,valid=true,steal=true,menu=false,approve=true;
unsigned prompts=0,authorizations=0,captures=0;
struct MessageMenu {static void* Get(){return menu?&menu:nullptr;}};
namespace WildHorses {bool Activate(Actor*){return wild;}}
namespace HorseOwnershipPolicy {enum {kSteal,kOwned};}
namespace HorseTakeover {
 struct Approval {unsigned horse=42,rider=17;uintptr_t riderIdentity=1;} pair;
 Approval CaptureApproval(TESObjectREFR* ref){assert(ref==&horse);++captures;return pair;}
 bool Authorize(const Approval& value){assert(value.horse==horse.refID);++authorizations;return approve;}
}
struct {unsigned horseRefID=0;} s_theftPrompt;
unsigned s_approvedMount=0;
constexpr unsigned kTheftMount=0;
bool IsHorse(TESObjectREFR* ref){return ref==&horse;}
TESObjectREFR* ResolveHorse(unsigned id){return valid&&id==horse.refID?&horse:nullptr;}
unsigned Classify(TESObjectREFR*){return steal?HorseOwnershipPolicy::kSteal:HorseOwnershipPolicy::kOwned;}
bool OpenTheftPrompt(TESObjectREFR* ref,unsigned purpose){assert(ref==&horse&&purpose==kTheftMount);++prompts;return true;}
void Log(const char*,...){}
'''
checks = r'''
void Reset(){wild=menu=false;valid=steal=approve=true;prompts=authorizations=captures=0;
 s_theftPrompt={};s_approvedMount=0;HorseTakeover::pair={};}
int main(){
 Reset();assert(!RequestMount(&horse));assert(!prompts&&authorizations==1&&s_approvedMount==42);
 assert(!RequestMount(&horse));assert(!prompts&&authorizations==1&&s_approvedMount==42);
 Reset();HorseTakeover::pair.rider=0;HorseTakeover::pair.riderIdentity=0;
 assert(!RequestMount(&horse));assert(prompts==1&&!authorizations&&!s_approvedMount);
 Reset();HorseTakeover::pair.riderIdentity=0;
 assert(!RequestMount(&horse));assert(prompts==1&&!authorizations&&!s_approvedMount);
 Reset();approve=false;assert(!RequestMount(&horse));assert(!prompts&&authorizations==1&&!s_approvedMount);
 Reset();s_theftPrompt.horseRefID=99;assert(!RequestMount(&horse));assert(!prompts&&!authorizations&&!s_approvedMount);
 Reset();s_approvedMount=99;assert(!RequestMount(&horse));assert(!prompts&&!authorizations&&s_approvedMount==99);
 Reset();menu=true;assert(!RequestMount(&horse));assert(!prompts&&!authorizations&&!s_approvedMount);
 Reset();steal=false;assert(RequestMount(&horse));assert(!prompts&&!captures&&!s_approvedMount);
 Reset();wild=true;assert(!RequestMount(&horse));assert(!prompts&&!captures&&!s_approvedMount);
 Reset();valid=false;assert(!RequestMount(&horse));assert(!prompts&&!captures&&!s_approvedMount);
 Reset();assert(!RequestMount(nullptr));assert(!prompts&&!captures&&!s_approvedMount);
 puts("PASS mount consent: occupied takeover queued, unattended prompt retained, stale approval and busy guards");
}
'''
with TemporaryDirectory(prefix='horse-consent-') as directory:
    cpp = Path(directory) / 'test.cpp'
    cpp.write_text(fixture + production + checks)
    binary = Path(directory) / 'test'
    subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie',
                    str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
