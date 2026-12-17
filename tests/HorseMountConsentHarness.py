"""Exercise production mount consent for occupied and unattended horses."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HorseOwnership.cpp').read_text()
start = source.index('bool RequestMount(TESObjectREFR* horse)')
end = source.index('\n\tbool RequiresTheftConfirmation(', start)
production = source[source.index('enum class FirstRide'):source.index('static void PurchaseBrahmin')] + source[start:end]
production += source[source.index('void Update()',end):source.index('static void SetPlayerOwnership',end)]
fixture = r'''
#include <cassert>
#include <initializer_list>
#include <cstdint>
#include <cstdio>
using UInt32=unsigned;
struct TESForm {UInt32 refID=42;} owner;
struct TESObjectREFR : TESForm {bool disabled=false;bool GetDisabled(){return disabled;}};
struct Actor:TESObjectREFR {} horse;
bool wild=false,valid=true,steal=true,menu=false,approve=true;
unsigned prompts=0,authorizations=0,captures=0;
struct MessageMenu {static void* Get(){return menu?&menu:nullptr;}};
namespace WildHorses {bool Activate(Actor*){return wild;}}
namespace HorseOwnershipPolicy {enum Interaction {kSteal,kOwned};}
namespace HorseTakeover {
 struct Approval {unsigned horse=42,rider=17;uintptr_t riderIdentity=1;} pair;
 Approval CaptureApproval(TESObjectREFR* ref){assert(ref==&horse);++captures;return pair;}
 bool Authorize(const Approval& value){assert(value.horse==horse.refID);++authorizations;return approve;}
}
constexpr unsigned kPendingButton=255,kTheftStable=1;
struct TheftPrompt {
 unsigned horseRefID=0,ownerID=0,button=kPendingButton,purpose=0;
 HorseTakeover::Approval takeover;
} s_theftPrompt;
enum StableResult {kStableAdded,kStableNotRiding};
bool near=true;
StableResult StableCandidate(Actor*){return near?kStableAdded:kStableNotRiding;}
StableResult CompleteStableRegistration(Actor*,unsigned){assert(false);return kStableNotRiding;}
const char* DisplayName(TESObjectREFR*){return "Brahmin";}
const char* MountNounOf(TESObjectREFR*){return "Brahmin";}
namespace MountNoun {const char* Expand(const char*,const char*,char* text){return text;}}
unsigned purchases=0;
void PurchaseBrahmin(TESObjectREFR* ref,unsigned seller){assert(ref==&horse&&seller==owner.refID);++purchases;}
unsigned s_approvedMount=0;
constexpr unsigned kTheftMount=0,kBuyBrahmin=2;
void CornerMessage(const char*){}
unsigned skill=0;
constexpr unsigned kAVCode_Survival=0;
struct PlayerCharacter {
 struct {float GetActorValue(unsigned){return skill;}} avOwner;
 static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}
};
bool owned=false;
struct {bool Find(unsigned){return owned;}} s_state;
TESForm* NativeOwner(TESObjectREFR* ref){return ref && ref->refID>=0xE88 ? &owner : nullptr;}
unsigned BuiltinVehicleLow(unsigned id){return id;}
bool IsHorse(TESObjectREFR* ref){return ref==&horse;}
TESObjectREFR* ResolveHorse(unsigned id){return valid&&id==horse.refID?&horse:nullptr;}
HorseOwnershipPolicy::Interaction Classify(TESObjectREFR*){return steal?HorseOwnershipPolicy::kSteal:HorseOwnershipPolicy::kOwned;}
bool OpenTheftPrompt(TESObjectREFR* ref,unsigned purpose){assert(ref==&horse&&purpose==(horse.refID==42?kTheftMount:kBuyBrahmin));++prompts;return true;}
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
 Reset();steal=false;
 for(unsigned id=0xE86;id<=0xE89;++id){
  horse.refID=id;prompts=0;steal=id>=0xE88;skill=steal?0:39;
  assert(!RequestMount(&horse));assert(prompts==(id>=0xE88));
  skill=100;assert(RequestMount(&horse)==!steal);assert(prompts==(steal?2u:0u));
  steal=false;
  skill=0;owned=true;assert(RequestMount(&horse));owned=false;
 }
 for(unsigned id : {0xE88u,0xE89u}){
  horse.refID=id;
  auto decide=[&](unsigned button){
   Reset();purchases=0;
   s_theftPrompt={id,42,button,kBuyBrahmin,{id,0,0}};
   Update();Update();
  };
  decide(0);assert(purchases==1&&!authorizations&&!TakeApprovedMount());
  decide(1);assert(!purchases&&authorizations==1&&TakeApprovedMount()==id&&!TakeApprovedMount());
  decide(2);assert(!purchases&&!authorizations&&!TakeApprovedMount());
  for(unsigned button : {0u,1u}){
   owner.refID=43;decide(button);assert(!purchases&&!authorizations);owner.refID=42;
   near=false;decide(button);assert(!purchases&&!authorizations);near=true;
   horse.disabled=true;decide(button);assert(!purchases&&!authorizations);horse.disabled=false;
   owned=true;decide(button);assert(!purchases&&!authorizations);owned=false;
  }
 }
 horse.refID=42;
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
