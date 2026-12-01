"""Companions held at a trip's origin: snapshot, seated wait, hide once, release rules and cosave."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/CompanionHold.cpp").read_text()
source = "\n".join(s for s in source.splitlines() if not s.startswith("#include"))
fixture = r'''
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <vector>
#include "drivables/CompanionHoldPolicy.h"
using UInt32 = unsigned;
struct TESForm { UInt32 refID = 0; bool actor = false; bool IsActor() { return actor; } };
struct TESObjectREFR : TESForm { TESForm* baseForm = nullptr; bool deleted = false, disabled = false; UInt32 at = 0;
 bool IsDeleted() { return deleted; } bool GetDisabled() { return disabled; } };
struct Actor : TESObjectREFR { bool isTeammate = true, dead = false, present = true;
 Actor() { actor = true; } bool GetDead() { return dead; } const char* GetName() { return "companion"; } };
struct Mates { std::vector<TESObjectREFR*> refs;
 struct Iter { Mates* owner; size_t i; explicit operator bool() { return i < owner->refs.size(); } void operator++() { ++i; } TESObjectREFR* Get() { return owner->refs[i]; } };
 Iter Begin() { return { this, 0 }; } };
struct PlayerCharacter : Actor { Mates teammates; static PlayerCharacter* GetSingleton(); } player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
std::map<UInt32, TESForm*> forms;
TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
std::set<UInt32> kept, seated;
unsigned cleared = 0, disables = 0, enables = 0, moves = 0;
std::set<UInt32> hidden() { std::set<UInt32> out; for (auto& f : forms) if (f.second->actor && static_cast<TESObjectREFR*>(f.second)->disabled) out.insert(f.first); return out; }
template <typename T, typename... A> T CdeclCall(unsigned addr, TESObjectREFR* ref, A...) {
 if (addr == 0x5AA5D0) { ++cleared; return; }
 if (addr == 0x5AA580) { assert(cleared > enables + disables); ++enables; ref->disabled = false; return; }
 assert(addr == 0x5AA500); assert(cleared > enables + disables); ++disables; ref->disabled = true; }
struct NVSESerializationInterface {
 std::vector<unsigned char> bytes; unsigned cursor = 0, type = 0, version = 0; bool remap = false;
 bool OpenRecord(unsigned t, unsigned v) { type = t; version = v; bytes.clear(); return true; }
 void WriteRecordData(const void* p, unsigned size) { auto b = (const unsigned char*)p; bytes.insert(bytes.end(), b, b + size); }
 unsigned ReadRecordData(void* p, unsigned size) { unsigned n = std::min(size, (unsigned)bytes.size() - cursor); std::memcpy(p, bytes.data() + cursor, n); cursor += n; return n; }
 bool ResolveRefID(UInt32 id, UInt32* out) { *out = id + (remap ? 1000 : 0); return id != 999; }
};
namespace Drivables {
 void Log(const char*, ...) {}
 namespace SeatOccupancy { bool IsSeatedOccupant(UInt32 id) { return seated.count(id) != 0; } }
 bool TeammatePresent(Actor* actor) { return actor->present; }
 void MoveToRef(TESObjectREFR* ref, TESObjectREFR* target, float, float, float) { ++moves; ref->at = target->refID; }
 namespace RaceTravel { bool KeepsOrigin(UInt32 marker) { return kept.count(marker) != 0; } }
}
'''
checks = r'''
using namespace Drivables;
Actor mates[10];TESForm bases[10];
void fresh(){
 CompanionHold::Reset();forms.clear();kept.clear();seated.clear();player.teammates.refs.clear();
 cleared=disables=enables=moves=0;player.dead=false;player.refID=20;
 for(unsigned i=0;i<10;++i){mates[i]=Actor();mates[i].refID=100+i;bases[i].refID=200+i;mates[i].baseForm=&bases[i];forms[100+i]=&mates[i];player.teammates.refs.push_back(&mates[i]);}
 player.teammates.refs.resize(3);kept.insert(50);
}
int main(){
 using namespace CompanionHoldPolicy;
 static_assert(Decide({}).step==Step::Release);
 static_assert(Decide({true,false,true,true,false,true}).step==Step::Wait);
 static_assert(Decide({true,false,true,true,false,false}).step==Step::Install);
 static_assert(Decide({true,false,true,false,false,true}).step==Step::Release);
 static_assert(Decide({true,false,true,true,true,false}).step==Step::Release);
 //present companions are hidden at once, absent, dead and dismissed ones are left alone
 fresh();mates[1].present=false;mates[2].dead=true;player.teammates.refs.push_back(&player);player.teammates.refs.push_back(&mates[0]);
 CompanionHold::Begin(50,"race");assert(hidden()==std::set<UInt32>{100}&&disables==1);
 //a seated passenger waits until the dismount lets it out, then departure hides it
 fresh();seated.insert(101);CompanionHold::Begin(50,"race");assert(hidden().size()==2&&!hidden().count(101));
 CompanionHold::Update(.1f);assert(!hidden().count(101));seated.clear();CompanionHold::Settle();assert(hidden().count(101));
 //an already hidden companion is not queued again on the poll
 CompanionHold::Update(.5f);CompanionHold::Update(.5f);assert(disables==3);
 //death, dismissal and a finished trip each release only that hold, a follower is shown beside the player
 mates[0].dead=true;mates[1].isTeammate=false;CompanionHold::Update(.5f);
 assert(hidden()==std::set<UInt32>{102}&&enables==2&&moves==0);
 kept.clear();CompanionHold::Update(.5f);assert(hidden().empty()&&enables==3&&moves==1&&mates[2].at==20);
 //a deleted actor releases without touching the engine
 fresh();CompanionHold::Begin(50,"race");mates[0].deleted=true;CompanionHold::Update(.5f);assert(enables==0&&hidden().size()==3&&mates[0].disabled);
 //player death lets everyone go in place, home releases only its own marker
 fresh();CompanionHold::Begin(50,"race");player.dead=true;CompanionHold::Update(.5f);assert(hidden().empty()&&moves==0);
 fresh();kept.insert(60);CompanionHold::Begin(50,"race");mates[2].present=false;mates[3].present=true;player.teammates.refs.push_back(&mates[3]);
 CompanionHold::Begin(60,"trip");assert(hidden().size()==4&&disables==4);
 CompanionHold::Release(60,"home");assert(hidden()==std::set<UInt32>{102});
 CompanionHold::End("test");assert(hidden().empty());
 //more companions than holds keeps the rest following
 fresh();player.teammates.refs.clear();for(unsigned i=0;i<10;++i)player.teammates.refs.push_back(&mates[i]);
 CompanionHold::Begin(50,"race");assert(hidden().size()==8&&!hidden().count(108)&&!hidden().count(109));
 //cosave round trip with remapped ids, unresolvable entries dropped, malformed records ignored
 fresh();CompanionHold::Begin(50,"race");NVSESerializationInterface ser;CompanionHold::Save(&ser);
 assert(ser.version==1&&ser.bytes.size()==4+3*12);
 CompanionHold::Reset();ser.remap=true;CompanionHold::Load(&ser,1,(unsigned)ser.bytes.size());
 for(unsigned i=0;i<3;++i){mates[i].refID=1100+i;bases[i].refID=1200+i;forms[1100+i]=&mates[i];mates[i].disabled=false;}kept.insert(1050);disables=0;
 CompanionHold::Update(.01f);assert(disables==3&&hidden().count(1100)&&hidden().count(1102));
 fresh();ser={};CompanionHold::Save(&ser);assert(ser.bytes.empty()&&!ser.version);
 CompanionHold::Begin(50,"race");CompanionHold::Save(&ser);
 CompanionHold::Reset();ser.cursor=0;CompanionHold::Load(&ser,2,(unsigned)ser.bytes.size());enables=0;CompanionHold::Update(.01f);assert(enables==0);
 CompanionHold::Reset();ser.cursor=0;CompanionHold::Load(&ser,1,(unsigned)ser.bytes.size()-1);CompanionHold::Update(.01f);assert(enables==0);
 unsigned huge=99;ser={};ser.WriteRecordData(&huge,4);CompanionHold::Reset();CompanionHold::Load(&ser,1,4);CompanionHold::Update(.01f);assert(enables==0);
 UInt32 bad[4]={1,999,200,50};ser={};ser.WriteRecordData(bad,16);CompanionHold::Reset();CompanionHold::Load(&ser,1,16);CompanionHold::Update(.01f);assert(enables==0);
 puts("companion hold: snapshot, seated wait, hide once, release rules, capacity and cosave passed");
}
'''
with TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
    cpp.write_text(fixture + source + checks)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
                        *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
