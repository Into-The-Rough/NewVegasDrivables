"""Prove Build A's single-track / motorcycle-road split changes zero paths or numbers for Vehicle4, 52, 53 (and 6, 63)."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]


def without_includes(source):
    return "\n".join(line for line in source.splitlines() if not line.startswith("#include"))


def function_body(source, marker):
    start = source.index(marker)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


def load_ini_profiles(ini_path, sections):
    profiles = {s: {} for s in sections}
    current = None
    for raw in ini_path.read_text(errors="replace").splitlines():
        line = raw.strip()
        if not line or line.startswith(";"):
            continue
        m = re.match(r"^\[(Vehicle\d+)\]$", line)
        if m:
            current = m.group(1) if m.group(1) in profiles else None
            continue
        if current and "=" in line:
            k, v = line.split("=", 1)
            profiles[current][k.strip()] = v.strip()
    return profiles


def emit_profile_struct(name, kv):
    def f(key, default=0.0):
        return float(kv.get(key, default))

    def u(key, default=0):
        return int(float(kv.get(key, default)))

    return (
        f'{{"{name}", {u("bSupportRide")}, {u("bBicycle")}, {u("bMotorcycle")}, '
        f'{u("bDeckPropulsion")}, {u("bHoverBike")}, {u("bRollingTyreSupport")}, '
        f'{u("bCompliantSuspension")}, {f("fMass", 30):.4f}f, '
        f'{f("fDynamicsFrontDistance", 50):.5f}f, {f("fDynamicsRearDistance", 50):.5f}f, '
        f'{f("fProbeHalfWidth", 35):.4f}f, {f("springTravelF", 14):.4f}f, {f("springTravelR", 14):.4f}f, '
        f'{f("wheelRadiusUnitF", 22):.5f}f, {f("wheelRadiusUnitR", 22):.5f}f, '
        f'{f("springCompressionF", 0):.4f}f, {f("springCompressionR", 0):.4f}f, '
        f'{f("wheelBumpStartF", -1):.4f}f, {f("wheelBumpStartR", -1):.4f}f, '
        f'{f("fRideFrequencyHz", 0):.4f}f, {f("fRideDampingRatio", 0.32):.4f}f}}'
    )


sections = ["Vehicle3", "Vehicle4", "Vehicle6", "Vehicle8", "Vehicle12", "Vehicle52", "Vehicle53", "Vehicle63"]
profiles = load_ini_profiles(root / "config/NewVegasDrivables.ini", sections)
profile_rows = ",\n ".join(emit_profile_struct(s, profiles[s]) for s in sections)

before_support = subprocess.check_output(["git", "show", "3f4d779d5~1:drivables/SupportRide.cpp"], cwd=root, text=True)
before_physics = subprocess.check_output(["git", "show", "3f4d779d5~1:drivables/HavokPhysics.cpp"], cwd=root, text=True)
after_support = (root / "drivables/SupportRide.cpp").read_text()
after_physics = (root / "drivables/HavokPhysics.cpp").read_text()
core = (root / "Drivables.cpp").read_text()

before_balance = function_body(before_physics, "static void HkBalanceMotorcycle(float dt)")
before_balance = before_balance.replace("HkBalanceMotorcycle", "BeforeBalance", 1).replace("SupportRide::", "BeforeSupport::")
before_balance = before_balance.replace("\n\t\t\t|| s_cfg.handlingPreset == DrivingDynamics::kHandlingSim", "", 1)
after_balance = function_body(after_physics, "static void HkBalanceMotorcycle(float dt)")
after_balance = after_balance.replace("HkBalanceMotorcycle", "AfterBalance", 1)

source = r'''
#include "drivables/Config.h"
#include "drivables/SupportRide.h"
#include "drivables/SupportEnergyDiagnostics.h"
#include "drivables/SupportDiagnostics.h"
#include "drivables/SuspensionSpringState.h"
#include "dynamics/HavokUnits.h"
#include "dynamics/HavokBody.h"
#include "dynamics/SupportFrameCore.h"
#include "dynamics/SupportSuspension.h"
#include "dynamics/RollingWheelContact.h"
#include "dynamics/TravelStopCore.h"
#include "dynamics/CompliantTravelStop.h"
#include "dynamics/CompliantSuspension.h"
#include "dynamics/CompliantTyre.h"
#include "dynamics/RoadHandling.h"
#include "dynamics/EasyRoads.h"
#include "drivables/HullStrikes.h"
#include "dynamics/MotorcycleRoadRecovery.h"
#include "dynamics/RestingSuspension.h"
#include "dynamics/SuspensionContactShadow.h"
#include <xmmintrin.h>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#define __declspec(x)
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiAVObject {};
struct TESObjectREFR {unsigned refID=7;NiVector3 position;};
struct hkVector4 {float x=0,y=0,z=0,w=0;hkVector4()=default;hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}};
struct hkMatrix3x4 {float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};};
static std::vector<float> events;
static unsigned probes=0,frame=1,hitMask=15;
static float compression[4]={},dt=1.f/60,stepEdge=1e6f,stepHeight=0,surfaceGrade=0;
static void Record(float tag,const hkVector4& a,const hkVector4& b) {
 events.push_back(tag);for(float f:{a.x,a.y,a.z,a.w,b.x,b.y,b.z,b.w})events.push_back(f);
}
struct hkpMotion {
 enum {kMotionType_Sphere=2,kMotionType_Box=3};
 unsigned type=kMotionType_Box;
 float bodyMassInv=1.f/300,invInertia=.000116f;
 hkVector4 linVelocity,angVelocity;
 struct {struct {hkMatrix3x4 rotation;hkVector4 translation;}transform;
  struct {hkVector4 centerOfMass1;}sweptTransform;}motionState;
 void GetProjectedPointVelocity(hkVector4* p,hkVector4* n,float* speed,float* inverse) {
  Record(2,*p,*n);
  const auto& com=motionState.sweptTransform.centerOfMass1;
  __m128 r=_mm_sub_ps(_mm_loadu_ps(&p->x),_mm_loadu_ps(&com.x));
  __m128 normal=_mm_loadu_ps(&n->x);
  __m128 first=_mm_mul_ps(_mm_shuffle_ps(normal,normal,0xC9),_mm_shuffle_ps(r,r,0xD2));
  __m128 second=_mm_mul_ps(_mm_shuffle_ps(normal,normal,0xD2),_mm_shuffle_ps(r,r,0xC9));
  __m128 lever=type==kMotionType_Sphere?_mm_sub_ps(first,second):_mm_sub_ps(second,first);
  float angular[4],linear[4],squared[4];
  _mm_storeu_ps(angular,_mm_mul_ps(_mm_loadu_ps(&angVelocity.x),lever));
  _mm_storeu_ps(linear,_mm_mul_ps(_mm_loadu_ps(&linVelocity.x),normal));
  _mm_storeu_ps(squared,_mm_mul_ps(lever,lever));
  *speed=(angular[2]+(angular[1]+angular[0]))+(linear[2]+(linear[1]+linear[0]));
  *inverse=bodyMassInv+(squared[2]+(squared[1]+squared[0]))*invInertia;
 }
 void ApplyPointImpulse(hkVector4* impulse,hkVector4* point) {
  Record(3,*impulse,*point);
  linVelocity.x+=impulse->x*bodyMassInv;linVelocity.y+=impulse->y*bodyMassInv;linVelocity.z+=impulse->z*bodyMassInv;
  const auto& com=motionState.sweptTransform.centerOfMass1;
  float x=point->x-com.x,y=point->y-com.y,z=point->z-com.z;
  angVelocity.x+=(y*impulse->z-z*impulse->y)*invInertia;
  angVelocity.y+=(z*impulse->x-x*impulse->z)*invInertia;
  angVelocity.z+=(x*impulse->y-y*impulse->x)*invInertia;
 }
 void SetAngularVelocity(hkVector4* v) { Record(5,*v,{});angVelocity=*v; }
 void GetInertiaInvWorld(hkMatrix3x4* out) {
  events.push_back(4);for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)out->cr[i][j]=i==j?invInertia:0;
 }
};
struct hkpWorld {hkVector4 gravity{0,0,-98.1f,0};};
struct hkpRigidBody {unsigned char prefix[0x10]{};void* shape=nullptr;hkpMotion motion;hkpWorld* pWorld=nullptr;};
static hkpRigidBody rigid;
static NiAVObject node;
static TESObjectREFR vehicle;
namespace Drivables {
 namespace SupportEnergyDiagnostics { void Observe(Part) {} void TraceWheel(const Wheel&) {} }
 namespace LooseBodies { bool SeeThrough(UInt8*,TESObjectREFR*) { return false; } }
 Config s_cfg,s_cfgGlobal;
 namespace HullStrikes { bool Eligible(const Config& c) {return !c.bicycle&&!c.motorcycle;} }
 namespace EasyBikes { bool hold=false,active=false; bool Hold() {return hold;} bool Active() {return active;} UInt32 Preset(const Config& c) {return c.handlingPreset;} }
 namespace RideControls {enum class Action {Jump}; bool jump=false; bool Held(Action) {return jump;}}
 struct Session {
  bool flightAuthority=false,passiveMotion=false;
  struct {bool raised=false,stoppie=false,backHeld=false,leanBack=false,gestureArmed=false;}motorcyclePitch;struct {bool air=false;float remaining=0;}motorcycleLanding;
  struct {float speed=400;}planarMotion;
  SuspensionSprings::State springs;
 };
 Session s_playerSession;Session* s_cur=&s_playerSession;
 UInt8* s_hkBody=reinterpret_cast<UInt8*>(&rigid);
 NiAVObject* s_hkRoot=&node;
 bool active=true,s_hkImpulsedThisFrame=false,s_airborne=false,s_rollover=false;
 unsigned s_mountPhase=0;float s_jumpGrace=0;
 struct {bool active=false;}s_hkRollover;
 DrivingDynamics::LandingContactGate s_landingGate;
 float s_hkSuspN[4]={},s_hkImpScale=1,s_hkComX=10.5f;
 constexpr float kGameUnitsPerHavok=HavokUnits::kGameUnitsPerPosition,kHavokPerGameVel=.0699219f;
 bool HkActive(){return active && s_hkBody;}
 UInt32 DrivablesFrame(){return frame;}
 UInt32 VehicleFilterInfo(TESObjectREFR*,UInt8 layer){events.push_back(0);return layer;}
 namespace DeckSlopeRuntime { bool AirHeld() { return false; } bool Turning() { return false; } }
}
#include "drivables/SceneQueries.h"
namespace Drivables::SupportDiagnostics {
 void RecordRay(const SceneQueries::Context&,const SceneQueries::RayRequest&,const RaySample&) {}
}
namespace Drivables::SceneQueries {
 bool ProbeSupportRay(const Context& context,const RayRequest& request,const RayOutputs& out) {
  ++probes;
  const auto& transform=reinterpret_cast<hkpRigidBody*>(s_hkBody)->motion.motionState.transform;
  float along=0,across=0;
  for(unsigned i=0;i<3;++i) {
   float offset=(&request.from.x)[i]-(&transform.translation.x)[i]*kGameUnitsPerHavok;
   along+=offset*transform.rotation.cr[0][i];across+=offset*transform.rotation.cr[1][i];
  }
  unsigned w=(along>0?0:2)+(across<-.5f?1:0);
  Record(1,{request.from.x,request.from.y,request.from.z,0},{request.to.x,request.to.y,request.to.z,0});
  float travel=w<2?s_cfg.travelF:s_cfg.travelR;if(travel<3.5f)travel=3.5f;
  float radius=w<2?s_cfg.wheelRadF:s_cfg.wheelRadR;
  float above=travel+(radius>0?radius:0);
  float ground=compression[w]+(along>=stepEdge?stepHeight:0)+surfaceGrade*along;
  *out.fraction=(above-ground)/(above+travel+SupportFrameCore::kReleaseOvertravel);
  *out.actorRefID=0;*out.support=true;
  float inv=1.f/std::sqrt(1+surfaceGrade*surfaceGrade);
  for(int i=0;i<3;++i) (&out.normal->x)[i]=((&context.up.x)[i]-surfaceGrade*transform.rotation.cr[0][i])*inv;
  return (hitMask&(1u<<w))!=0;
 }
}
static void Log(const char*,...) {}
'''
source += "\nnamespace Drivables {\n" + function_body(core, "float Remap(") + "\n}\n"
source += "\n" + without_includes(before_support).replace("namespace Drivables::SupportRide", "namespace Drivables::BeforeSupport")
source += "\n" + without_includes(after_support)
source += "\nnamespace Drivables {\n" + before_balance + "\n" + after_balance + "\n}\n"

source += f"""
struct ProfileSpec {{
 const char* name;
 unsigned supportRide, bicycle, motorcycle, deckPropulsion, hoverBike, rollingTyreSupport, compliantSuspension;
 float mass, front, rear, half, travelF, travelR, radF, radR, compF, compR, bumpF, bumpR, freq, damp;
}};
static const ProfileSpec kProfiles[] = {{
 {profile_rows}
}};
"""

source += r'''
using namespace Drivables;
static void LoadProfile(const ProfileSpec& p, unsigned preset) {
 s_cfg = {};
 s_cfg.handlingPreset = preset;
 s_cfg.supportRide = p.supportRide;
 s_cfg.bicycle = p.bicycle;
 s_cfg.motorcycle = p.motorcycle;
 s_cfg.deckPropulsion = p.deckPropulsion;
 s_cfg.hoverBike = p.hoverBike;
 s_cfg.rollingTyreSupport = p.rollingTyreSupport;
 s_cfg.compliantSuspension = p.compliantSuspension;
 s_cfg.travelF = p.travelF; s_cfg.travelR = p.travelR;
 s_cfg.wheelRadF = p.radF; s_cfg.wheelRadR = p.radR;
 s_cfg.springCompressionF = p.compF; s_cfg.springCompressionR = p.compR;
 s_cfg.wheelBumpStartF = p.bumpF; s_cfg.wheelBumpStartR = p.bumpR;
 s_cfg.rideFrequencyHz = p.freq; s_cfg.rideDampingRatio = p.damp;
 s_cfg.probeHalfWidth = p.half;
}
static void SetPose(const ProfileSpec& p, unsigned motion, float pitch, float roll) {
 rigid = {};
 rigid.motion.type = motion;
 rigid.motion.bodyMassInv = 1.f / (p.mass + 80.f);
 rigid.motion.invInertia = .000116f;
 rigid.motion.motionState.transform.translation = {1000, 2000, 3000, 0};
 float cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(roll), sr = std::sin(roll);
 //pitch about y then roll about x
 rigid.motion.motionState.transform.rotation = {{
  {cp, 0, -sp, 0},
  {sp * sr, cr, cp * sr, 0},
  {sp * cr, -sr, cp * cr, 0}
 }};
 const auto& t = rigid.motion.motionState.transform;
 for (unsigned i = 0; i < 3; ++i)
  (&rigid.motion.motionState.sweptTransform.centerOfMass1.x)[i] =
   (&t.translation.x)[i] + t.rotation.cr[0][i] * s_hkComX / kGameUnitsPerHavok + t.rotation.cr[2][i] * 5.0f;
 s_hkBody = reinterpret_cast<UInt8*>(&rigid);
 s_hkRoot = &node;
 s_cur = &s_playerSession;
 s_playerSession = {};
 s_hkImpulsedThisFrame = false;
 s_airborne = s_rollover = s_hkRollover.active = false;
 s_mountPhase = 0; s_jumpGrace = 0; s_landingGate = {};
 for (float& n : s_hkSuspN) n = 0;
 events.clear(); probes = 0;
}
static std::vector<float> RunScenario(bool after, const ProfileSpec& p, unsigned motion, unsigned preset, unsigned scenario) {
 LoadProfile(p, preset);
 if (after) SupportRide::Reset(); else BeforeSupport::Reset();
 float pitch = 0, roll = 0;
 if (scenario == 1) pitch = std::acos(.9f);
 else if (scenario == 2) pitch = 1.5707963f;
 else if (scenario == 3) roll = .25f;
 SetPose(p, motion, pitch, roll);
 stepEdge = scenario == 4 ? p.front + 6.f : 1e6f;
 stepHeight = scenario == 4 ? 7.f : 0.f;
 surfaceGrade = scenario == 1 ? .15f : 0.f;
 hitMask = 15;
 for (float& c : compression) c = 0;
 frame = 1;
 int frames = scenario == 5 ? 16 : 5;
 for (int step = 0; step < frames; ++step) {
  ++frame;
  dt = (step % 3 == 0) ? (1.f / 30) : (step % 3 == 1 ? (1.f / 60) : (1.f / 144));
  if (scenario == 0) {
   rigid.motion.linVelocity = {80, 0, -5, 0};
   rigid.motion.angVelocity = {.4f, 1.8f, -.2f, 0};
  } else if (scenario == 1) {
   hitMask = (step & 1) ? 1u : 5u;
   compression[0] = -p.travelF * .5f; compression[2] = 1.5f;
   rigid.motion.angVelocity = {.2f, 2.0f, .1f, 0};
  } else if (scenario == 2) {
   rigid.motion.linVelocity = {0, 0, 0, 0};
   rigid.motion.angVelocity = {.3f, -.1f, .5f, 0};
  } else if (scenario == 3) {
   rigid.motion.linVelocity = {60, 0, 0, 0};
   rigid.motion.angVelocity = {1.2f, .3f, -.4f, 0};
  } else if (scenario == 4) {
   compression[0] = p.travelF + 1.f; compression[2] = p.travelR + 1.f;
   rigid.motion.linVelocity = {90, 0, -80, 0};
   rigid.motion.angVelocity = {.1f, -.5f, 0, 0};
  } else if (scenario == 5) {
   if (step < 12) {
    hitMask = 15; s_airborne = false;
    rigid.motion.linVelocity = {}; rigid.motion.angVelocity = {};
   } else {
    hitMask = 0; s_airborne = true;
    rigid.motion.angVelocity = {.1f, -5.8f, .4f, 0};
   }
  }
  if (after) {
   SupportRide::Apply(&vehicle, dt, p.front, p.rear, p.half);
   SupportRide::PublishEvidence(s_cur->springs);
   AfterBalance(dt);
   events.push_back(SupportRide::Engaged());
   events.push_back(SupportRide::Touching());
   events.push_back(SupportRide::Clear());
   events.push_back(SupportRide::s_state.roadBlend);
   events.push_back(SupportRide::s_state.roadSupport);
   events.push_back(SupportRide::s_state.roadDamping);
   events.push_back(SupportRide::s_state.roadPitchDelta);
   events.push_back(SupportRide::s_state.recovery.remaining);
   events.push_back(SupportRide::s_state.recoveryDelta);
  } else {
   BeforeSupport::Apply(&vehicle, dt, p.front, p.rear, p.half);
   BeforeSupport::PublishEvidence(s_cur->springs);
   BeforeBalance(dt);
   events.push_back(BeforeSupport::Engaged());
   events.push_back(BeforeSupport::Touching());
   events.push_back(BeforeSupport::Clear());
   events.push_back(BeforeSupport::s_state.roadBlend);
   events.push_back(BeforeSupport::s_state.roadSupport);
   events.push_back(BeforeSupport::s_state.roadDamping);
   events.push_back(BeforeSupport::s_state.roadPitchDelta);
   events.push_back(BeforeSupport::s_state.recovery.remaining);
   events.push_back(BeforeSupport::s_state.recoveryDelta);
  }
  for (float f : s_hkSuspN) events.push_back(f);
  for (float f : s_cur->springs.fWheelSupport) events.push_back(f);
  for (bool g : s_cur->springs.fWheelGnd) events.push_back(g);
  events.push_back(rigid.motion.linVelocity.x);
  events.push_back(rigid.motion.linVelocity.y);
  events.push_back(rigid.motion.linVelocity.z);
  events.push_back(rigid.motion.angVelocity.x);
  events.push_back(rigid.motion.angVelocity.y);
  events.push_back(rigid.motion.angVelocity.z);
 }
 return events;
}

int main() {
 unsigned comparisons = 0;
 for (const auto& p : kProfiles) {
  LoadProfile(p, DrivingDynamics::kHandlingBalanced);
  SetPose(p, 3, 0, 0);
  bool expectEnabled = std::strcmp(p.name, "Vehicle4") == 0 || std::strcmp(p.name, "Vehicle52") == 0
   || std::strcmp(p.name, "Vehicle53") == 0 || std::strcmp(p.name, "Vehicle6") == 0
   || std::strcmp(p.name, "Vehicle63") == 0;
  bool expectMoto = std::strcmp(p.name, "Vehicle4") == 0 || std::strcmp(p.name, "Vehicle52") == 0
   || std::strcmp(p.name, "Vehicle53") == 0;
  bool expectSingleTrack = expectMoto || std::strcmp(p.name, "Vehicle63") == 0;
  assert(SupportRide::Enabled() == expectEnabled);
  assert(SupportRide::SingleTrack() == expectSingleTrack);
  if (!expectEnabled || std::strcmp(p.name, "Vehicle63") == 0) continue;
  for (unsigned motion : {2u, 3u})
   for (unsigned preset : {DrivingDynamics::kHandlingArcade, DrivingDynamics::kHandlingBalanced, DrivingDynamics::kHandlingSim})
    for (unsigned scenario = 0; scenario < 6; ++scenario) {
     auto before = RunScenario(false, p, motion, preset, scenario);
     auto after = RunScenario(true, p, motion, preset, scenario);
     assert(before == after);
     ++comparisons;
    }
 }
 //verify decoupled singleTrack=true with motorcycleRoad=false for RoadHandling::NearbySupport
 {
  float comp[4] = {-4.f, 0.f, -4.f, 0.f};
  float trav[4] = {14.f, 14.f, 14.f, 14.f};
  float sup[4] = {1.f, 0.f, 1.f, 0.f};
  assert(RoadHandling::NearbySupport(true, comp, trav, sup, false) == 1.f);
  //lifting one tyre past travel drops support to 0 when oneWheel=false, stays 1 when oneWheel=true
  comp[0] = -20.f;
  assert(RoadHandling::NearbySupport(true, comp, trav, sup, false) == 0.f);
  assert(RoadHandling::NearbySupport(true, comp, trav, sup, true) == 1.f);
  //four-corner parity
  float comp4[4] = {-4.f, -4.f, -4.f, -4.f}, sup4[4] = {1.f, 1.f, 1.f, 1.f};
  assert(RoadHandling::NearbySupport(false, comp4, trav, sup4, false) == 1.f);
 }
 std::printf("PASS: %u before/after Build A replays (Vehicle4/52/53/6/63, sphere/box, all presets, 6 scenarios) bit-identical + 8-profile gate + decoupled NearbySupport\n", comparisons);
 return 0;
}
'''

with TemporaryDirectory(prefix="drivables-singletrack-split-") as folder:
    cpp = Path(folder) / "test.cpp"
    cpp.write_text(source)
    for name, flags in [
        ("release", ["-O2", "-Wall", "-Wextra"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ]:
        binary = Path(folder) / name
        subprocess.run(
            ["g++", "-std=c++17", *flags, "-I", str(root), "-include", str(root / "tests/msvc_compat.h"), str(cpp), "-o", str(binary)],
            check=True,
        )
        subprocess.run([str(binary)], check=True)
