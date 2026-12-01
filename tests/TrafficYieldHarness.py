"""Run the real targeted pedestrian owner and traffic policy together."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
overlay = Path(sys.argv[1]) if len(sys.argv) > 1 else root
fixture = (root / "tests/PedestrianAvoidanceHarness.cpp").read_text()
fixture = fixture[:fixture.index("int main()")]
fixture = fixture.replace("bool ProbeRay(float x0", "static void (*onRay)() = nullptr;\n\tbool ProbeRay(float x0")
fixture = fixture.replace("assert(!skip); ++rays; *done=complete; *fraction=0.5f;",
    "assert(!skip); ++rays; *done=complete; *fraction=0.5f; if(onRay)onRay();")
if "bool GetIsReference()" not in fixture:
    fixture = fixture.replace("bool IsActor() { return isActor; }", "bool IsActor() { return isActor; }\n"
        "bool GetIsReference() { return typeID == 1 || isActor; }")
if "GetCharacterController()" not in fixture:
    fixture = fixture.replace("AnimData* GetAnimData() { return anim; }", "void* controller=this;\n"
        "void* GetCharacterController() { return controller; }\n"
        "AnimData* GetAnimData() { return anim; }")
if "bool RideVehicleRidden(" not in fixture:
    fixture = fixture.replace("bool RideVehicleForDriver(unsigned) { return false; }",
        "bool RideVehicleForDriver(unsigned) { return false; }\n"
        "bool RideVehicleRidden(unsigned id) { return id == 99 || id == 100; }")
fixture += r'''
#define TRAFFIC_YIELD_TEST
#include "src/TrafficFrustration.cpp"
#include "src/TrafficYield.cpp"
namespace TY = Drivables::TrafficYield;
namespace PA = Drivables::PedestrianAvoidance;
static TY::Decision Frame(Fixture& f, float dt=.1f, bool front=true, bool blocked=true, unsigned binding=0) {
 PA::Update(dt);
 if (!Active()) f.actor.process.action=kAnimAction_None;
 TY::Tick(dt);
 return TY::Update(99,1,front,blocked,0,Drivables::s_cfg,dt,binding);
}
static void Targeted() {
 Fixture f;TY::Reset();Drivables::s_playerSession.driving=false;
 auto ticket=RequestYield(99,1,false);assert(ticket.serial&&Active()&&issued==1&&!spoken);
 assert(ObserveYield(99,1,ticket).result==YieldResult::Moving);
 auto first=s_entries[0].destination;
 assert(!RequestYield(99,1,true).serial);
 for(int i=0;i<8;i++)PA::Update(.1f);
 assert(!Active()&&ObserveYield(99,1,ticket).result==YieldResult::Finished);
 f.actor.process.action=kAnimAction_None;
 auto retry=RequestYield(99,1,true);assert(retry.serial&&retry.serial!=ticket.serial&&Active());
 assert((s_entries[0].destination.x-f.actor.position.x)*(first.x-f.actor.position.x)<0);
 CancelYield(ticket);assert(Active());CancelYield(retry);assert(!Active());
 assert(!RequestYield(99,1,false).serial);

 f.Again();hasDodge=hasStrafe=false;assert(!RequestYield(99,1,false).serial&&!Active());
 f.Again();hasDodge=hasStrafe=true;ground=false;assert(!RequestYield(99,1,false).serial);ground=true;
 f.Again();complete=false;assert(!RequestYield(99,1,false).serial);complete=true;
 f.Again();f.actor.actorType=0;assert(!RequestYield(99,1,false).serial);f.actor.actorType=1;
 f.Again();f.actor.combat=true;assert(!RequestYield(99,1,false).serial);f.actor.combat=false;

 f.Again();onDodge=[](Actor*){assert(!RequestYield(99,1,false).serial);Reset();};
 assert(!RequestYield(99,1,false).serial&&!Active());onDodge=nullptr;
 f.Again();onDodge=[](Actor*){((TESObjectREFR*)forms[99])->root=(NiAVObject*)123;};
 assert(!RequestYield(99,1,false).serial&&!Active());onDodge=nullptr;f.hull.root=(NiAVObject*)&f.hull;
 f.Again();ticket=RequestYield(99,1,false);assert(ticket.serial);f.actor.root=(NiAVObject*)123;
 assert(ObserveYield(99,1,ticket).result==YieldResult::Interrupted);CancelYield(ticket);
 assert(f.actor.mover.forcedMoveMode);f.actor.mover.ClearForcedMoveMode();f.actor.root=(NiAVObject*)&f.actor;
 f.Again();ticket=RequestYield(99,1,false);assert(ticket.serial);f.actor.process.controller=nullptr;
 assert(ObserveYield(99,1,ticket).result==YieldResult::Unavailable);CancelYield(ticket);f.actor.process.controller=&f.actor;
 f.Again();ticket=RequestYield(99,1,false);assert(ticket.serial);
 for(int i=0;i<30;i++)PA::Update(.1f);
 assert(!Active()&&ObserveYield(99,1,ticket).result==YieldResult::Interrupted);
 f.Again();Drivables::onRay=[](){Reset();Drivables::onRay=nullptr;};
 assert(!RequestYield(99,1,false).serial&&!Active());
 f.Again();Drivables::onRay=[](){((Actor*)forms[1])->root=nullptr;Drivables::onRay=nullptr;};
 assert(!RequestYield(99,1,false).serial&&!Active());f.actor.root=(NiAVObject*)&f.actor;
 f.Again();auto gone=new Actor;gone->refID=3;gone->position={600,0,0};forms[3]=gone;
 Drivables::onRay=[](){auto actor=(Actor*)forms[3];forms.erase(3);delete actor;Drivables::onRay=nullptr;};
 assert(!RequestYield(99,3,false).serial&&!Active());
 f.Again();Drivables::s_playerSession.driving=true;gone=new Actor;gone->refID=3;gone->position={600,0,0};forms[3]=gone;f.node.data=gone;
 Drivables::onRay=[](){auto actor=(Actor*)forms[3];forms.erase(3);delete actor;Drivables::onRay=nullptr;};
 PA::Update(.1f);assert(!Active());f.node.data=&f.actor;
 TY::Reset();
}
static void Runtime() {
 Fixture f;TY::Reset();Drivables::s_playerSession.driving=false;
 for(int i=0;i<40;i++)Frame(f,.1f,false);
 assert(issued==0);
 unsigned signals=0;
 for(int i=0;i<80;i++)signals+=Frame(f).reassess;
 assert(issued==2&&signals==1&&!Active());
 assert(TY::s_entries[0].policy.failures==2);
 f.actor.process.controller=(void*)123;Frame(f);
 assert(TY::s_entries[0].policy.failures==0&&!TY::s_entries[0].movement.serial);
 f.actor.process.controller=&f.actor;
 Frame(f,.1f,true,false);assert(!TY::s_entries[0].vehicle);
 TY::Reset();f.Again();issued=0;hasDodge=hasStrafe=false;
 for(int i=0;i<200;i++)assert(!Frame(f).reassess);
 assert(TY::s_entries[0].policy.failures==0);
 TY::Reset();f.Again();hasDodge=hasStrafe=true;issued=0;
 Frame(f);assert(issued==1);
 float direction=s_entries[0].destination.x>f.actor.position.x?1.f:-1.f;
 for(int i=0;i<50;i++){f.actor.position.x+=3*direction;assert(!Frame(f).reassess);}
 assert(TY::s_entries[0].policy.failures==0&&issued==1);
 for(int i=0;i<20;i++)Frame(f);
 assert(TY::s_entries[0].policy.failures==1);
 TY::Reset();f.Again();issued=0;
 Frame(f);f.actor.combat=true;Frame(f);assert(TY::s_entries[0].policy.failures==0&&!Active());f.actor.combat=false;
 TY::Reset();f.Again();issued=0;
 onDodge=[](Actor*){TY::Reset();};Frame(f);assert(!Active()&&!TY::s_entries[0].vehicle);onDodge=nullptr;
 TY::Reset();f.Again();issued=0;
 Frame(f);TY::Tick(1.1f);assert(!Active()&&!TY::s_entries[0].vehicle);
 TY::Reset();
}
static void Budget() {
 Fixture f;TY::Reset();Drivables::s_playerSession.driving=false;
 Actor second;second.refID=2;second.position={600,0,0};forms[2]=&second;
 TESObjectREFR source;source.refID=100;forms[100]=&source;
 TY::Tick(.1f);TY::Update(99,1,true,true,0,Drivables::s_cfg,.1f);
 TY::Update(100,2,true,true,0,Drivables::s_cfg,.1f);assert(issued==1);
 TY::Tick(.1f);TY::Update(100,2,true,true,0,Drivables::s_cfg,.1f);assert(issued==2);
 TY::Reset();forms.erase(2);forms.erase(100);
}
static void SourceBinding() {
 Fixture f;TY::Reset();Drivables::s_playerSession.driving=false;
 Frame(f,.1f,true,true,17);assert(Active()&&TY::s_entries[0].sourceBinding==17);
 auto old=TY::s_entries[0].movement;auto root=f.hull.root;
 Frame(f,.1f,true,true,18);
 assert(f.hull.root==root&&!Active()&&!f.actor.mover.forcedMoveMode);
 assert(TY::s_entries[0].sourceBinding==18&&!TY::s_entries[0].movement.serial&&TY::s_entries[0].policy.failures==0);
 assert(!FindYield(old));
 for(int i=0;i<140;i++)Frame(f,.1f,true,true,18);
 assert(TY::s_entries[0].policy.failures==2);
 Frame(f,.1f,true,true,19);
 assert(f.hull.root==root&&TY::s_entries[0].sourceBinding==19&&TY::s_entries[0].policy.failures==0);
 TY::Reset();f.Again();Frame(f,.1f,true,true,20);assert(Active());
 TY::Update(99,1,true,true,0,Drivables::s_cfg,0,21);
 assert(!Active()&&!TY::s_entries[0].movement.serial);
 TY::Reset();f.Again();Frame(f,.1f,true,true,22);assert(Active());
 f.hull.root=(NiAVObject*)123;Frame(f,.1f,true,true,22);
 assert(!Active()&&!TY::s_entries[0].movement.serial&&TY::s_entries[0].policy.failures==0);
 TY::Reset();f.hull.root=root;
}
int main(){Prediction();Movement();GroundRoutes();Speech();Simultaneous();Targeted();Runtime();Budget();SourceBinding();
 puts("traffic yield: legacy owner, admitted attempts, alternate route, progress, convoy front and reset/replacement passed");}
'''
with TemporaryDirectory() as temp:
    cpp, binary = Path(temp) / "yield.cpp", Path(temp) / "yield"
    cpp.write_text(fixture)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]]:
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", *flags,
                        "-I", str(overlay), "-I", str(root), str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True, timeout=30)
