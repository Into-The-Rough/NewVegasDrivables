"""Native package lease contracts, including sandbox data and reentrant handoffs."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/JourneyPackages.cpp").read_text()
source = "\n".join(s for s in source.splitlines() if not s.startswith("#include"))
fixture = r'''
#include <cassert>
#include <cstdio>
#include <functional>
#include <map>
#include "drivables/JourneyPackages.h"
struct TESForm { unsigned refID=0; virtual bool IsActor(){return false;}
 virtual bool GetIsReference(){return false;} };
struct TESObjectREFR:TESForm { TESForm*baseForm=nullptr; bool deleted=false,disabled=false,actor=false;
 bool IsActor()override{return actor;}
 bool GetIsReference()override{return true;} bool IsDeleted(){return deleted;}
 bool GetDisabled(){return disabled;} };
enum{kPackageFlag_AlwaysRun=1<<13};
struct TESPackage { unsigned refID=0; enum {kPackageType_Follow=1,kPackageType_Travel=6,kPackageType_Sandbox=12,kPackageType_DoNothing=27,kTargetType_Refr=0};
 struct Location { TESObjectREFR*target=nullptr; unsigned radius=0; } data;
 struct Target { unsigned kind=99,distance=0; TESObjectREFR*ref=nullptr; } tdata;
 Location*location=&data; Target*target=&tdata; unsigned type=0,refs=0,packageFlags=0; bool created=false,must=false,procedures=false;
 bool IsCreated(){return created;} };
struct PackageInfo { TESPackage*package=nullptr; char*actorPkgData=nullptr; };
unsigned world=1,allocations=0,deletions=0,dataAlloc=0,dataFree=0,installs=0,stops=0;
bool refuse=false,failFactory=false,failLocation=false;
std::function<void()> beforePut,afterPut,afterStop;
void Clear(PackageInfo&lease){auto p=lease.package;lease.package=nullptr;
 if(p && --p->refs==0 && p->created){++deletions;delete p;}
 if(lease.actorPkgData){delete[] lease.actorPkgData;lease.actorPkgData=nullptr;++dataFree;}}
void Assign(PackageInfo&lease,TESPackage*p){Clear(lease);lease.package=p;
 if(p){++p->refs;if(p->type==12){lease.actorPkgData=new char[100];++dataAlloc;}}}
void Run(std::function<void()>&f){if(f){auto copy=f;f={};copy();}}
struct BaseProcess { PackageInfo stable; PackageInfo& currentPackage=stable; TESPackage*GetStablePackage(){return stable.package;}
 TESPackage*GetInterruptPackage(){return nullptr;}
 void StopStablePackage(){++stops;Clear(stable);Run(afterStop);} };
struct Actor:TESObjectREFR { BaseProcess process;BaseProcess*baseProcess=&process;bool dead=false;
 bool IsActor()override{return true;}bool GetDead(){return dead;}
 void PutCreatedPackage(TESPackage*p,bool interrupt,bool reset){
  assert(!interrupt && reset && p->created && p->must && p->procedures && p->refs);
  ++installs;Run(beforePut);assert(p->refs);
  if(!refuse && baseProcess)Assign(baseProcess->stable,p);
  Run(afterPut);assert(p->refs);
 } };
std::map<unsigned,TESForm*> forms;
TESForm*LookupForm(unsigned id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
template<class R> R CdeclCall(unsigned address,unsigned type){assert(address==0x670B90);
 if(failFactory)return nullptr;auto*p=new TESPackage;p->type=type;++allocations;
 if(failLocation)p->location=nullptr;return p;}
void ThisCall(unsigned at,PackageInfo*lease,TESPackage*p,std::nullptr_t){assert(at==0x8C6080);Assign(*lease,p);}
void ThisCall(unsigned at,PackageInfo*lease){assert(at==0x8C5EF0);Clear(*lease);}
void ThisCall(unsigned at,TESPackage*p,bool value){if(at==0x674D70)p->created=value;
 else {assert(at==0x826B90);p->must=value;}}
void ThisCall(unsigned at,TESPackage*p,std::nullptr_t){assert(at==0x6777B0);p->procedures=true;}
void ThisCall(unsigned at,TESPackage::Location*l,TESObjectREFR*t){assert(at==0x67F3C0 && l);l->target=t;}
void ThisCall(unsigned at,TESPackage::Location*l,unsigned r){assert(at==0x67F1F0 && l);l->radius=r;}
void ThisCall(unsigned at,TESPackage::Target*t,unsigned v){assert(t);if(at==0x6800B0)t->kind=v;else{assert(at==0x403550);t->distance=v;}}
void ThisCall(unsigned at,TESPackage::Target*t,TESObjectREFR*r){assert(at==0x680110 && t);t->ref=r;}
namespace Drivables { void Log(const char*,...){} unsigned SpawnedActorWorld(){return world;} }
'''
checks = r'''
int main(){using namespace Drivables::JourneyPackages;
 Actor actor;TESForm base;TESObjectREFR marker;actor.refID=1;base.refID=2;marker.refID=3;
 actor.baseForm=&base;forms={{1,&actor},{2,&base},{3,&marker}};
 assert(Set(1,2,Kind::Travel,3,80)==Result::Installed && Owns(1));
 auto*p=actor.baseProcess->GetStablePackage();assert(p->type==6 && p->refs==2);
 assert(p->location->target==&marker && p->location->radius==80);
 unsigned count=installs;assert(Set(1,2,Kind::Travel,3,80)==Result::Installed && installs==count);
 assert(Set(1,2,Kind::Activity,3,150)==Result::Installed);
 assert(dataAlloc==2 && dataFree==0);End();assert(dataFree==2 && !Owns(1));
 assert(allocations==deletions);
 assert(Set(1,2,Kind::Hold,0,0)==Result::Installed);End();
 //walking to an actor (the bicycle) is a follow with the reach as its distance
 TESObjectREFR bike;bike.refID=5;bike.actor=true;forms[5]=&bike;
 assert(Set(1,2,Kind::Travel,5,60)==Result::Installed);p=actor.baseProcess->GetStablePackage();
 assert(p->type==1&&p->target->kind==0&&p->target->ref==&bike&&p->target->distance==60&&p->location->target==nullptr);End();
 assert(Set(1,99,Kind::Hold,0,0)==Result::Unavailable);
 marker.disabled=true;assert(Set(1,2,Kind::Travel,3,80)==Result::Unavailable);marker.disabled=false;
 failFactory=true;assert(Set(1,2,Kind::Hold,0,0)==Result::Unavailable);failFactory=false;
 failLocation=true;assert(Set(1,2,Kind::Activity,3,80)==Result::Unavailable);failLocation=false;
 refuse=true;assert(Set(1,2,Kind::Activity,3,80)==Result::Busy);refuse=false;End();
 assert(allocations==deletions && dataAlloc==dataFree);
 beforePut=[](){assert(Set(1,2,Kind::Hold,0,0)==Result::Interrupted);};
 assert(Set(1,2,Kind::Hold,0,0)==Result::Installed);End();
 beforePut=[](){End();};assert(Set(1,2,Kind::Activity,3,80)==Result::Interrupted);
 assert(!actor.baseProcess->GetStablePackage() && allocations==deletions && dataAlloc==dataFree);
 afterPut=[](){Reset();};assert(Set(1,2,Kind::Activity,3,80)==Result::Interrupted);
 assert(!actor.baseProcess->GetStablePackage() && allocations==deletions);
 TESPackage foreign;foreign.type=6;Assign(actor.process.stable,&foreign);
 assert(Set(1,2,Kind::Hold,0,0)==Result::Installed);
 Assign(actor.process.stable,&foreign);count=installs;
 assert(Set(1,2,Kind::Travel,3,80)==Result::Busy && installs==count && !Owns(1));
 assert(actor.process.GetStablePackage()==&foreign);Clear(actor.process.stable);
 assert(Set(1,2,Kind::Travel,3,80)==Result::Installed && Owns(1));End();
 TESPackage spectator;spectator.type=24;spectator.created=true;spectator.refID=0xFF000777;spectator.refs=1;
 Assign(actor.process.stable,&spectator);count=installs;
 assert(Set(1,2,Kind::Hold,0,0)==Result::Busy && installs==count && !Owns(1));
 assert(Set(1,2,Kind::Hold,0,0)==Result::Busy && installs==count);
 Clear(actor.process.stable);assert(Set(1,2,Kind::Hold,0,0)==Result::Installed && Owns(1));
 Assign(actor.process.stable,&spectator);assert(!Owns(1)&&Set(1,2,Kind::Hold,0,0)==Result::Busy);
 Clear(actor.process.stable);assert(Set(1,2,Kind::Hold,0,0)==Result::Installed);End();
 TESPackage script;script.type=6;script.packageFlags=0x4000;Assign(actor.process.stable,&script);
 assert(Set(1,2,Kind::Hold,0,0)==Result::Foreign && !Owns(1));Clear(actor.process.stable);
 assert(Set(1,2,Kind::Hold,0,0)==Result::Installed);Assign(actor.process.stable,&script);
 assert(!Owns(1)&&Set(1,2,Kind::Hold,0,0)==Result::Foreign);Clear(actor.process.stable);End();
 assert(Set(1,2,Kind::Hold,0,0)==Result::Installed);
 afterStop=[&](){Assign(actor.process.stable,&foreign);};
 assert(Set(1,2,Kind::Travel,3,80)==Result::Busy);End();Clear(actor.process.stable);
 BaseProcess replacement;
 afterPut=[&](){replacement.stable=actor.process.stable;actor.process.stable={};actor.baseProcess=&replacement;};
 assert(Set(1,2,Kind::Activity,3,80)==Result::Installed);End();actor.baseProcess=&actor.process;
 assert(dataAlloc==dataFree);
 assert(Set(1,2,Kind::Activity,3,80)==Result::Installed);count=stops;
 ++world;Reset();assert(stops==count);Clear(actor.process.stable);
 assert(allocations==deletions && dataAlloc==dataFree);
 //two riders hold leases side by side and end separately
 Actor other;TESForm otherBase;other.refID=7;otherBase.refID=8;other.baseForm=&otherBase;forms[7]=&other;forms[8]=&otherBase;
 assert(Set(1,2,Kind::Travel,3,80)==Result::Installed&&Set(7,8,Kind::Activity,3,150)==Result::Installed);
 assert(Owns(1)&&Owns(7)&&actor.process.GetStablePackage()->type==6&&other.process.GetStablePackage()->type==12);
 End(1);assert(!Owns(1)&&Owns(7)&&other.process.GetStablePackage()->type==12);
 assert(Set(1,2,Kind::Hold,0,0)==Result::Installed&&Owns(1)&&Owns(7));
 End();assert(!Owns(1)&&!Owns(7)&&allocations==deletions&&dataAlloc==dataFree);
 //a ride about to go takes every lease aimed at it with it, in every pool, and leaves the rest
 assert(Set(1,2,Kind::Travel,3,80,Pool::Walk)==Result::Installed&&Set(7,8,Kind::Activity,3,150)==Result::Installed);
 EndFor(4);EndFor(0);assert(Owns(1,Pool::Walk)&&Owns(7));
 EndFor(3);assert(!Owns(1,Pool::Walk)&&!Owns(7)&&allocations==deletions&&dataAlloc==dataFree);
 //an order to run carries the run flag, the same order at a walk is a lease of its own
 assert(Set(1,2,Kind::Travel,3,80,Pool::Journey,true)==Result::Installed&&(actor.process.GetStablePackage()->packageFlags&kPackageFlag_AlwaysRun));
 assert(Set(1,2,Kind::Travel,3,80)==Result::Installed&&!(actor.process.GetStablePackage()->packageFlags&kPackageFlag_AlwaysRun));
 End();assert(!Owns(1)&&allocations==deletions&&dataAlloc==dataFree);
 assert(actor.process.GetStablePackage()==nullptr&&other.process.GetStablePackage()==nullptr);
 static Actor crowd[8];for(unsigned i=0;i<8;++i){crowd[i].refID=100+i;crowd[i].baseForm=&base;forms[100+i]=&crowd[i];assert(Set(100+i,2,Kind::Hold,0,0)==Result::Installed);}
 assert(Set(1,2,Kind::Hold,0,0)==Result::Unavailable);
 //a full journey pool leaves the hold pool free, and journey teardown leaves holds alone
 assert(Set(1,2,Kind::Activity,3,300,Pool::Hold)==Result::Installed&&Owns(1,Pool::Hold)&&!Owns(1));End();
 assert(Owns(1,Pool::Hold)&&actor.process.GetStablePackage()->type==12);
 for(unsigned i=0;i<8;++i)forms.erase(100+i);
 //a hold survives the spawned world moving on, a journey lease does not
 ++world;assert(Owns(1,Pool::Hold)&&Set(1,2,Kind::Activity,3,300,Pool::Hold)==Result::Installed);
 Reset();assert(Owns(1,Pool::Hold));
 assert(Set(7,8,Kind::Hold,0,0)==Result::Installed);++world;assert(!Owns(7));Reset();Clear(other.process.stable);
 //a replaced hold reports busy once and reinstalls on the next call
 Assign(actor.process.stable,&foreign);assert(!Owns(1,Pool::Hold)&&Set(1,2,Kind::Activity,3,300,Pool::Hold)==Result::Busy);
 Clear(actor.process.stable);assert(Set(1,2,Kind::Activity,3,300,Pool::Hold)==Result::Installed&&Owns(1,Pool::Hold));
 End(1,Pool::Hold);assert(!Owns(1,Pool::Hold)&&!actor.process.GetStablePackage());
 assert(Set(1,2,Kind::Activity,3,300,Pool::Hold)==Result::Installed);Reset(Pool::Hold);assert(!Owns(1,Pool::Hold));Clear(actor.process.stable);
 assert(allocations==deletions && dataAlloc==dataFree);
 puts("journey package contracts passed");
}
'''
with TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
    cpp.write_text(fixture + source + checks)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        "-Wno-misleading-indentation", *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
