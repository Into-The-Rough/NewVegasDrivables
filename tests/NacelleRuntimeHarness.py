#!/usr/bin/env python3
"""exercise production nacelle publication, owned inputs and cosave lifecycle."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/Rotorcraft.cpp').read_text()
def function(signature):
    start = source.index(signature)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

fixture = r'''
#include "dynamics/NacelleDynamics.h"
#include <algorithm>
#include <map>
#include <vector>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
using UInt32=unsigned; using UInt8=unsigned char;
void Log(const char*,...) {}
struct NiVector3 { float x=0,y=0,z=0; NiVector3 PS() const {return *this;} };
struct NiMatrix33 {
 float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 void FromEulerPRY(NiVector3 v) {
  float c=std::cos(v.x),s=std::sin(v.x);
  *this=NiMatrix33(); cr[1][1]=cr[2][2]=c; cr[1][2]=s; cr[2][1]=-s;
 }
 bool operator==(const NiMatrix33& b) const {
  for(int i=0;i<3;++i)for(int j=0;j<3;++j)if(std::fabs(cr[i][j]-b.cr[i][j])>.00001f)return false;
  return true;
 }
};
constexpr UInt32 kAddr_MatrixFromEuler=0xA59540;
void ThisCall(UInt32 address,NiMatrix33* out,float x,float y,float z){
 if(address!=0xA59540||y||z)std::abort();
 out->FromEulerPRY({x,y,z});
}
struct NiUpdateData { bool updateControllers=false; };
struct NiFixedString {std::string text; static NiFixedString Intern(const char* name){return {name};}};
struct NiAVObject {
 struct {NiMatrix33 rotate;} m_transformLocal;
 std::map<std::string,NiAVObject*> nodes;
 unsigned updates=0;
 NiAVObject* GetObjectByName(NiFixedString* name){auto i=nodes.find(name->text);return i==nodes.end()?nullptr:i->second;}
 void UpdateDownwardPass(const NiUpdateData& data,UInt32 flags){if(data.updateControllers||flags)std::abort();++updates;}
};
using NiNode=NiAVObject;
struct TESForm { bool isRef=true; bool GetIsReference(){return isRef;} };
struct TESObjectREFR:TESForm {NiNode* root=nullptr; NiNode* GetRefNiNode(){return root;}};
std::map<UInt32,TESObjectREFR> forms;
TESForm* LookupForm(UInt32 id){auto i=forms.find(id);return i==forms.end()?nullptr:&i->second;}
namespace FlightPlanner {
 constexpr float kGameUnitsPerMetre=70;
 inline float GameToMetres(float g){return g/kGameUnitsPerMetre;}
 constexpr float kSupportGraceSeconds=.5f;
 struct State {
  bool supportEverSeen=false;float supportAge=0,supportGap=0;
  struct {int status=0;float gap=0;} landingSite;
  struct {NiVector3 velocity;bool hasBody=false;UInt32 proxyRefID=0;float yaw=0;} snap;
 };
}
namespace LandingFootprint {constexpr int kSafe=1;}
namespace VertibirdGear {constexpr float kApproachSpeed=14;}
struct Config {bool rotorcraft=true;float topSpeed=4200;};
struct VehicleSessionState {
 bool driveActive=false,engineOn=false,hoverClimbRequested=false,airborne=false,flightAuthority=false;
 UInt32 vehRefID=0,hkProxyID=0;
 float engStartTimer=0,hoverVertCmd=0,dmgHpFrac=1,rotorDamageTime=0;
 struct {float fvWX=0,fvWY=0,speed=0;} planarMotion;
 Config cfg;FlightPlanner::State flight;
};
constexpr UInt32 kMaxAiSessions=2;
VehicleSessionState s_playerSession,s_aiSessions[kMaxAiSessions];
std::map<UInt32,VehicleSessionState> coasts;
VehicleSessionState* UnoccupiedCoastBank(UInt32 id){auto i=coasts.find(id);return i==coasts.end()?nullptr:&i->second;}
bool UsesRotorcraftPresentation(const Config& c){return c.rotorcraft;}
bool IsVtolAircraft(const Config& c){return c.rotorcraft;}
bool HullHasRotors(UInt32){return true;}
namespace VertibirdInstruments {struct State{};void Hide(NiNode*){}}
namespace RotorcraftDamage {struct Performance{float rattle=0;};Performance Evaluate(float,float,float,bool,UInt32){return {};}}
namespace RotorcraftAudio {using RotorDynamics::Clamp;float Finite(float x,float def){return std::isfinite(x)?x:def;}}
namespace OneBody {
 struct GearStatus{bool available=true,desiredDown=true;};
 std::map<UInt32,GearStatus> gears;
 bool ReadGearStatus(UInt32 id,GearStatus& out){out=gears[id];return true;}
 float GearMinimumGap(UInt32 id,bool* down){*down=gears[id].desiredDown;return 32;}
}
constexpr unsigned kVoiceCount=4;constexpr float kExteriorNear=500,kAudioResponseSeconds=.35f;
struct Voice{};struct Wash{};
'''
entry = function('\tstruct Entry') + ';\n'
constants = source[source.index('\tconstexpr UInt32 kRecordVersion'):source.index('\n\tstatic void StopSounds')]
fixture += entry + 'static std::map<UInt32,Entry> s_rotors;\n' + constants
fixture += r'''
constexpr int kState_Pending=1;
std::map<UInt32,int> rides;
int RideStateForVehicle(UInt32 id){return rides[id];}
namespace RotorWashActors {void Reset(){}}
void StopSounds(Entry&){}
void UpdateWash(TESObjectREFR*,NiNode*,Entry&,float,bool){}
struct NVSESerializationInterface {
 std::vector<UInt8> data;size_t pos=0;UInt32 version=0;
 bool OpenRecord(UInt32,UInt32 v){data.clear();pos=0;version=v;return true;}
 void WriteRecordData(const void* p,UInt32 n){auto b=(const UInt8*)p;data.insert(data.end(),b,b+n);}
 void WriteRecord32(UInt32 n){WriteRecordData(&n,4);}
 void WriteRecord8(UInt8 n){WriteRecordData(&n,1);}
 UInt32 ReadRecordData(void* p,UInt32 n){if(n>data.size()-pos)return 0;std::memcpy(p,data.data()+pos,n);pos+=n;return n;}
 bool ResolveRefID(UInt32 id,UInt32* resolved){*resolved=id;return id!=0;}
};
'''
fixture += function('\tstatic NiAVObject* Find') + '\n'
fixture += function('\tstruct NacelleObservation') + ';\n'
for signature in ('\tstatic bool PresentNacelles', '\tvoid RestoreParkedNacelles', '\tbool ConsumeNacelleSound', '\tvoid PrepareResume', '\tbool ResumeEngine'):
    fixture += function(signature) + '\n'
presentation = source[source.index('\tstatic bool Present(UInt32'):source.index('\t\tNiAVObject* props[2]')]
fixture += presentation + 'return !missingNacelles;}\n'
fixture += function('\tvoid Reset()') + '\n'
update = source[source.index('\tvoid Update(float dt)'):source.index('\t\tunsigned washBirds')]
fixture += update.replace('void Update(', 'void UpdateOwned(') + '}\n'
fixture += 'void UpdateUnowned(float dt){for(auto it=s_rotors.begin();it!=s_rotors.end();){Entry& e=it->second;\n'
fixture += function('\t\t\tif (!e.owned)') + '\n'
fixture += function('\t\t\tif (!e.owned && e.rotor.speed == 0') + '\nelse ++it;}}\n'
fixture += function('\tvoid Save(') + '\n' + function('\tvoid Load(') + '\n'
fixture += r'''
unsigned checks=0;
void Check(bool ok,const char* text){if(!ok){std::printf("FAIL %s\n",text);std::exit(1);}++checks;}
float Angle(const NiAVObject& wing){return std::atan2(wing.m_transformLocal.rotate.cr[2][1],wing.m_transformLocal.rotate.cr[1][1]);}
bool Near(float a,float b){return std::fabs(a-b)<.0001f;}
int main(){
 using namespace NacelleDynamics;
 NiNode root,left,right;
 root.nodes={{"LeftWing",&left},{"RightWing",&right}};
 RestoreParkedNacelles(42,&root);
 Check(Near(Angle(left),kParkedLeft)&&Near(Angle(right),kParkedRight),"an existing parked mesh receives absolute vanilla rotations");
 Check(left.updates==1&&right.updates==1,"both wing subtrees are published without controllers");
 RestoreParkedNacelles(42,&root);
 Check(left.updates==1&&right.updates==1,"unchanged parked audits do not republish subtrees");
 Input fly;fly.flight=true;fly.speed=10;
 Entry& entry=s_rotors[42];entry.nacelles=Target(fly);entry.rotor.flight=true;entry.rotor.speed=1;
 PresentNacelles(&root,entry.nacelles);RestoreParkedNacelles(42,&root);
 Check(Near(Angle(left),kCruiseLeft),"parked audit cannot overwrite an occupied or coasting rotor entry");
 NiNode newRoot,newLeft,newRight;
 newRoot.nodes={{"LeftWing",&newLeft},{"RightWing",&newRight}};
 PresentNacelles(&newRoot,entry.nacelles);
 Check(Near(Angle(newLeft),kCruiseLeft)&&left.updates==2,"rebuild resolves the new wing nodes without touching stale nodes");
 NiNode missing;missing.nodes={{"LeftWing",&newLeft}};
 Check(!PresentNacelles(&missing,State())&&Near(Angle(newLeft),kCruiseLeft),"missing opposite wing skips the entire pose");
 Check(!PresentNacelles(nullptr,State()),"unloaded 3d is harmless");
 NacelleObservation observation;
 PresentNacelles(&root,State(),&observation);
 Check(Near(observation.before[0],kCruiseLeft)&&Near(observation.before[1],kCruiseRight)
  &&Near(observation.after[0],kParkedLeft)&&Near(observation.after[1],kParkedRight),
  "diagnostics sample the actual native matrices before and after publication");
 Input hover;hover.flight=true;
 PresentNacelles(&root,Target(hover),&observation);
 Check(Near(observation.after[1],kHoverRight),"mirrored hover observation normalizes the pi boundary");
 PresentNacelles(&root,Target(hover),&observation);
 Check(Near(observation.before[1],kHoverRight)&&Near(observation.after[0],0),"unchanged wings still produce accurate diagnostics");
 entry.owned=true;entry.nacelleLog=0;entry.nacelleInput=fly;
 Present(42,&root,entry);
 Check(entry.nacelleLog==2&&Near(Angle(left),kCruiseLeft),"periodic diagnostics retain production pose publication");
 entry.nacelleLog=1;Present(42,&root,entry);
 Check(entry.nacelleLog==1,"repeated presentation cannot re-arm the diagnostic timer before it expires");
 forms[42].root=&newRoot;
 Reset();
 Check(s_rotors.empty()&&Near(Angle(newLeft),kParkedLeft)&&Near(Angle(newRight),kParkedRight),"same-cell reset removes the old flight pose before forgetting its owner");
 PrepareResume(42);Entry saved=s_rotors[42];
 Check(saved.rotor.flight&&Near(saved.nacelles.left,0),"legacy airborne resume seeds flat rotors without inheriting another bird");
 s_rotors[42].nacelles=Target(fly);s_rotors[42].rotor.angle=1.25f;
 s_playerSession.driveActive=s_playerSession.engineOn=true;s_playerSession.vehRefID=42;
 NVSESerializationInterface ser;Save(&ser);
 Check(ser.version==2&&ser.data.size()==4+26,"v2 cosave row retains the old rotor fields and appends two angles");
 Reset();Load(&ser,ser.version,ser.data.size());
 Check(s_rotors.size()==1&&Near(s_rotors[42].nacelles.left,kCruiseLeft)&&Near(s_rotors[42].nacelles.right,kCruiseRight)
  &&Near(s_rotors[42].rotor.angle,1.25f),"new cosave restores both nacelle angles and rotor phase");
 bool running=false;float starting=0;
 Check(ResumeEngine(42,running,starting)&&running,"resumed nacelles retain engine resume behavior");
 PrepareResume(42);
 Check(Near(s_rotors[42].nacelles.left,kCruiseLeft),"resume preparation preserves loaded transition angles");
 s_rotors[42].nacelleSound=true;
 Check(ConsumeNacelleSound(42)&&!ConsumeNacelleSound(42)&&!ConsumeNacelleSound(99),"servo request is consumed once for its own bird");
 auto v2=ser.data;ser.data.resize(4+18);ser.pos=0;
 Reset();Load(&ser,1,ser.data.size());
 Check(s_rotors.size()==1&&Near(s_rotors[42].nacelles.left,0),"v1 airborne cosaves remain loadable");
 ser.data[4+16]=0;ser.pos=0;Reset();Load(&ser,1,ser.data.size());
 Check(Parked(s_rotors[42].nacelles),"v1 grounded cosaves adopt the vanilla parked pose");
 ser.data=v2;ser.data.pop_back();ser.pos=0;Reset();Load(&ser,2,ser.data.size());
 Check(s_rotors.empty(),"truncated v2 rows do not overread or create half-restored state");
 ser.data=v2;float bad=std::numeric_limits<float>::quiet_NaN();std::memcpy(ser.data.data()+4+18,&bad,4);
 ser.pos=0;Load(&ser,2,ser.data.size());Check(s_rotors.empty(),"nonfinite saved nacelle angles are rejected");
 ser.data=v2;ser.pos=0;Load(&ser,3,ser.data.size());Check(s_rotors.empty(),"unknown future record versions leave state untouched");
 s_playerSession={};s_playerSession.vehRefID=42;s_playerSession.driveActive=s_playerSession.engineOn=true;
 s_rotors[42]={};s_playerSession.hoverClimbRequested=true;
 for(int i=0;i<120;++i)UpdateOwned(1.f/60);
 Check(s_rotors[42].nacelles.left<.03f,"held climb flattens rotors before takeoff readiness");
 s_rotors[42].rotor.flight=true;s_playerSession.hoverClimbRequested=false;s_playerSession.planarMotion.speed=12*70;
 s_playerSession.cfg.topSpeed=2800;
 s_playerSession.flight.snap.velocity.y=12;OneBody::gears[42].desiredDown=false;
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(Near(s_rotors[42].nacelles.left,kCruiseLeft),"logged 12 m/s flight reaches cruise despite the 40 m/s profile maximum");
 s_playerSession.planarMotion.speed=2*70;s_playerSession.flight.snap.velocity.y=2;
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(Near(s_rotors[42].nacelles.left,0),"game units are converted to m/s before the hover/cruise deadband");
 s_playerSession.planarMotion.speed=10*70;s_playerSession.flight.snap.velocity.y=10;OneBody::gears[42].desiredDown=true;
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(Near(s_rotors[42].nacelles.left,kCruiseLeft),"gear deployment cannot hold nacelles upright during forward flight");
 s_playerSession.flightAuthority=true;
 auto& snap=s_playerSession.flight.snap;snap.hasBody=true;snap.proxyRefID=42;snap.velocity={0,12,-3};
 s_playerSession.planarMotion.speed=0;
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(s_rotors[42].nacelleMeasured&&Near(s_rotors[42].nacelles.left,kCruiseLeft),
  "measured forward descent selects cruise with gear down even when simulation speed differs");
 s_playerSession.hoverClimbRequested=true;snap.velocity.z=8;
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(Near(s_rotors[42].nacelles.left,kCruiseLeft),"forward climb retains cruise tilt");
 snap.velocity={0,0,8};s_playerSession.planarMotion.speed=12*70;
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(Near(s_rotors[42].nacelles.left,0),"vertical ascent stays upright despite forward throttle demand");
 s_playerSession.hoverClimbRequested=false;snap.velocity={12,0,-3};
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(Near(s_rotors[42].nacelles.left,0),"sideways motion does not request forward tilt");
 snap.yaw=RotorDynamics::kTau/4;
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(Near(s_rotors[42].nacelles.left,kCruiseLeft),"measured forward speed follows the aircraft heading");
 snap.velocity.x=-12;
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(Near(s_rotors[42].nacelles.left,0),"measured reverse flight retains upright shafts");
 snap.proxyRefID=99;UpdateOwned(1.f/60);
 Check(!s_rotors[42].nacelleMeasured&&Near(s_rotors[42].nacelleInput.speed,12),
  "a snapshot from another hull cannot supply nacelle motion");
 snap.proxyRefID=42;snap.yaw=std::numeric_limits<float>::quiet_NaN();UpdateOwned(1.f/60);
 Check(!s_rotors[42].nacelleMeasured&&Near(s_rotors[42].nacelleInput.speed,12),
  "invalid snapshot falls back to finite session speed");
 snap.yaw=0;s_playerSession.planarMotion.speed=0;
 auto& f=s_playerSession.flight;f.supportEverSeen=true;f.supportGap=f.landingSite.gap=32;f.landingSite.status=LandingFootprint::kSafe;f.snap.velocity={};
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(Parked(s_rotors[42].nacelles)&&!s_rotors[42].rotor.flight,"confirmed touchdown selects parked angle while rotor spins down to idle");
 s_aiSessions[0].driveActive=true;s_aiSessions[0].vehRefID=99;s_aiSessions[0].engineOn=true;s_aiSessions[0].hoverClimbRequested=true;s_rotors[99]={};
 for(int i=0;i<360;++i)UpdateOwned(1.f/60);
 Check(Parked(s_rotors[42].nacelles)&&Near(s_rotors[99].nacelles.left,0),"player parked pose survives another bird taking off");
 Reset();PrepareResume(42);rides[42]=kState_Pending;saved=s_rotors[42];
 for(int i=0;i<600;++i)UpdateUnowned(1.f/60);
 Check(s_rotors.size()==1&&s_rotors[42].rotor.speed==saved.rotor.speed&&s_rotors[42].nacelles.left==saved.nacelles.left,
  "pending ride resume does not decay its saved pose while waiting for streaming");
 rides[42]=0;coasts[42].airborne=true;s_rotors[42].nacelles=Target(fly);
 for(int i=0;i<600;++i)UpdateUnowned(1.f/60);
 Check(s_rotors.size()==1&&s_rotors[42].rotor.speed==0&&Near(s_rotors[42].nacelles.left,0),
  "bailout retains flat nacelles during the unpiloted descent even after the blades stop");
 coasts[42].airborne=false;
 for(int i=0;i<600;++i)UpdateUnowned(1.f/60);
 Check(s_rotors.empty(),"unoccupied entry retires after the blades and parked nacelles both settle");
 coasts.clear();s_rotors[42].nacelles=Target(fly);
 UpdateUnowned(1.f/60);
 Check(s_rotors.size()==1,"already stopped blades do not retire a nacelle transition early");
 for(int i=0;i<600;++i)UpdateUnowned(1.f/60);
 Check(s_rotors.empty(),"a stopped unoccupied bird completes its parked transition");
 std::printf("NacelleRuntime: %u checks passed\n",checks);
}
'''
if 'engineDemand.' in source:
    fixture = fixture.replace('struct VehicleSessionState {',
        (ROOT / 'drivables/EngineDemand.h').read_text().replace('#pragma once', '').replace('#include "', '#include "drivables/')
        + '\nstruct VehicleSessionState {\n Drivables::EngineDemand::State engineDemand;', 1)
    fixture = fixture.replace('driveActive=false,engineOn=false,', 'driveActive=false,')
    fixture = fixture.replace('float engStartTimer=0,hoverVertCmd=0,', 'float hoverVertCmd=0,')
    fixture = fixture.replace('dmgHpFrac=1,rotorDamageTime=0;', 'rotorDamageTime=0;')
    fixture = fixture.replace('.engineOn', '.engineDemand.running')
with tempfile.TemporaryDirectory(prefix='nacelle-runtime-') as directory:
    path = Path(directory) / 'fixture.cpp'
    path.write_text(fixture)
    binary = Path(directory) / 'fixture'
    subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Wno-multichar','-I',str(ROOT),str(path),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
