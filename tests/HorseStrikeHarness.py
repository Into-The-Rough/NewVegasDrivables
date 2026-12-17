"""compile the production ride strike against native push fixtures: horses knocked down
through the horse-fall registry, the player's ridden horse handed its fall, an unbound
bonnet interaction falling back to the full push, and the struck mass budget."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/RunOverPush.cpp").read_text()
source = source[source.index("namespace Drivables::RunOverPush"):]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>
using UInt8 = unsigned char;
using UInt32 = unsigned;
#include "drivables/HorseStrike.h"
#include "drivables/HorseFall.h"
#include "drivables/OrganicHitsPolicy.h"
#include "drivables/RunOverPush.h"
struct NiVector3 { float x = 0, y = 0, z = 0; NiVector3() = default; NiVector3(float a, float b, float c) : x(a), y(b), z(c) {} };
class Actor;
//the native push contract: 0x91ff3e asks the shared knockdown predicate, a refusal
//falls back to the controller push channel 0xc6d4d0, which keeps the larger push
struct Process {
 bool knockable = false; int knocked = 0;
 std::vector<float> ragdolls; float controller = 0;
 void PushActorAway(Actor*, float, float, float, float force);
};
class TESForm { public: UInt32 refID = 0; bool IsActor() { return true; } };
class TESObjectREFR : public TESForm { public: NiVector3 position; };
class Actor : public TESObjectREFR { public: Process* baseProcess = nullptr; bool dead = false, horse = false; bool GetDead() { return dead; } };
namespace Drivables {
 struct Config { float runOverForcePerMS = 2.5f; };
 static std::map<UInt32, TESForm*> forms;
 TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
 UInt8* GetCharCtrl(Actor* a) { return (UInt8*)a; }
 bool IsLivingMountActor(TESObjectREFR* r) { return ((Actor*)r)->horse; }
 static bool busy = false, petted = false;
 bool VehicleBusy(UInt32) { return busy; }
 bool HorsePettingActive(UInt32) { return petted; }
 namespace HorseTethers { static bool tethered = false; bool Contains(UInt32) { return tethered; } }
 namespace HorseFalls {
  static UInt32 ridden = 0, held = 0; static bool admit = true, queue = true; static unsigned begins = 0, strikes = 0;
  static HorseFall::Vector launch; static bool knock = false;
  bool Ridden(UInt32 id) { return id && id == ridden; }
  bool Holds(UInt32 id) { return id && id == held; }
  bool BeginCrash(Actor* a) { ++begins; if (!admit) return false; held = a->refID; return true; }
  bool Strike(Actor*, HorseFall::Vector v, bool k) { ++strikes; launch = v; knock = k; return queue; }
 }
 namespace PedestrianImpact {
  static unsigned prepares = 0; static bool binds = true;
  unsigned Prepare(TESObjectREFR*, Actor*) { return ++prepares; }
  bool Arm(unsigned ticket) { return ticket && binds; }
 }
 namespace SpikeRam {
  static unsigned struck = 0;
  void Struck(TESObjectREFR*, Actor*) { ++struck; }
 }
}
template<class T> T ThisCall(UInt32 address, UInt8* cc, NiVector3* disp, float seconds) {
 assert(address == 0xC6D4D0 && seconds > 0);
 auto* actor = (Actor*)cc;
 //0xC6D5C0 adds the stored velocity times the seconds left, so the body starts at the displacement's length a second
 float push = std::hypot(disp->x, disp->y) / 70.0f;
 if (push > actor->baseProcess->controller) actor->baseProcess->controller = push;
 return T();
}
void Log(const char*, ...) {}
static bool Knockable(Actor* a) {
 return a->horse ? Drivables::HorseFalls::Holds(a->refID) : a->baseProcess->knockable;
}
void Process::PushActorAway(Actor* a, float, float, float, float force) {
 float launch = force / 2.5f;
 if (Knockable(a)) { ragdolls.push_back(launch); knocked = 2; }
 else if (launch > controller) controller = launch;
}
'''
tests = r'''
using namespace Drivables;
static Config config;
static TESObjectREFR car;
static void Clear(Actor& a, Process& p) {
 p.ragdolls.clear(); p.controller = 0; p.knocked = 0;
 HorseFalls::ridden = HorseFalls::held = 0; HorseFalls::admit = HorseFalls::queue = true;
 HorseFalls::begins = HorseFalls::strikes = 0; PedestrianImpact::prepares = 0; PedestrianImpact::binds = true;
 busy = petted = HorseTethers::tethered = false; a.dead = false;
}
static bool Near(float a, float b) { return std::fabs(a - b) < 0.001f; }
static void CheckDecision() {
 using namespace HorseStrike;
 Facts f; assert(Decide(f) == kNotHorse);
 f.horse = true; assert(Decide(f) == kOnFeet);
 f.knock = true; assert(Decide(f) == kKnockDown);
 for (int held = 0; held < 3; ++held) {
  Facts g = f; (held == 0 ? g.ride : held == 1 ? g.tethered : g.cared) = true;
  assert(Decide(g) == kOnFeet);
 }
 Facts r = f; r.riddenByPlayer = true; r.ride = true; assert(Decide(r) == kRiddenFall);
 r.knock = false; assert(Decide(r) == kRiddenFall);
 assert(Interacts(kNotHorse, true, true) && Interacts(kKnockDown, true, true));
 assert(!Interacts(kOnFeet, true, true) && !Interacts(kRiddenFall, true, true));
 assert(!Interacts(kNotHorse, false, true) && !Interacts(kNotHorse, true, false));
 std::puts("horse strike decision: free horses go down, ridden, tethered and cared-for horses stay up, the player's horse falls through its ride passed");
}
static void CheckPushes() {
 Process p; Actor a; a.refID = 20; a.baseProcess = &p; Drivables::forms[20] = &a;
 const float L = 8.0f;
 //pedestrian whose interaction binds keeps the carried share only
 Clear(a, p); p.knockable = true;
 RunOverPush::Hit(&a, &car, L, 0, 1, true, true, config);
 assert(PedestrianImpact::prepares == 1 && p.ragdolls.size() == 1 && Near(p.ragdolls[0], L * RunOverPush::kInteractionShare));
 //every knockdown is offered to the spikes, a shove is not
 assert(SpikeRam::struck == 1);
 Clear(a, p); p.knockable = true;
 RunOverPush::Hit(&a, &car, L, 0, 1, false, true, config);
 assert(SpikeRam::struck == 1);
 //a prepared interaction that cannot bind falls back to the whole launch
 Clear(a, p); p.knockable = false; PedestrianImpact::binds = false;
 RunOverPush::Hit(&a, &car, L, 0, 1, true, true, config);
 assert(p.ragdolls.empty() && Near(p.controller, L));
 Clear(a, p); p.knockable = true; PedestrianImpact::binds = false;
 RunOverPush::Hit(&a, &car, L, 0, 1, true, true, config);
 assert(p.ragdolls.size() == 2 && Near(p.ragdolls.back(), L));
 //a victim gone before the fallback is not pushed again
 Clear(a, p); p.knockable = true; PedestrianImpact::binds = false; a.dead = true;
 RunOverPush::Hit(&a, &car, L, 0, 1, true, true, config);
 assert(p.ragdolls.size() == 1); a.dead = false;
 //a shove never prepares the interaction, so it is never cut
 Clear(a, p); p.knockable = true;
 RunOverPush::Hit(&a, &car, L, 0, 1, false, true, config);
 assert(PedestrianImpact::prepares == 0 && p.ragdolls.empty() && Near(p.controller, L));
 Clear(a, p); p.knockable = true;
 RunOverPush::Hit(&a, &car, L, 0, 1, true, false, config);
 assert(PedestrianImpact::prepares == 0 && p.ragdolls.size() == 1 && Near(p.ragdolls[0], L));
 //a free horse is admitted to the fall registry before the push reaches the native predicate
 a.horse = true;
 Clear(a, p);
 RunOverPush::Hit(&a, &car, L, 0, 1, true, true, config);
 assert(HorseFalls::begins == 1 && HorseFalls::Holds(20) && p.ragdolls.size() == 1);
 assert(Near(p.ragdolls[0], L * RunOverPush::kInteractionShare) && PedestrianImpact::prepares == 1);
 Clear(a, p); PedestrianImpact::binds = false;
 RunOverPush::Hit(&a, &car, L, 0, 1, true, true, config);
 assert(p.ragdolls.size() == 2 && Near(p.ragdolls.back(), L));
 //a horse already falling is not admitted twice
 Clear(a, p); HorseFalls::held = 20;
 RunOverPush::Hit(&a, &car, L, 0, 1, true, true, config);
 assert(HorseFalls::begins == 0 && p.ragdolls.size() == 1);
 //below the ragdoll speed a horse is shoved on its feet and never registered
 Clear(a, p);
 RunOverPush::Hit(&a, &car, L, 0, 1, false, true, config);
 assert(HorseFalls::begins == 0 && !HorseFalls::Holds(20) && p.ragdolls.empty() && Near(p.controller, L));
 //held horses and a refused registration stay up and take the whole push
 for (int held = 0; held < 4; ++held) {
  Clear(a, p);
  if (held == 0) busy = true; else if (held == 1) HorseTethers::tethered = true;
  else if (held == 2) petted = true; else HorseFalls::admit = false;
  RunOverPush::Hit(&a, &car, L, 0, 1, true, true, config);
  assert(HorseFalls::begins == (held == 3 ? 1u : 0u) && !HorseFalls::Holds(20));
  assert(PedestrianImpact::prepares == 0 && p.ragdolls.empty() && Near(p.controller, L));
 }
 //the player's horse hands the strike to its ride, which throws the rider before the horse goes down
 for (bool knock : {true, false}) {
  Clear(a, p); HorseFalls::ridden = 20; busy = true;
  RunOverPush::Hit(&a, &car, L, 0.6f, 0.8f, knock, true, config);
  assert(HorseFalls::strikes == 1 && HorseFalls::knock == knock && HorseFalls::begins == 0);
  assert(Near(HorseFalls::launch.x, 0.6f * L) && Near(HorseFalls::launch.y, 0.8f * L) && HorseFalls::launch.z == 0);
  assert(p.ragdolls.empty() && p.controller == 0 && PedestrianImpact::prepares == 0);
 }
 Clear(a, p); HorseFalls::ridden = 20; HorseFalls::queue = false;
 RunOverPush::Hit(&a, &car, L, 0, 1, true, true, config);
 assert(p.ragdolls.empty() && Near(p.controller, L));
 Drivables::forms.erase(20);
 std::puts("ride strike pushes: carried share only while bound, full fallback, shoves uncut, horses registered, held and ridden horses passed");
}
static void CheckMass() {
 using namespace OrganicHits;
 assert(BodyMass(false, 0, false, 1.0f) == kHumanMass && BodyMass(false, 0, false, 1.1f) == kHumanMass * 1.1f);
 assert(BodyMass(true, 0, false, 1.0f) == 45.0f && BodyMass(true, 4, false, 1.0f) == 250.0f);
 assert(BodyMass(true, 0, true, 1.0f) == kHorseMass && kHorseMass >= 400 && kHorseMass <= 500);
 assert(Near(BodyMass(true, 0, true, 0.9f), kHorseMass * 0.729f));
 //the logged 9.4 m/s Old Rusty hit on a standing horse: honest momentum, one impact spends the budget at once
 float launch = RunOverPush::LaunchSpeed(9.4f, 1500, BodyMass(true, 0, true, 1.0f));
 assert(launch > 6.5f && launch < 8.0f);
 LossBudget budget;
 float retain = Retain(budget, 1500, BodyMass(true, 0, true, 1.0f) * kMomentumShare, 1.0f / 60);
 assert(Near(retain, 1500 / (1500 + kHorseMass * kMomentumShare)));
 LossBudget pedestrian;
 assert(Near(Retain(pedestrian, 1500, kHumanMass * kMomentumShare, 1.0f / 60), 1500 / (1500 + kHumanMass * kMomentumShare)));
 //a crowd leaning on the ride loses its budget and then no more than the per-second rate
 for (float hz : {30.0f, 60.0f, 144.0f}) {
  LossBudget crowd; float kept = 1;
  for (int frame = 0; frame < int(hz); ++frame) kept *= Retain(crowd, 1500, 500, 1 / hz);
  assert(kept >= (1 - kMaxLossPerSecond) * (1 - kMaxLossPerSecond) - 0.001f);
  float second = 1;
  for (int frame = 0; frame < int(hz); ++frame) second *= Retain(crowd, 1500, 500, 1 / hz);
  assert(Near(second, 1 - kMaxLossPerSecond));
  assert(kept * second > 0);
 }
 LossBudget idle; Retain(idle, 1500, 1e6f, 0); assert(Near(Retain(idle, 1500, 1e6f, 0), 1));
 assert(Near(Retain(idle, 1500, 1e6f, 1.0f), 1 - kMaxLossPerSecond));
 assert(Retain(idle, 1500, 0, 1) == 1 && Retain(idle, 0, 50, 1) == 1 && Retain(idle, 1500, NAN, 1) == 1);
 std::puts("struck mass: horses 450 kg, pedestrians and creatures unchanged, one impact spends the budget, crowds held to 30% a second passed");
}
int main() { CheckDecision(); CheckPushes(); CheckMass(); }
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / "horse-strike.cpp"
    exe = Path(folder) / "horse-strike"
    cpp.write_text(fixture + source + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Wno-unused-parameter", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
