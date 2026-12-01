"""Connect the production journey lifecycle to its actual native-package owner."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

from RiderJourneysHarness import fixture, source, root


def replace_block(text, marker, replacement):
    start = text.index(marker)
    end = text.index("{", start) + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    if text[end:end + 1] == ";":
        end += 1
    return text[:start] + replacement + text[end:]


fixture = replace_block(fixture, "struct TESPackage", r'''
enum{kPackageFlag_AlwaysRun=1<<13};
struct TESPackage {
 enum {kPackageType_Follow=1,kPackageType_Travel=6,kPackageType_Sandbox=12,kPackageType_DoNothing=27,kTargetType_Refr=0};
 struct Location {TESObjectREFR*target=nullptr;unsigned radius=0;} data;
 struct Target {unsigned kind=99,distance=0;TESObjectREFR*ref=nullptr;} tdata;
 Location*location=&data;Target*target=&tdata;
 unsigned refID=0,type=0,packageFlags=0,refs=0;
 bool created=false,procedures=false;
 bool IsCreated(){return created;}
};
struct PackageInfo {TESPackage*package=nullptr;char*actorPkgData=nullptr;};
unsigned allocations=0,deletions=0,dataAlloc=0,dataFree=0,installs=0,packageStops=0;
std::function<void()> beforePut,afterPut,afterStop;
void Run(std::function<void()>&);
void Clear(PackageInfo&lease){auto*p=lease.package;lease.package=nullptr;
 if(p&&--p->refs==0&&p->created){++deletions;delete p;}
 if(lease.actorPkgData){delete[]lease.actorPkgData;lease.actorPkgData=nullptr;++dataFree;}}
void Assign(PackageInfo&lease,TESPackage*p){Clear(lease);lease.package=p;
 if(p){++p->refs;if(p->type==12){lease.actorPkgData=new char[100];++dataAlloc;}}}
''')
fixture = replace_block(fixture, "struct BaseProcess", r'''
struct BaseProcess {
 PackageInfo stable;PackageInfo&currentPackage=stable;TESPackage*interrupt=nullptr;
 TESPackage*GetStablePackage(){return stable.package;}
 TESPackage*GetCurrentPackage(){return stable.package;}
 TESPackage*GetInterruptPackage(){return interrupt;}
 void StopStablePackage(){++packageStops;Clear(stable);Run(afterStop);}
};
''')
fixture = fixture.replace("bool IsActor()override{return true;}bool IsCharacter()", r'''
 void PutCreatedPackage(TESPackage*p,bool interrupt,bool reset){
  assert(!interrupt&&reset&&p->created&&p->procedures&&(p->packageFlags&4)&&p->refs);
  ++installs;Run(beforePut);assert(p->refs);
  if(baseProcess)Assign(baseProcess->stable,p);
  Run(afterPut);assert(p->refs);
 }
 bool IsActor()override{return true;}bool IsCharacter()''')
fixture = replace_block(fixture, " namespace JourneyPackages", "")
follower_idle = "float enteredAt=0,advance=0,heldFor=0,drive=0;"
assert fixture.count(follower_idle) == 1
fixture = fixture.replace(follower_idle, "float enteredAt=0,advance=0,heldFor=0,drive=.5f;")
fixture = fixture.replace("++starts;live=1;return true;", r'''
 if(JourneyPackages::Owns(r.driver->refID)){
  std::fputs("FAIL: the ride must seat the rider before any journey package\n",stderr);std::abort();}
 ++starts;live=1;return true;''')
fixture += r'''
template<class R>R CdeclCall(unsigned address,unsigned type){assert(address==0x670B90);
 auto*p=new TESPackage;p->type=type;p->refID=0xFF100000+allocations++;return p;}
void ThisCall(unsigned at,PackageInfo*lease,TESPackage*p,std::nullptr_t){assert(at==0x8C6080);Assign(*lease,p);}
void ThisCall(unsigned at,PackageInfo*lease){assert(at==0x8C5EF0);Clear(*lease);}
void ThisCall(unsigned at,TESPackage*p,bool value){assert(value);
 if(at==0x674D70)p->created=true;else{assert(at==0x826B90);p->packageFlags|=4;}}
void ThisCall(unsigned at,TESPackage*p,std::nullptr_t){assert(at==0x6777B0);p->procedures=true;}
void ThisCall(unsigned at,TESPackage::Location*l,TESObjectREFR*t){assert(at==0x67F3C0);l->target=t;}
void ThisCall(unsigned at,TESPackage::Location*l,unsigned radius){assert(at==0x67F1F0);l->radius=radius;}
void ThisCall(unsigned at,TESPackage::Target*t,unsigned v){if(at==0x6800B0)t->kind=v;else{assert(at==0x403550);t->distance=v;}}
void ThisCall(unsigned at,TESPackage::Target*t,TESObjectREFR*r){assert(at==0x680110);t->ref=r;}
namespace Drivables{unsigned SpawnedActorWorld(){return epoch;}}
'''
packages = (root / "drivables/JourneyPackages.cpp").read_text()
packages = "\n".join(line for line in packages.splitlines() if not line.startswith("#include"))
checks = r'''
int main(){using namespace Drivables;using JourneyLedger::Stage;
 World world;world.refID=6;Cell cell{&world};TESForm bikeBase,riderBase;
 bikeBase.refID=2;riderBase.refID=4;TESObjectREFR bike,parking[2],activity[2];Actor rider;
 bike.refID=1;rider.refID=3;bike.baseForm=&bikeBase;rider.baseForm=&riderBase;
 bike.parentCell=rider.parentCell=&cell;auto&player=PlayerCharacter::player;player.parentCell=&cell;
 forms={{1,&bike},{3,&rider}};auto&content=JourneyContent::content;
 content.quest=5;content.world=6;content.revision=7;content.valid=content.approved=content.enabled=true;
 for(unsigned d=0;d<2;++d){auto&road=content.roads[d];
  for(unsigned i=0;i<=20;++i){road.nodes.push_back({{0,float(d?6000-i*300:i*300),0},180,100,4,true});
   content.travelSeconds[d].push_back(i*300.0/280);}
  assert(!RoadSectionFollow::Prepare(road));parking[d].refID=10+d;activity[d].refID=20+d;
  parking[d].position={0,float(d*6000),0};activity[d].position={500,float(d*6000),0};
  forms[10+d]=&parking[d];forms[20+d]=&activity[d];content.stops[d].parking=10+d;content.stops[d].activity=20+d;content.stops[d].seconds=20;
 }
 TESPackage sandbox; sandbox.refID=100;sandbox.type=12;
 auto reset=[&](Stage stage=Stage::Boarding){
  beforePut=afterPut=afterStop={};RiderJourneys::Reset();Clear(rider.process.stable);++epoch;
  assert(allocations==deletions&&dataAlloc==dataFree);
  rider.baseProcess=&rider.process;rider.process.interrupt=nullptr;rider.dead=rider.disabled=false;
  Assign(rider.process.stable,&sandbox);live=starts=stops=moves=poses=0;clear=ready=true;
  retained=combat=visible=false;leftovers.clear();bike.position=rider.position={0,0,0};player.position={1000,1000,0};
  JourneyLedger::Entry e;e.vehicle=1;e.vehicleBase=2;e.rider=3;e.riderBase=4;
  e.quest=5;e.world=6;e.revision=7;e.stage=stage;e.legs=4;JourneyLedger::Put(0,e);
 };
 auto tick=[](float dt=.3f){RiderJourneys::Update(dt);};
 auto stage=[](){JourneyLedger::Entry e;assert(JourneyLedger::Read(0,e));return e.stage;};
 //riding leaves the rider on the base package, nothing of ours in the slot
 auto hold=[&](){auto*p=rider.process.GetStablePackage();assert(!JourneyPackages::Owns(3)&&(!p||!p->created));};
 reset();tick();assert(starts==1&&live&&stage()==Stage::Riding);tick();hold();
 unsigned count=installs;for(unsigned i=0;i<20;++i)tick();hold();assert(installs==count&&leftovers.empty());
 TESPackage chatter;chatter.refID=0xFF002000;chatter.type=28;chatter.created=true;
 rider.process.interrupt=&chatter;tick();hold();assert(live&&stage()==Stage::Riding);rider.process.interrupt=nullptr;
 RiderJourneys::BeforeSave();assert(!JourneyPackages::Owns(3));
 Config config;auto controls=RiderJourneys::Controls(&bike,config,0,0,.016f,false,4);assert(controls.brake==0&&controls.throttle>0);
 tick();hold();assert(live&&stage()==Stage::Riding&&starts==1);
 TESPackage spectator;spectator.refID=0xFF002100;spectator.type=24;spectator.created=true;spectator.refs=1;
 Assign(rider.process.stable,&spectator);count=installs;tick();
 assert(stage()==Stage::Riding&&live&&installs==count&&!JourneyPackages::Owns(3)&&rider.process.GetStablePackage()==&spectator);
 controls=RiderJourneys::Controls(&bike,config,0,0,.016f,false,4);assert(controls.brake==0&&controls.throttle>0);
 tick();assert(installs==count&&rider.process.GetStablePackage()==&spectator&&live);
 Clear(rider.process.stable);Assign(rider.process.stable,&sandbox);tick();hold();assert(live&&stage()==Stage::Riding&&installs==count&&starts==1);
 reset(Stage::WalkToActivity);rider.position=bike.position;tick();
 auto*pkg=rider.process.GetStablePackage();assert(pkg&&pkg->type==6);
 Assign(rider.process.stable,&spectator);count=installs;tick();
 assert(stage()==Stage::WalkToActivity&&installs==count&&rider.process.GetStablePackage()==&spectator);
 Clear(rider.process.stable);tick();pkg=rider.process.GetStablePackage();assert(pkg&&pkg->type==6&&installs==count+1);
 reset();tick();tick();hold();
 JourneyLedger::Entry saved;RiderJourneys::BeforeSave();assert(JourneyLedger::Read(0,saved));
 RiderJourneys::Reset();JourneyLedger::Put(0,saved);live=0;tick();tick();tick();hold();assert(live&&stage()==Stage::Riding);

 for(unsigned d=0;d<2;++d){
  JourneyNavigation::phase=RoadSectionFollow::Phase::Arrived;
  RiderJourneys::Controls(&bike,config,0,0,.016f,false,4);tick();assert(stage()==Stage::Parking);
  bike.position=parking[d^1].position;rider.position=bike.position;
  tick();assert(!live&&stage()==Stage::WalkToActivity);
  auto*p=rider.process.GetStablePackage();assert(p&&p->type==6&&p->location->target==&activity[d^1]);
  rider.position=activity[d^1].position;tick();tick();p=rider.process.GetStablePackage();
  assert(stage()==Stage::Activity&&p&&p->type==12&&rider.process.stable.actorPkgData);
  RiderJourneys::BeforeSave();assert(!rider.process.GetStablePackage());tick();assert(stage()==Stage::Activity);
  tick(21);tick();p=rider.process.GetStablePackage();assert(p&&p->type==6&&p->location->target==&bike);
  rider.position=bike.position;JourneyNavigation::phase=RoadSectionFollow::Phase::Driving;
  tick();tick();tick();hold();assert(live&&stage()==Stage::Riding&&leftovers.empty());
 }
 //a suspended rider still in the saddle is the seat's, once on foot the hold keeps the base package from moving it while the ledger does
 reset();world.cell=&cell;tick();tick();hold();player.position={0,20000,0};tick(7);assert(live);hold();
 assert(JourneyLedger::Read(0,saved)&&saved.suspended);live=0;tick();
 {auto*p=rider.process.GetStablePackage();assert(p&&p->type==27&&p->created&&JourneyPackages::Owns(3));}
 player.position={0,0,0};visible=true;tick();tick();world.cell=nullptr;
 tick();hold();assert(live&&stage()==Stage::Riding&&moves==0);

 for(bool interrupt:{false,true})for(bool riding:{false,true}){
  reset();if(riding){tick();tick();hold();}
  TESPackage script;script.refID=900;script.type=6;script.packageFlags=0x4000;
  if(interrupt)rider.process.interrupt=&script;else Assign(rider.process.stable,&script);
  if(riding){controls=RiderJourneys::Controls(&bike,config,0,0,.016f,false,4);assert(controls.brake==0&&controls.throttle>0);}
  //a scripted order on a boarding rider is seen on the first riding poll, after the seat
  count=installs;tick();if(!riding)tick();assert(stage()==Stage::Finished&&!live&&installs==count);
  controls=RiderJourneys::Controls(&bike,config,0,0,.016f,false,4);assert(controls.brake==1&&!controls.throttle);
  if(interrupt)assert(rider.process.interrupt==&script);else assert(rider.process.GetStablePackage()==&script);
  rider.process.interrupt=nullptr;Clear(rider.process.stable);
 }
 //package operations happen in the walking stages; a scripted order arriving inside one ends the trip
 for(unsigned boundary=0;boundary<3;++boundary){
  reset(Stage::WalkToActivity);TESPackage script;script.refID=901;script.type=6;script.packageFlags=0x4000;
  if(boundary==0){assert(JourneyPackages::Set(3,4,JourneyPackages::Kind::Hold,0,0)==JourneyPackages::Result::Installed);
   afterStop=[&](){rider.process.interrupt=&script;};}
  else if(boundary==1)beforePut=[&](){rider.process.interrupt=&script;};
  else afterPut=[&](){rider.process.interrupt=&script;};
  tick();assert(stage()==Stage::Finished&&!live&&starts==0&&rider.process.interrupt==&script);
  rider.process.interrupt=nullptr;Clear(rider.process.stable);
 }
 //a fight stops the ride and waits; the rider remounts when it is over
 reset();tick();combat=true;tick();assert(stage()==Stage::Boarding&&!live&&!JourneyPackages::Owns(3));
 tick();assert(stage()==Stage::Boarding&&!live&&starts==1);combat=false;tick();assert(stage()==Stage::Riding&&live&&starts==2);
 reset();tick();retained=true;tick();assert(stage()==Stage::Finished&&!live&&leftovers.size()==1&&leftovers[0]==3);
 //a reset inside a walking-stage package installation leaves no ledger and starts nothing
 reset(Stage::WalkToActivity);beforePut=[](){RiderJourneys::Reset();};tick();assert(!JourneyLedger::Read(0,saved)&&starts==0);
 reset(Stage::WalkToActivity);afterPut=[](){RiderJourneys::Reset();};tick();assert(!JourneyLedger::Read(0,saved)&&starts==0);
 reset();tick();RiderJourneys::Reset();Clear(rider.process.stable);
 assert(allocations==deletions&&dataAlloc==dataFree);
 puts("connected journey/package ownership: ride, interruptions, stops, return, save/load, unload, theft and callback resets passed");
}
'''
with TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
    cpp.write_text(fixture + packages + source + checks)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
                        *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
