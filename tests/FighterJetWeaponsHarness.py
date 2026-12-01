"""Exercise production fixed-wing firing across native spawn callbacks and ride changes."""
import ast,re,subprocess,tempfile,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from core_inventory import inventory

def function(source,name):
    f=next(f for f in inventory(source)['functions'] if f['short']==name)
    return '\n'.join(source.splitlines()[f['start']-1:f['end']])+'\n'

old=ast.parse((ROOT/'tests/FighterJetWeaponsFixture.py').read_text())
fixture=next(ast.literal_eval(n.value) for n in old.body if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id=='fixture' for t in n.targets))
fixture=fixture.replace('NiVector3()=default;', 'NiVector3 PS()const{return *this;}NiVector3()=default;')
fixture=fixture.replace('struct NiMatrix33{', '''struct NiMatrix33{NiVector3 MultiplyVector(NiVector3 v)const{return {cr[0][0]*v.x+cr[0][1]*v.y+cr[0][2]*v.z,cr[1][0]*v.x+cr[1][1]*v.y+cr[1][2]*v.z,cr[2][0]*v.x+cr[2][1]*v.y+cr[2][2]*v.z};}NiVector3 MultiplyVectorInv(NiVector3 v)const{return {cr[0][0]*v.x+cr[1][0]*v.y+cr[2][0]*v.z,cr[0][1]*v.x+cr[1][1]*v.y+cr[2][1]*v.z,cr[0][2]*v.x+cr[1][2]*v.y+cr[2][2]*v.z};}''')
fixture=re.sub(r'void Log\(const char\* format,\.\.\.\)\{.*?\}', 'void Log(const char*,...){}',fixture)
fixture=fixture.replace('struct NiAVObject{','struct NiFixedString{const char* text;static NiFixedString Intern(const char* s){return {s};}};\nstruct NiAVObject{NiAVObject* GetObjectByName(NiFixedString*);')
fixture=fixture.replace('struct Config{','''struct Config{bool fixedWing=false,tractorBeam=false,thermalSight=false;
unsigned handlingPreset=DrivingDynamics::kHandlingSim;float gunInterval=.02f;char sndGunLoop[96]="cannon.wav",sndGunShot[96]="none";''')
fixture=fixture.replace('Config s_cfg;','Config s_cfg;Config* ProfileForVehicle(TESObjectREFR*){return &s_cfg;}\nUInt32 SharedVehicleForm(UInt32 low){return low;}')
fixture=fixture.replace('namespace ShipWeapons{Shot Fire', 'NiVector3 lastShot;bool expectForward=true;\nnamespace ShipWeapons{Shot Fire')
fixture=fixture.replace('++shots;if(onGun)', '''assert(!missile);if(s_cfg.fixedWing){assert(options.overrideOrigin);
assert(options.origin.x==node.m_transformWorld.translate.x);if(expectForward)assert(aim[0]==0&&std::fabs(aim[1]-.8f)<.0001f&&std::fabs(aim[2]-.6f)<.0001f);}lastShot={aim[0],aim[1],aim[2]};++shots;if(onGun)''')
fixture=fixture.replace('namespace SceneQueries {bool ProbeRay', '''unsigned aimRays=0,incompleteRay=0;bool cameraOkay=true;
bool CameraAimRay(NiVector3& origin,NiVector3& direction){origin=camera.m_transformWorld.translate;direction={camera.m_transformWorld.rotate.cr[0][0],camera.m_transformWorld.rotate.cr[1][0],camera.m_transformWorld.rotate.cr[2][0]};return cameraOkay;}
namespace SceneQueries {bool ProbeRay''')
fixture=fixture.replace('assert(context.driveBody==driveBody', '''if(request.ignoreA){assert(request.ignoreA==77&&request.ignoreB==88);assert(output.complete);++aimRays;*output.complete=aimRays!=incompleteRay;float dz=request.to.z-request.from.z;*output.fraction=dz<0?(-500-request.from.z)/dz:1;bool hit=*output.fraction>=0&&*output.fraction<1;if(!hit)*output.fraction=1;return hit;}assert(context.driveBody==driveBody''')
fixture+='''
#include "drivables/PlaneHUDPolicy.h"
namespace Drivables::PlaneGearCollision {UInt32 ProxyID(UInt32 hull){assert(hull==77);return 88;}}
namespace Drivables::Plane {bool AimHeld(){return keys[17];}PlaneHUD::Telemetry ReadHUD(UInt32){return {};}}
namespace Drivables::NuclearRack {unsigned Capacity(const Config&){return 0;}unsigned Count(UInt32,const Config&){return 0;}bool Parked(const PlaneHUD::Telemetry&){return false;}bool Reload(TESObjectREFR*&,PlayerCharacter*&,const Config&){return true;}bool Take(UInt32,const Config&){return false;}void Refund(UInt32,const Config&){} }

NiAVObject* NiAVObject::GetObjectByName(NiFixedString* key){assert(this==&root);assert(!std::strcmp(key->text,"ProjectileNode"));return haveNode?&node:nullptr;}
namespace Drivables::RideControls {bool Held(Action a){return DefaultLayout(Ride::Plane,Mode::Riding).present[(unsigned)a] && (a==Action::Fire?mouse:a==Action::Reload?keys[19]:keys[16]);}}
'''
core=(ROOT/'Drivables.cpp').read_text();begin=core.index('namespace MissileRideAccess');end=core.index('\n\tstatic',begin)
access=core[begin:end]
common='namespace Drivables { namespace MissileRideAccess {\n'+function(access,'Capture')+function(access,'Resolve')+'}\n'+function(core,'FireAimedVehicleWeapon')+'}\n'
owner=(ROOT/'drivables/DrivingWeapons.cpp').read_text();owner='\n'.join(l for l in owner.splitlines() if not l.startswith('#include'))
owner=owner.replace('0x11DEB7C','(std::uintptr_t)&::activeSceneGraph')
code='#include "dynamics/PlaneAim.h"\n#include <strings.h>\n#define _stricmp strcasecmp\n#include "drivables/WeaponCadence.h"\n#include "drivables/RideControlsPolicy.h"\n'+fixture+common+owner+r'''
using namespace Drivables;
TESObjectREFR hull,replacement;TESObjectWEAP gun;
bool Tick(float dt){TESObjectREFR* v=&hull;PlayerCharacter* p=currentPC;DrivingWeapons::Input input{dt,77,s_heading,s_mountPhase,s_aiDriving,-1};return DrivingWeapons::Update(v,p,s_cfg,input,s_cur->gunLoop,s_cur->recoil);}
void Reset(){expectForward=true;keys[17]=false;aimRays=incompleteRay=0;cameraOkay=true;s_cur=&s_playerSession;s_playerSession={};otherBank={};s_cfg={};s_cfg.fixedWing=true;s_cfg.rotor=false;s_cfg.missileLow=0;s_cfg.weaponTier=0;currentPC=&firstPC;++s_cycleAPGeneration;s_mountPhase=0;s_aiDriving=false;hull.refID=replacement.refID=77;gun.refID=1;forms={{77,&hull},{1,&gun}};shots=0;mouse=true;console=armed=false;ConfigMenu::open=false;RaceWeapons::blocked=false;MissileCamera::active=false;haveRoot=haveNode=true;onGun=nullptr;node.m_transformWorld.rotate.cr[0][0]=0;node.m_transformWorld.rotate.cr[1][0]=.8f;node.m_transformWorld.rotate.cr[2][0]=.6f;node.m_transformWorld.translate={10,20,30};DrivingWeapons::BeginPlayer();}
int main(){
 for(int hz:{30,60,144}){Reset();for(int i=0;i<hz*2;++i)assert(Tick(1.0f/hz));assert(shots>=100&&shots<=101);}
 for(int mutation=0;mutation<6;++mutation){Reset();onGun=[&](){switch(mutation){case 0:s_playerSession.driveActive=false;break;case 1:++s_cycleAPGeneration;break;case 2:s_cur=&otherBank;break;case 3:forms[77]=&replacement;break;case 4:forms.erase(77);break;case 5:currentPC=nullptr;break;}};assert(!Tick(.1f)&&shots==1);}
 Reset();onGun=[](){assert(Tick(.1f));};assert(Tick(.1f)&&shots==5);
 Reset();onGun=[](){s_mountPhase=2;};assert(Tick(.1f)&&shots==1);
 Reset();onGun=[](){DrivingWeapons::s_gunStowed=true;};assert(Tick(.1f)&&shots==1);
 Reset();haveNode=false;assert(Tick(.1f)&&shots==0);
 Reset();node.m_transformWorld.translate.x=std::numeric_limits<float>::quiet_NaN();assert(Tick(.1f)&&shots==0);
 Reset();console=true;assert(Tick(.1f)&&shots==0);
 Reset();mouse=false;assert(Tick(30)&&shots==0);mouse=true;assert(Tick(.001f)&&shots==1);
 Reset();mouse=false;keys[19]=true;assert(Tick(.41f)&&DrivingWeapons::Stowed()&&shots==0);
 keys[19]=false;mouse=true;assert(Tick(.02f)&&shots==0);
 keys[19]=true;assert(Tick(.41f)&&!DrivingWeapons::Stowed()&&shots==5);keys[19]=false;
 for(auto mode:{DrivingDynamics::kHandlingSim,DrivingDynamics::kHandlingBalanced,DrivingDynamics::kHandlingArcade}){
  Reset();s_cfg.handlingPreset=mode;keys[17]=true;expectForward=mode==DrivingDynamics::kHandlingSim;
  node.m_transformWorld.rotate={};node.m_transformWorld.rotate.cr[0][0]=0;node.m_transformWorld.rotate.cr[0][1]=-1;node.m_transformWorld.rotate.cr[1][0]=.8f;node.m_transformWorld.rotate.cr[1][1]=0;node.m_transformWorld.rotate.cr[1][2]=-.6f;node.m_transformWorld.rotate.cr[2][0]=.6f;node.m_transformWorld.rotate.cr[2][2]=.8f;
  camera.m_transformWorld.translate={10,20,100};camera.m_transformWorld.rotate.cr[0][0]=0;camera.m_transformWorld.rotate.cr[1][0]=.8f;camera.m_transformWorld.rotate.cr[2][0]=-.6f;
  assert(Tick(.01f)&&shots==1);
  if(!expectForward){assert(aimRays==2);float radians=mode==DrivingDynamics::kHandlingArcade?80*PlaneDynamics::kPi/180:35*PlaneDynamics::kPi/180;float z=mode==DrivingDynamics::kHandlingArcade?-530/std::sqrt(800.0f*800+530.0f*530):.6f*std::cos(radians)-.8f*std::sin(radians);assert(std::fabs(lastShot.z-z)<.00001f);auto p=*DrivingWeapons::AimPoint();float length=std::sqrt((p.x-10)*(p.x-10)+(p.y-20)*(p.y-20)+(p.z-30)*(p.z-30));assert(std::fabs((p.z-30)/length-lastShot.z)<.00001f);if(mode==DrivingDynamics::kHandlingArcade)assert(std::fabs(p.z+500)<.001f);}
  keys[17]=false;expectForward=true;assert(Tick(.01f)&&shots==2);
 }
 for(unsigned incomplete:{1u,2u}){Reset();s_cfg.handlingPreset=DrivingDynamics::kHandlingArcade;keys[17]=true;expectForward=false;incompleteRay=incomplete;assert(Tick(.02f)&&shots==0&&!DrivingWeapons::AimPoint());}
 Reset();s_cfg.handlingPreset=DrivingDynamics::kHandlingArcade;keys[17]=true;cameraOkay=false;assert(Tick(.02f)&&shots==0);
 puts("PASS production cannon: native matrix direction and muzzle, 30/60/144 Hz cadence, bounded hitch, invalid node, console, reentry, dismount/world reset/replaced ride and between-round state changes");
}
'''
with tempfile.TemporaryDirectory(prefix='jet-weapons-') as folder:
    path=Path(folder)/'test.cpp';exe=Path(folder)/'test';path.write_text(code)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I'+str(ROOT),str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
