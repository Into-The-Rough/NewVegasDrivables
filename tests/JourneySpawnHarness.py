"""Exercise production journey spawning with the shipped LVLN pool and generated roads."""
from pathlib import Path
from tempfile import TemporaryDirectory
import configparser
import json
import struct
import subprocess
import sys

from RiderJourneysHarness import fixture, source, root
sys.path.insert(0, str(root / "tools"))
from make_esp import manifest_records, value_bytes

records = {r.get("editor_id"): r for r in manifest_records(json.loads((root / "tools/esp_manifest.json").read_text()))}
pool = records["DrvTrafficDrivers"]
assert pool["signature"] == "LVLN"
script = next(s["text"] for s in records["DrvBicycleJourneyScript"]["subrecords"] if s["type"] == "SCTX")
assert "set rDrivers to DrvTrafficDrivers" in script
members = [struct.unpack("<HHIHH", value_bytes(s))[2] for s in pool["subrecords"] if s["type"] == "LVLO"]
assert members
config = configparser.ConfigParser(interpolation=None)
config.read(root / "config/NewVegasDrivables.ini")
bike = next(config[s] for s in config.sections() if config[s].get("sForm") == "New Vegas Drivables.esm|000AE6")
assert bike.getint("bBicycle") and bike.getint("bOneBody")
assert not bike.getint("bMotorcycle", fallback=0) and not bike.getint("bHoverBike", fallback=0)

begin = fixture.index(" namespace JourneyPair {")
end = fixture.index(" namespace JourneyPackages", begin)
fixture = fixture[:begin] + fixture[end:]
fixture = fixture.replace("namespace VehicleAccess {", "namespace RiderOutfit {unsigned dressed=0;void Dress(TESObjectREFR*){dressed++;}}namespace VehicleAccess {void Forget(unsigned){}")
fixture = fixture.replace("enum Kind{kLeftover,kRetiree,kAbandoned};void Forget(unsigned){}", "enum Kind{kLeftover,kRetiree,kAbandoned};void Forget(unsigned id){filedAs.erase(id);leftovers.erase(std::remove(leftovers.begin(),leftovers.end(),id),leftovers.end());}")
filing = "void Add(unsigned id,Kind kind,bool,unsigned=0){"
assert filing in fixture
#the first filing of a ref decides whether it is a ride, as in production
fixture = fixture.replace(filing, "void Add(unsigned id,Kind kind,bool ride,unsigned=0){filedAs.emplace(id,ride);")
fixture = fixture.replace("namespace Traffic {bool Enabled()", "namespace Traffic {bool budget=true;bool Enabled()")
fixture = fixture.replace("bool SpawnBudget(){return true;}", "bool SpawnBudget(){return budget;}")
fixture = fixture.replace("bool ClearOfDanger(const NiVector3&,const char**){return true;}", "")
fixture = fixture.replace("bool Clear(const NiVector3&,const char**){return true;}", 'bool safe=true,town=false;bool ClearOfDanger(const NiVector3&,const char**why){if(!safe&&why)*why="radiation";return safe;}'
	'bool Clear(const NiVector3&at,const char**why){if(town){if(why)*why="town";return false;}return ClearOfDanger(at,why);}')
fixture = "#include <cstring>\n#include <fstream>\n#include <map>\n#include <sstream>\nstd::map<unsigned,bool> filedAs;\n" + fixture
fixture += "\nconstexpr unsigned riderPoolID=" + str(int(pool["form_id"], 16)) + ";\n"
fixture += "constexpr unsigned selectedNPC=" + str(members[0]) + ";\n"
fixture += r'''
std::function<void()> onSpawn,onPersist;
bool spawnFails=false,wrongActor=false;
unsigned nativeCalls=0,placedRides=0,rideMoves=0,lastBase=0;
struct ExtraDataList;
using TESObjectCELL=Cell;
struct DataHandler {static DataHandler*GetSingleton(){static DataHandler data;return &data;}};
namespace Drivables {
 constexpr unsigned kAddr_PlaceAtMe=1;
 //a plain ride is created where it stands by the engine's placeobject, in the anchor's world
 template<class T>T ThisCall(unsigned addr,DataHandler*data,TESForm*base,NiVector3*pos,NiVector3*rot,TESObjectCELL*cell,TESWorldSpace*world,TESObjectREFR*actor,int primitive,ExtraDataList*extra){
  assert(addr==0x4698A0&&data&&base->refID==2&&pos&&rot&&!cell&&world&&!actor&&!primitive&&!extra);
  ++nativeCalls;++placedRides;lastBase=base->refID;Run(onSpawn);if(spawnFails)return nullptr;
  auto*ref=static_cast<TESObjectREFR*>(forms.at(1));ref->position=*pos;return static_cast<T>(ref);
 }
 unsigned SpawnedActorWorld(){return epoch;}
 template<class T>T CdeclCall(unsigned addr,TESObjectREFR*anchor,TESForm*base,unsigned count,unsigned distance,unsigned direction,float health){
  assert(addr==kAddr_PlaceAtMe&&anchor&&count==1&&distance==0&&direction==0&&health==1);
  assert(base->refID!=2);
  ++nativeCalls;lastBase=base->refID;Run(onSpawn);if(spawnFails)return nullptr;
  auto*ref=static_cast<TESObjectREFR*>(forms.at(wrongActor?1:3));
  ref->position=anchor->position;return static_cast<T>(ref);
 }
 void ThisCall(unsigned,TESObjectREFR*,bool persist){assert(persist);Run(onPersist);}
 void MoveToRef(TESObjectREFR*ref,TESObjectREFR*target,float x,float y,float z){
  ++moves;if(ref->refID==1&&!wrongActor)++rideMoves;ref->position={target->position.x+x,target->position.y+y,target->position.z+z};Run(onMove);
 }
}
'''
fixture = fixture.replace(" unsigned markerMoves=0;void MoveToRef(TESObjectREFR*,TESObjectREFR*,float,float,float){++markerMoves;}", "")
pair = (root / "drivables/JourneyPair.cpp").read_text()
pair = "\n".join(line for line in pair.splitlines() if not line.startswith("#include"))
checks = r'''
int main(int argc,char**argv){assert(argc==2);using namespace Drivables;using JourneyLedger::Stage;
 World world;world.refID=6;Cell cell{&world};world.cell=&cell;TESForm bicycleBase,riderBase,pool,bad;
 bicycleBase.refID=2;riderBase.refID=selectedNPC;riderBase.typeID=kFormType_TESNPC;
 pool.refID=riderPoolID;pool.typeID=kFormType_TESLevCharacter;bad.refID=900;
 TESObjectREFR bicycle,parking[2];Actor rider;bicycle.refID=1;rider.refID=3;
 bicycle.baseForm=&bicycleBase;rider.baseForm=&riderBase;bicycle.parentCell=rider.parentCell=&cell;
 auto&player=PlayerCharacter::player;player.parentCell=&cell;player.position={22208,-32608,6966.631f};
 forms={{1,&bicycle},{2,&bicycleBase},{3,&rider},{selectedNPC,&riderBase},{riderPoolID,&pool}};
 auto&content=JourneyContent::content;content.quest=5;content.world=6;content.revision=2;
 content.valid=content.enabled=true;content.approved=false;
 for(unsigned d=0;d<2;++d){auto&road=content.roads[d];
  std::ifstream file(std::string(argv[1])+"/config/drivables/journeys/novac188-auto-"+std::to_string(d)+".txt");
  assert(file);std::string line;while(std::getline(file,line)){if(line.empty()||line[0]=='#'||line[0]==';')continue;
   RoadSectionFollow::Node node;unsigned passing=0;std::istringstream row(line);
   assert(row>>node.point.x>>node.point.y>>node.point.z>>node.halfWidth>>node.heightTolerance>>node.speedLimit>>passing);
   node.passing=passing!=0;road.nodes.push_back(node);}
  assert(!RoadSectionFollow::Prepare(road));parking[d].refID=10+d;parking[d].persistentCell=&cell;
  auto p=road.nodes.front().point;parking[d].position={p.x,p.y,p.z};forms[10+d]=&parking[d];
  content.stops[d].parking=10+d;content.stops[d].seconds=90;content.stops[d].parkingAt[0]=p.x;content.stops[d].parkingAt[1]=p.y;content.stops[d].parkingAt[2]=p.z;
 }
 unsigned out=0;const char*error=nullptr;using namespace EncounterRefusals;Kind kind=kNone;
 auto spawn=[&](TESForm*base,bool manual=true){return RiderJourneys::Spawn(5,&bicycleBase,base,manual,out,&error,&kind);};
 auto reset=[&](){RiderJourneys::Reset();++epoch;leftovers.clear();nativeCalls=moves=poses=starts=live=0;
  retained=combat=visible=spawnFails=wrongActor=false;Traffic::budget=SpawnSafety::safe=true;SpawnSafety::town=false;
  player.position={22208,-32608,6966.631f};content.enabled=content.valid=true;};
 reset();assert(spawn(&pool));assert(out==3&&!error&&kind==kNone&&nativeCalls==2);
 JourneyLedger::Entry entry;assert(JourneyLedger::Read(0,entry));
 assert(entry.riderBase==selectedNPC&&entry.riderBase!=riderPoolID&&entry.vehicleBase==2&&leftovers.empty());
 assert(JourneyPair::Capture(3,entry.riderBase).id==3);
 RiderJourneys::Update(.3f);assert(poses==1);RiderJourneys::Update(.3f);assert(starts==1&&live);
 RiderJourneys::BeforeSave();assert(JourneyLedger::Read(0,entry));RiderJourneys::Reset();JourneyLedger::Put(0,entry);
 RiderJourneys::Update(.3f);assert(RiderJourneys::AliveFor(5)==1);
 //the population caps bind the director's spawns, a command answers only to the free slots
 content.approved=true;
 //the director's caps are one room check, the same the director's eligibility asks before it fires
 const char*room=nullptr;
 JourneyContent::population.loaded=1;assert(!spawn(&pool,false)&&strstr(error,"already loaded")&&kind==kCapacity);
 assert(!RiderJourneys::Room(&room)&&!strcmp(room,error));JourneyContent::population.loaded=2;
 JourneyContent::population.journeys=1;assert(!spawn(&pool,false)&&strstr(error,"slot")&&kind==kCapacity);
 assert(!RiderJourneys::Room(&room)&&!strcmp(room,error));JourneyContent::population.journeys=8;
 room=nullptr;assert(RiderJourneys::Room(&room)&&!room);
 content.approved=false;
 reset();assert(spawn(&riderBase));assert(JourneyLedger::Read(0,entry)&&entry.riderBase==selectedNPC);
 reset();assert(!spawn(&pool,false)&&nativeCalls==0&&strstr(error,"manual testing")&&kind==kSession);
 reset();assert(!spawn(&bad)&&nativeCalls==0&&strstr(error,"leveled NPC"));
 //one rider who parks and walks: bicycles, motorcycles and horses ride journeys, hover bikes and cars do not
 reset();profile.motorcycle=true;assert(spawn(&pool));profile.motorcycle=false;
 //a trip carries no ride wider than its roads were shown to, one that states no width carries a bicycle
 reset();profile.bicycle=false;profile.oneBody=false;profile.livingMount=true;assert(!spawn(&pool)&&nativeCalls==0&&kind==kPlace);
 reset();content.mounts=true;assert(spawn(&pool));content.mounts=false;profile.livingMount=false;
 reset();assert(!spawn(&pool)&&nativeCalls==0&&strstr(error,"supported"));profile.bicycle=profile.oneBody=true;
 //a wheeled ride wider than the trip's roads carry is given none either
 reset();content.rideHalfWidth=0;assert(!spawn(&pool)&&nativeCalls==0&&kind==kPlace);content.rideHalfWidth=35;
 reset();profile.hoverBike=true;assert(!spawn(&pool)&&nativeCalls==0&&strstr(error,"supported"));profile.hoverBike=false;
 reset();Traffic::budget=false;content.approved=true;assert(!spawn(&pool,false)&&strstr(error,"limit")&&kind==kCapacity);
 room=nullptr;assert(!RiderJourneys::Room(&room)&&!strcmp(room,error));content.approved=false;
 reset();content.enabled=false;assert(!spawn(&pool)&&strstr(error,"switched off")&&kind==kSession);
 reset();player.position={0,0,0};assert(!spawn(&pool)&&nativeCalls==0&&strstr(error,"within reach")&&kind==kPlace);
 //a settlement in the resume band and out of sight is a departure: the pair starts at its parking place
 reset();player.position={22208,-32608-6500,6966.631f};assert(spawn(&pool));
 assert(JourneyLedger::Read(0,entry)&&entry.progress==0&&entry.legs>=2&&entry.legs<=4&&std::fabs(bicycle.position.x-22208)<1&&std::fabs(bicycle.position.y+32608)<1);
 reset();visible=true;assert(!spawn(&pool)&&nativeCalls==0&&strstr(error,"in view")&&kind==kTransient);
 //a start asked for by name is that trip from that end's stop, seen or not, and no other trip
 {RiderJourneys::Start named{0,1};reset();visible=true;
  assert(RiderJourneys::Spawn(5,&bicycleBase,&pool,true,out,&error,&kind,&named)&&JourneyLedger::Read(0,entry)&&entry.trip==0&&entry.direction==1&&entry.progress==0);
  //but never onto a place another pair stands on, in view or not
  {unsigned made=nativeCalls;assert(!RiderJourneys::Spawn(5,&bicycleBase,&pool,true,out,&error,&kind,&named)&&nativeCalls==made&&strstr(error,"stands at that start")&&kind==kTransient);
   bicycle.position.y-=5000;rider.position.y-=5000;assert(RiderJourneys::Spawn(5,&bicycleBase,&pool,true,out,&error,&kind,&named));}
  named.trip=7;reset();assert(!RiderJourneys::Spawn(5,&bicycleBase,&pool,true,out,&error,&kind,&named)&&nativeCalls==0&&kind==kPlace);
  //or from a place that far along its road, below zero that far short of its end
  named={0,0,-500};reset();assert(RiderJourneys::Spawn(5,&bicycleBase,&pool,true,out,&error,&kind,&named)&&JourneyLedger::Read(0,entry)&&entry.progress>0&&std::fabs(entry.progress-(JourneyContent::content.roads[0].distance.back()-500))<1);visible=false;}
 reset();SpawnSafety::safe=false;assert(!spawn(&pool)&&nativeCalls==0&&strstr(error,"unsafe")&&kind==kTransient);
 //a town anchor keeps a new rider off the road through town, never off the trip's own stop
 reset();SpawnSafety::town=true;assert(!spawn(&pool)&&nativeCalls==0&&strstr(error,"unsafe"));
 reset();SpawnSafety::town=true;player.position={22208,-32608-6500,6966.631f};assert(spawn(&pool));
 assert(JourneyLedger::Read(0,entry)&&entry.progress==0);
 //a start another pair stands on is not offered again
 {unsigned made=nativeCalls;assert(!spawn(&pool)&&nativeCalls==made&&strstr(error,"unsafe")&&kind==kTransient);
  bicycle.position.y-=5000;rider.position.y-=5000;assert(spawn(&pool));}
 reset();spawnFails=true;assert(!spawn(&pool)&&nativeCalls==1&&!JourneyLedger::Read(0,entry)&&strstr(error,"created")&&kind==kTransient);
 reset();onSpawn=[](){++epoch;};assert(!spawn(&pool)&&!JourneyLedger::Read(0,entry));
 reset();onPersist=[](){++epoch;};assert(!spawn(&pool)&&!JourneyLedger::Read(0,entry));
 reset();onMove=[](){RiderJourneys::Reset();};assert(!spawn(&pool)&&!JourneyLedger::Read(0,entry));
 reset();wrongActor=true;assert(!spawn(&pool)&&!JourneyLedger::Read(0,entry));
 //a pair made out of sight and then looked at is let go where it stands, nobody waits in the road to be looked away from
 reset();assert(spawn(&pool));visible=true;RiderJourneys::Update(.3f);RiderJourneys::Update(.3f);assert(poses==0&&starts==1&&live);visible=false;
 //a trip is offered by the box its roads lie in when the catalogue gives one, however its stops line up
 reset();content.bounded=true;content.low[0]=content.low[1]=90000;content.high[0]=content.high[1]=95000;assert(!spawn(&pool)&&kind==kPlace);
 reset();content.low[0]=player.position.x-100;content.low[1]=player.position.y-100;content.high[0]=player.position.x+100;content.high[1]=player.position.y+100;assert(spawn(&pool));
 content.bounded=false;
 //the ride of every pair made so far was created in place and never moved
 assert(placedRides&&!rideMoves);
 //a faction's own trip is not offered with none of its people placed near its ends, nothing is made
 reset();content.faction="PowderGangers";CensusKinds::listed="PowderGangers";
 {unsigned made=nativeCalls;assert(!spawn(&pool)&&nativeCalls==made&&!RiderJourneys::ResidentsRefused());}
 //with none placed its standing rider is who is made, asked for by the faction's own kind
 TESForm standingBase;standingBase.refID=778;standingBase.typeID=kFormType_TESNPC;forms[778]=&standingBase;CensusRiders::standing=778;
 reset();CensusKinds::kind="PowderGangers";assert(spawn(&pool)&&lastBase==778&&CensusRiders::standingAsked==1);
 CensusKinds::kind="";CensusRiders::standing=0;forms.erase(778);
 //one of them placed there is who is made to ride it, and whoever is made is still refused unless it is the faction's
 TESForm ownBase;ownBase.refID=777;ownBase.typeID=kFormType_TESNPC;forms[777]=&ownBase;PlacementCensus::own=777;
 reset();noted=0;assert(!spawn(&pool)&&lastBase==777&&PlacementCensus::asked==1&&RiderJourneys::ResidentsRefused()&&kind==kTransient&&noted==3);
 reset();CensusKinds::kind="Legion";assert(!spawn(&pool)&&RiderJourneys::ResidentsRefused());
 reset();CensusKinds::kind="PowderGangers";assert(spawn(&pool)&&lastBase==777&&!RiderJourneys::ResidentsRefused());
 //a refused pair is filed for clearing, the ride as a ride whatever it is made of: a horse is an actor too
 {Actor horse;horse.refID=1;horse.baseForm=&bicycleBase;horse.parentCell=&cell;forms[1]=&horse;
  reset();filedAs.clear();CensusKinds::kind="Legion";assert(!spawn(&pool)&&filedAs.at(1)&&!filedAs.at(3));
  forms[1]=&bicycle;reset();filedAs.clear();assert(!spawn(&pool)&&filedAs.at(1)&&!filedAs.at(3));}
 content.faction.clear();CensusKinds::kind="";CensusKinds::listed="";PlacementCensus::own=0;forms.erase(777);
 //two trips in reach, the second the first set 3500 east: with nobody hostile either is ridden and the pair stays where it was made
 {auto&second=JourneyContent::second;second=content;second.index=1;second.name="other";
  for(unsigned d=0;d<2;++d){for(auto&n:second.roads[d].nodes){n.point.x+=3500;}
   assert(!RoadSectionFollow::Prepare(second.roads[d]));second.stops[d].parkingAt[0]+=3500;}
  JourneyContent::trips=2;bool rode[2]={};
  for(int n=0;n<40;++n){reset();assert(spawn(&pool)&&JourneyLedger::Read(0,entry)&&entry.trip<2);rode[entry.trip]=true;}
  assert(rode[0]&&rode[1]);
  //someone hostile at a stop of the first: drawn or not, the rider rides the second, and one made at the first's place is moved to its own unseen
  SpawnSafety::hostileAt={content.stops[0].parkingAt[0],content.stops[0].parkingAt[1],0};SpawnSafety::hostileReach=1500;
  for(int n=0;n<40;++n){reset();assert(spawn(&pool)&&!error&&JourneyLedger::Read(0,entry)&&entry.trip==1&&leftovers.empty());
   RiderJourneys::Update(.3f);RiderJourneys::Update(.3f);
   const auto place=RoadSectionFollow::At(second.roads[entry.direction],entry.progress);
   assert(std::hypot(bicycle.position.x-place.x,bicycle.position.y-place.y)<200);}
  //hostile wherever it could ride, it is not started and the refusal says so
  SpawnSafety::hostileReach=1e6f;reset();assert(!spawn(&pool)&&strstr(error,"would fight")&&kind==kTransient&&RiderJourneys::ResidentsRefused()&&!leftovers.empty());
  SpawnSafety::hostileReach=0;JourneyContent::trips=1;}
 puts("journey spawn: shipped leveled rider pool -> resolved NPC -> mounted ride -> reload; refusal kinds, ride filing, room and callback contracts passed");
}
'''
with TemporaryDirectory() as tmp:
    cpp,exe=Path(tmp)/"test.cpp",Path(tmp)/"test"
    cpp.write_text(fixture+pair+source+checks)
    for flags in [["-O2"],["-O1","-g","-fsanitize=address,undefined","-fno-omit-frame-pointer"]]:
        subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-Wno-multichar",*flags,"-I",str(root),str(cpp),"-o",str(exe)],check=True)
        subprocess.run([str(exe),str(root)],check=True)
