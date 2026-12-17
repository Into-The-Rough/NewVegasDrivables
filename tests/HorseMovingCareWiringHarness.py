"""Replay mount admission into production care, including the former caller bug."""
import ast
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
BASELINE = 'facb093b86a39eba47b25b69e2ad97d74b9e168c'
shared = ROOT / 'tests/HorseMovingCareHarness.py'
tree = ast.parse(shared.read_text())
prefix = []
for node in tree.body:
    if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'production' for t in node.targets):
        break
    prefix.append(node)
scope = {'__file__': str(shared)}
exec(compile(ast.Module(body=prefix, type_ignores=[]), str(shared), 'exec'), scope)
fixture = scope['fixture']
support = next(ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign)
               and any(isinstance(t, ast.Name) and t.id == 'tests' for t in n.targets)).split('int main(){')[0]


def block(text, signature, semicolon=False):
    start = text.index(signature)
    brace = text.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end + int(semicolon)]


mount = (ROOT / 'drivables/HorseMount.cpp').read_text()
header = (ROOT / 'drivables/HorseMount.h').read_text()
previous = subprocess.run(['git', 'show', f'{BASELINE}:drivables/HorseMount.cpp'], cwd=ROOT,
                          text=True, capture_output=True, check=True).stdout
care = '\n'.join(line for line in (ROOT / 'drivables/HorseMovingCare.cpp').read_text().splitlines()
                 if not line.startswith('#include'))
fixture = fixture.replace('bool GetDead(){', 'bool thirdPerson=true;bool IsThirdPerson(){return thirdPerson;}bool GetDead(){')
fixture = fixture.replace('AnimData* GetAnimData(){return animation;}',
                          'AnimData* GetAnimData(){return animation;}bool IsWeaponOut(){return false;}bool GetWantsWeaponOut(){return false;}')
fixture = fixture.replace('struct IdleAnim {', 'struct IdleAnim {void* idleForm=nullptr;')
support = support.replace('struct Pair {', 'struct Pair;void MountTick(Pair&);\nstruct Pair {')
support = support.replace('void Update(){Care::Update(Frame());}', 'void Update(){MountTick(*this);}')

stubs = r'''
#include "drivables/HorseLife.h"
#include "drivables/HorseHardStop.h"
#include "drivables/HorseAnimTrace.h"
namespace HorseAnimTrace {Frame* Current(){return nullptr;}}
using UInt8=unsigned char;
using TESObjectREFR=Actor;
using PlayerCharacter=Actor;
static bool armed=false,tack=true,inertiaEligible=false,lifeEligible=false,reinsHeld=false;
static bool lifeActive=true;static float lifeFade=0;
static HorseMotionPolicy::Curve curve;
namespace Drivables {
 struct Config {float topSpeed=710,mountRunThreshold=105;bool mountContinuousCanter=true,mountRiderPhaseCarry=true,mountLife=true,mountRiderInertia=true;};
 struct Session {
  Config cfg;
  struct { HorseHardStop::State hardStop; } mountMotion;
  struct {bool initialized=true;float current=100;} livingMountStamina;
  struct {unsigned livingMountSolo=0;} mountSolo;
  struct {float speed=336;} planarMotion;
  struct {bool livingMountSwimming=false;} mountSwimming;
 } session;
 static Session& s_playerSession=session;
 static Session* s_cur=&session;
 static struct {bool horseHoofDust=false;float horseWetHoofSeconds=1,horseWaterStepGain=1;} s_cfgGlobal;
 constexpr float kHorseStaminaCapacity=100;
 bool DriveByArmed(PlayerCharacter*){return armed;}
 namespace HorseAppearance {bool TackVisible(TESObjectREFR*){return tack;}}
 namespace HorseHitLayer {bool Playing(unsigned){return false;}}
}
namespace HorseGunPose {bool HoldsLeftRein(){return false;}}
namespace HorseAction {bool Active(bool value){return value;}}
namespace HorseMotion {
 static Frame lastFrame{};
 Status ReadStatus(unsigned){return {};}
 bool OverlayReady(unsigned){return true;}
 bool CurveWeights(unsigned,float out[3]){for(unsigned i=0;i<3;++i)out[i]=published[0].weights[i];return publishedOwner==1;}
 void Update(unsigned,const Frame& frame){
  lastFrame=frame;
  publishedOwner=frame.enabled&&frame.eligible?1:0;
  auto weights=curve.Step(frame.yawRate,frame.turnCapacity,frame.turnDeadZone,frame.dt);
  for(auto& item:published){item.weights[0]=weights.straight;item.weights[1]=weights.left;item.weights[2]=weights.right;}
 }
}
namespace HorseLife {
 bool PoseActive(unsigned){return lifeActive||lifeFade>0;}
 void Update(unsigned,const Frame& frame){
  lifeEligible=frame.eligible;
  if(frame.enabled&&frame.eligible){lifeActive=true;lifeFade=0;}
  else if(lifeActive){lifeActive=false;lifeFade=.18f;}
 }
}
namespace HorseRiderTrace {void Eligibility(unsigned,bool,bool){}}
namespace HorseInertia {
 @MODE@
 @STRIDE@
 static Mode mode;
 static bool cantering;
 static Stride lastStride;
 //the historical caller used a single eligibility flag
 void Update(unsigned,Actor*,TESObjectREFR*,AnimData*,float,bool eligible){inertiaEligible=eligible;}
 void Update(unsigned,Actor*,TESObjectREFR*,AnimData*,float,Mode value,Stride stride){lastStride=stride;cantering=stride.gait>=HorseLife::Canter&&stride.gait<=HorseLife::CanterRight;mode=value;inertiaEligible=value!=Mode::Off;}
}
namespace Drivables::MountAbility {
 bool horseBody=true;
 bool HorseBody(const Config&){return horseBody;}
}
namespace HorseReins {
 struct Frame {Actor* horse;Actor* rider;AnimData* mount;AnimData* body;bool enabled,active,held;};
 void Update(unsigned,const Frame& frame){reinsHeld=frame.held;}
}
namespace HorseHoofContact {struct Settings{float wetSeconds,waterGain;};void Update(unsigned,Actor*,Actor*,bool,float,Settings={},bool=false){}}
namespace HorseMount {
struct Rider {
 void* current=nullptr;
 bool player=true,active=true,suspended=false,deathActive=false,hitActive=false,seenActive=true;
 bool carryPending=false,carryVerify=false,weaponTransition=false,action=false,poseEverActive=true,actionStopping=false;
 bool reinsInHand=false,reinsFittedVisible=false;
 unsigned reinMask=0;float reinDt=0,reinSag=0,brakePose=0;
 unsigned pendingAction=0;
 struct {bool active=false;} pat;
 float mountHold=0,dismountHold=0,swingHold=0;
 unsigned slot=0,currentClip=0,horseRefID=1,riderRefID=2;
};
float OwnedPhase(AnimData*,void*){return .375f;}
static bool ownsLoop=true;
bool IsSeatLoop(void*){return ownsLoop;}
static void* s_soloForms[64]={};
static void* s_forms[64]={};
AnimData* BodyAnimData(const Rider&,Actor* actor){return actor->baseProcess->GetAnimData();}
AnimData* HorseAnimData(TESObjectREFR* horse){return horse->baseProcess->GetAnimData();}
BSAnimGroupSequence* RiderSequence(const Rider&,AnimData* data){return data&&data->idleAnim?data->idleAnim->agSequence:nullptr;}
struct Continuation {
 Drivables::RideContinuation::Token rider,horse;
 bool Current(){return Drivables::RideContinuation::Current(rider)&&Drivables::RideContinuation::Current(horse);}
};
Continuation CapturePair(Actor* rider,TESObjectREFR* horse,AnimData* body,AnimData* mount){
 return {Drivables::RideContinuation::Capture(rider,body),Drivables::RideContinuation::Capture(horse,mount)};
}
'''

tests = r'''
static HorseMount::Rider mounted;
static HorseMount::Signals signals;
static float tickDelta=1.f/60;
void MountTick(Pair& pair){
 lifeFade=std::fmax(0.f,lifeFade-tickDelta);
 HorseMount::UpdateMotion(mounted,&pair.actors[1],&pair.actors[0],signals,tickDelta);
}
void Require(bool value,const char* reason){
 ++checks;
 if(!value){std::fprintf(stderr,"WIRING FAILURE: %s\n",reason);for(const auto& text:messages)std::fprintf(stderr,"%s\n",text.c_str());std::exit(2);}
}
void Setup(Pair& pair,float initialCurve=0){
 mounted={};mounted.currentClip=HorseMount::kCanter;
 signals={};signals.animationGroup=LivingMount::kDodgeForwardGroup;signals.animationFrequency=pair.rate;
 signals.grounded=signals.controllerValid=signals.locomotionRequested=true;signals.turnCapacity=1;
 armed=false;tack=true;lifeActive=true;lifeFade=0;inertiaEligible=lifeEligible=false;
 Drivables::session={};curve={};curve.value=initialCurve;publishedOwner=1;
 for(auto& item:published){item.weights[0]=1-std::fabs(initialCurve);item.weights[1]=initialCurve<0?-initialCurve:0;item.weights[2]=initialCurve>0?initialCurve:0;}
 messages.clear();
}
void Tick(Pair& pair,float fps){tickDelta=1/fps;pair.Step(tickDelta);}
void Suppressed(){Require(!lifeEligible&&!inertiaEligible,"pending/playing care suppresses Life and inertia");}
void Replay(float initialCurve,float fps,float rate){
 Pair pair(14,.22f);pair.rate=rate;pair.Sync();Setup(pair,initialCurve);tickDelta=1/fps;
 Require(Care::Request(1,2),"one H accepted");pair.Update();
 Require(Care::OwnsPose(1,2),"logged curve request survives first mount UpdateMotion");
 Require(Care::s_state.stage==Care::Stage::Pending,"curve remains queued before native admission");Suppressed();
 bool started=false,contact=false,returned=false;float wait=0;unsigned frames=0;
 while(Care::OwnsPose(1,2)&&frames++<1600){
  Tick(pair,fps);
  if(Care::OwnsPose(1,2))Suppressed();
  if(!started)wait+=1/fps;
  if(Care::s_state.stage==Care::Stage::Playing){
   started=true;Require(!HorseLife::PoseActive(0),"native Life fade finished before care starts");
   Require(std::fabs(curve.value)<=.001f,"care starts only after curve actually settles");
  }
  contact|=Care::ContactReached(1,2);
  returned|=Care::s_state.stage==Care::Stage::Fading&&Care::s_state.returned[0]&&Care::s_state.returned[1];
 }
 Require(started&&wait<4,"queued H starts automatically within admission deadline");
 Require(contact&&returned,"native contact and authored return observed before completion");
 Require(Care::TakeResult(1,2)==Care::Result::Completed,"one H completes without a second request");
 Require(Care::TakeResult(1,2)==Care::Result::None,"completion consumed once");
 Require(signals.locomotionRequested&&!armed,"forward request unchanged");
 Tick(pair,fps);Require(lifeEligible&&inertiaEligible,"ordinary layers resume after completion");
}
void Start(Pair& pair){
 Require(Care::Request(1,2),"safety setup request");pair.Update();
 for(unsigned i=0;i<300&&Care::s_state.stage==Care::Stage::Pending;++i)Tick(pair,60);
 Require(Care::s_state.stage==Care::Stage::Playing,"safety setup started");
}
int main(int argc,char**){
 for(float magnitude:{.109f,.041f})for(float sign:{-1.f,1.f})for(float fps:{30.f,60.f,144.f})for(float rate:{.5f,1.f,2.f}){
  Replay(magnitude*sign,fps,rate);
  if(argc>1)return 0;
 }
 for(bool playing:{false,true})for(unsigned fault=0;fault<12;++fault){
  Pair pair(14);Setup(pair);tickDelta=1.f/60;
  if(playing)Start(pair);else{Require(Care::Request(1,2),"pending safety request");pair.Update();}
  if(fault==0)armed=true;
  if(fault==1)signals.airborne=true;
  if(fault==2)mounted.dismountHold=.5f;
  if(fault==3)mounted.active=false;
  if(fault==4)mounted.suspended=true;
  if(fault==5)mounted.weaponTransition=true;
  if(fault==6)signals.controllerValid=false;
  if(fault==7)pair.actors[1].thirdPerson=false;
  if(fault==8)tack=false;
  if(fault==9)Drivables::s_cur->cfg.mountRiderPhaseCarry=false;
  if(fault==10)signals.soloBusy=true;
  if(fault==11)Care::Cancel(1,true);
  Tick(pair,60);
  Require(!Care::OwnsPose(1,2),"unsafe or explicit cancel still detaches pair");
  Require(Care::TakeResult(1,2)==Care::Result::Cancelled,"unsafe outcome remains cancellation");
 }
 {
  Pair pair(14);Setup(pair);Start(pair);
  signals.grounded=false;signals.airborne=true;signals.terrainSupported=true;
  pair.Update();
  Require(HorseMotion::lastFrame.eligible&&HorseMotion::lastFrame.moving,"verified terrain preserves bend");
  Tick(pair,60);
  Require(!Care::OwnsPose(1,2)&&!lifeEligible&&HorseInertia::mode==HorseInertia::Mode::Air,"terrain releases care and only allows existing momentum to coast");
  signals.terrainSupported=false;pair.Update();
  Require(!HorseMotion::lastFrame.moving,"unsupported air releases bend");
 }
 {
  Pair pair(14);Setup(pair);tickDelta=1.f/75;
  using Mode=HorseInertia::Mode;
  pair.Update();Require(HorseInertia::cantering,"canter drives rider flex");
  mounted.currentClip=HorseMount::kWalk;
  Drivables::session.planarMotion.speed=93;
  pair.Update();Require(HorseInertia::lastStride.phase==.375f&&HorseInertia::lastStride.speed==93,"walk uses owned seat phase");
  mounted.currentClip=HorseMount::kTrot;
  pair.Update();Require(HorseInertia::lastStride.phase==.375f,"trot uses owned seat phase");
  mounted.carryPending=true;
  pair.Update();Require(HorseInertia::lastStride.phase<0,"no shift before phase handoff");
  mounted.carryPending=false;
  Drivables::session.planarMotion.speed=336;
  mounted.currentClip=HorseMount::kSprint;pair.Update();
  Require(!HorseInertia::cantering,"sprint already has spine articulation");
  mounted.currentClip=HorseMount::kCanter;
  Drivables::MountAbility::horseBody=false;pair.Update();
  Require(!HorseInertia::cantering,"other mounts keep their own motion");
  Drivables::MountAbility::horseBody=true;
  mounted.carryPending=true;pair.Update();
  Require(!lifeEligible&&HorseInertia::mode==Mode::Blend,"keep inertia isolated from pending phase carry");
  mounted.carryPending=false;mounted.carryVerify=true;pair.Update();
  Require(!lifeEligible&&HorseInertia::mode==Mode::Blend,"preserve motion through phase verification");
  signals.soloBusy=true;
  Drivables::session.mountSolo.livingMountSolo=HorseMount::kSoloWalkEndRight;
  pair.Update();Require(HorseInertia::mode==Mode::Blend,"walk stop keeps the pending seat blend");
  signals.animationGroup=LivingMount::kIdleGroup;mounted.currentClip=HorseMount::kIdle;
  mounted.carryVerify=false;pair.Update();
  Require(!lifeEligible&&HorseInertia::mode==Mode::Blend,"last hoof plant lets braking pitch settle into idle");
  signals.rear=true;pair.Update();Require(!inertiaEligible,"rear suppresses the walk handoff");
  signals.rear=false;mounted.carryVerify=true;mounted.currentClip=HorseMount::kCanter;
  signals.animationGroup=LivingMount::kDodgeForwardGroup;
  Drivables::session.mountSolo.livingMountSolo=HorseMount::kSoloWalkLeft135;
  pair.Update();Require(!inertiaEligible,"solo turn owns the pose");
  signals.soloBusy=false;
  HorseMount::ownsLoop=false;pair.Update();
  Require(!inertiaEligible,"foreign idle refuses momentum");
  HorseMount::ownsLoop=true;Drivables::MountAbility::horseBody=false;pair.Update();
  Require(!inertiaEligible,"other mounts keep existing readiness rules");
  Drivables::MountAbility::horseBody=true;signals.grounded=false;signals.airborne=true;signals.jumpTakeoff=true;pair.Update();
  Require(!inertiaEligible,"authored takeoff owns the rider");
  signals.jumpTakeoff=false;pair.Update();
  Require(!lifeEligible&&HorseInertia::mode==Mode::Air,"unsupported air coasts without starting life overlays");
  armed=true;pair.Update();Require(!inertiaEligible,"armed rider yields during air");
 }
 for(unsigned warmup=0;warmup<4;++warmup){
  Pair pair(14);Setup(pair);tickDelta=1.f/60;IdleAnim horseIdle;
  if(warmup==0)mounted.seenActive=false;
  if(warmup==1)mounted.carryPending=true;
  if(warmup==2)mounted.carryVerify=true;
  if(warmup==3)pair.data[0].idleAnim=&horseIdle;
  Require(Care::Request(1,2),"warmup H accepted");pair.Update();
  Require(!HorseMotion::lastFrame.eligible&&HorseMotion::lastFrame.moving==(warmup<3),"retain moving bend through rider carry but release for horse actions");
  for(unsigned i=0;i<45;++i){Tick(pair,60);Require(Care::s_state.stage==Care::Stage::Pending,"riding warmup retains one pending H");Suppressed();}
  mounted.seenActive=true;mounted.carryPending=mounted.carryVerify=false;pair.data[0].idleAnim=nullptr;
  for(unsigned i=0;i<500&&Care::OwnsPose(1,2);++i)Tick(pair,60);
  Require(Care::TakeResult(1,2)==Care::Result::Completed,"warmup automatically proceeds to complete");
 }
 {
  Pair pair(5);Setup(pair);mounted.currentClip=HorseMount::kTrot;mounted.carryPending=true;tickDelta=1.f/60;
  Require(Care::Request(1,2),"accelerating Trot request accepted");pair.Update();
  for(unsigned i=0;i<20;++i)Tick(pair,60);
  pair.gait=14;pair.duration=2.f/3;for(auto& base:pair.bases)base.endKeyTime=pair.duration;
  mounted.currentClip=HorseMount::kCanter;
  for(unsigned i=0;i<20;++i){Tick(pair,60);Require(Care::OwnsPose(1,2),"pending H survives normal Trot to Canter transition");}
  mounted.carryPending=false;
  for(unsigned i=0;i<500&&Care::OwnsPose(1,2);++i)Tick(pair,60);
  Require(Care::TakeResult(1,2)==Care::Result::Completed,"acceleration finishes without a second H");
 }
 {
  Pair pair(14,.6f);Setup(pair,.109f);tickDelta=1.f/60;
  Require(Care::Request(1,2),"zero-crossing request accepted");pair.Update();
  for(unsigned i=0;i<4;++i)Tick(pair,60);
  lifeActive=false;lifeFade=0;curve={};pair.phase=pair.duration-.02f;
  Tick(pair,60);Require(Care::s_state.stage==Care::Stage::Pending,"first quiet curve frame remains pending");
  Tick(pair,60);Require(Care::s_state.stage==Care::Stage::Pending,"a brief quiet crossing at stride wrap cannot satisfy continuous readiness");
  curve.value=-.110f;Tick(pair,60);Require(Care::s_state.stage==Care::Stage::Pending,"opposite residual curve remains queued");
  for(unsigned i=0;i<500&&Care::OwnsPose(1,2);++i)Tick(pair,60);
  Require(Care::TakeResult(1,2)==Care::Result::Completed,"zero-crossing recovers when continuously settled");
 }
 for(unsigned lost=0;lost<4;++lost){
  Pair pair(14);Setup(pair);tickDelta=1.f/60;Start(pair);IdleAnim horseIdle;
  if(lost==0)mounted.seenActive=false;
  if(lost==1)mounted.carryPending=true;
  if(lost==2)mounted.carryVerify=true;
  if(lost==3)pair.data[0].idleAnim=&horseIdle;
  Tick(pair,60);Require(!Care::OwnsPose(1,2),"readiness lost after start cancels paired pose");
  Require(Care::TakeResult(1,2)==Care::Result::Cancelled,"active readiness loss reports cancellation");
 }
 {
  Pair pair(14);Setup(pair);tickDelta=1.f/60;signals.yawRate=.2f;
  Require(Care::Request(1,2),"persistent curve request accepted");pair.Update();
  for(unsigned i=0;i<270&&Care::OwnsPose(1,2);++i)Tick(pair,60);
  Require(Care::TakeResult(1,2)==Care::Result::Unavailable,"persistent curve expires instead of playing unsafe pose");
 }
 {
  Pair pair(14);Setup(pair);tickDelta=1.f/60;Start(pair);signals.yawRate=1;
  Tick(pair,60);Require(!Care::OwnsPose(1,2),"new curve during playback still hard cancels");
  Require(Care::TakeResult(1,2)==Care::Result::Cancelled,"active curve cancellation result");
 }
 {
  Pair pair(14);Setup(pair);tickDelta=1.f/60;Start(pair);lifeActive=true;
  Tick(pair,60);Require(!Care::OwnsPose(1,2),"new Life layer during playback still cancels");
  Require(Care::TakeResult(1,2)==Care::Result::Cancelled,"active layer intrusion cancellation result");
 }
 {
  Pair pair(14);Setup(pair);tickDelta=0;
  for(unsigned mask=0;mask<(1u<<15);++mask)for(unsigned clip=0;clip<HorseMount::kClipCount;++clip){
   mounted.seenActive=mask&1;mounted.carryPending=mask&2;mounted.carryVerify=mask&4;
   mounted.deathActive=mask&8;mounted.hitActive=mask&16;mounted.pat.active=mask&32;
   mounted.weaponTransition=mask&64;mounted.action=mask&128;armed=mask&256;signals.soloBusy=mask&512;
   mounted.mountHold=mask&1024?1:0;mounted.dismountHold=mask&2048?1:0;mounted.swingHold=mask&4096?1:0;
   signals.grounded=mask&8192;signals.airborne=mask&16384;mounted.currentClip=clip;
   MountTick(pair);
   Require(HorseMount::FactoredHeld(mounted,signals)==HorseMount::LegacyHeld(mounted,signals),"factored held predicate preserves every readiness/safety/clip combination");
   Require(reinsHeld==(@REINS@),"reins stay in hand whenever both hands are free of a weapon, a pat, a climb or a swing");
  }
 }
 Require(liveClones==0,"pair leases drained");
 std::printf("PASS: %u production mount/care wiring checks; logged curves settle after one H, native return completes, safety gates preserved\n",checks);
}
'''


def translation_unit(caller):
    old_function = block(previous, 'static void UpdateMotion(')
    begin = old_function.index('bool held = ') + len('bool held = ')
    predicate = old_function[begin:old_function.index(';', begin)]
    legacy = 'bool LegacyHeld(const Rider& r,const Signals& signals){return ' + predicate + ';}'
    function = block(caller, 'static void UpdateMotion(')
    if 'bool handsFree = ' in function:
        begin = function.index('bool handsFree = ')
        end = function.index(';', function.index('bool held = ', begin)) + 1
        legacy += 'bool FactoredHeld(const Rider& r,const Signals& signals){' + function[begin:end] + 'return held;}'
        #the mount keeps the reins through gaits, turns, jumps, rears and flinches, the hold predicate no longer decides them
        reins = ('!mounted.deathActive&&!mounted.pat.active&&!mounted.weaponTransition&&!armed&&mounted.mountHold<=0'
                 '&&mounted.dismountHold<=0&&mounted.swingHold<=0&&mounted.poseEverActive'
                 '&&(clip<=HorseMount::kJumpForward||(clip>=HorseMount::kGallop&&clip<=HorseMount::kGallopRight))')
    else:
        legacy += 'bool FactoredHeld(const Rider& r,const Signals& signals){return LegacyHeld(r,signals);}'
        reins = 'HorseMount::LegacyHeld(mounted,signals)'
    declarations = (block(mount, 'enum Clip : UInt8', True)
                    + block(header, 'struct Signals', True)
                    + block(header, 'enum SoloClip : unsigned', True)
                    + block(mount, 'static unsigned LifeGait(') + block(mount, 'static UInt8 ClipForGroup(') + legacy)
    return (fixture + care + support + stubs.replace('@MODE@', block((ROOT/'drivables/HorseInertia.h').read_text(),'enum class Mode',True)).replace('@STRIDE@',block((ROOT/'drivables/HorseInertia.h').read_text(),'struct Stride',True)) + declarations
            + block(caller, 'static void UpdateMotion(') + '\n}\n' + tests.replace('@REINS@', reins))


with TemporaryDirectory(prefix='horse-care-wiring-') as directory:
    folder = Path(directory)
    source, executable = folder/'wiring.cpp', folder/'wiring'
    source.write_text(translation_unit(mount))
    #the developer trace inside the mount update is not part of the wiring under test
    flags = ['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
             '-fno-omit-frame-pointer', '-DDRIVABLES_BUILD_MODE=1', '-I', str(ROOT)]
    subprocess.run(flags + [str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
    assert 'bool careStraight' in block(previous, 'static void UpdateMotion(')
    source.write_text(translation_unit(previous))
    subprocess.run(flags + [str(source), '-o', str(executable)], check=True)
    result = subprocess.run([str(executable), 'logged-first-frame'], capture_output=True, text=True)
    expected = 'WIRING FAILURE: logged curve request survives first mount UpdateMotion'
    if result.returncode != 2 or expected not in result.stderr:
        raise AssertionError('pre-fix caller did not fail at the logged admission boundary:\n' + result.stderr)
    print(f'PASS: fixed pre-fix baseline {BASELINE[:8]} rejected at the exact first-frame boundary')
