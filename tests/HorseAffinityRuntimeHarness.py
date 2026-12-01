"""Run production affinity accounting against saved ownership and a sampled ride."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
production = '\n'.join(line for line in (ROOT/'drivables/HorseAffinity.cpp').read_text().splitlines()
                       if not line.startswith('#include'))
fixture = r'''
#include "drivables/HorseAffinity.h"
#include "drivables/HorseJourney.h"
#include "drivables/HorseOwnershipPolicy.h"
#include <cassert>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#define sprintf_s snprintf
void Log(const char*, ...) {}
namespace Drivables {
struct Config { bool horseAffinity = true, horseAffinityMilestones = true; float horseAffinityGain = 1; } s_cfgGlobal;
HorseOwnershipPolicy::State saved;
HorseAffinityTravel::Sample sample { 1, 2, 3, 0, 0, 91.875f, 91.875f, 800, true, true, false };
std::vector<std::string> messages;
std::function<void()> onMessage;
void CornerMessage(const char* message) { messages.emplace_back(message); if (onMessage) onMessage(); }
namespace HorseAffinityFeedback {
unsigned pendingHorse=0;HorseAffinityPolicy::Stage pendingStage=HorseAffinityPolicy::Unfamiliar;
void Reset(){pendingHorse=0;pendingStage=HorseAffinityPolicy::Unfamiliar;}
void Forget(unsigned id){if(pendingHorse==id)Reset();}
void Report(unsigned id,const HorseAffinityPolicy::Change& change,bool){if(change.milestone){pendingHorse=id;pendingStage=change.stage;}}
void Update(float,bool active){if(active&&pendingHorse){auto stage=pendingStage;Reset();CornerMessage(HorseAffinityPolicy::Label(stage));}}
}
namespace HorseOwnership {
bool IsStabled(unsigned horse) { return saved.IsStabled(horse); }
bool SetBondForDebug(unsigned horse, float percent) { return saved.SetBondForDebug(horse, percent); }
HorseAffinityPolicy::Clock AffinityClock() { return saved.Clock(); }
void AdvanceAffinityClock(HorseAffinityPolicy::Clock elapsed) { saved.AdvanceClock(elapsed); }
HorseAffinityPolicy::Change AdvanceAffinityTravel(unsigned horse, HorseAffinityPolicy::Clock units) { return saved.Travel(horse, units); }
HorseAffinityPolicy::Change CommitAffinityCare(unsigned horse, HorseAffinityPolicy::Care kind, bool completed, bool restored, unsigned gain) {
 return saved.Care(horse, kind, completed, restored, gain);
}
HorseAffinity::View AffinityView(unsigned horse) {
 auto* e = saved.Find(horse);
 return e ? HorseAffinity::View { true, saved.Clock() < e->affinity.waryUntil, e->experience.bond, e->affinity.stage, e->affinity.rewardAt > saved.Clock() ? e->affinity.rewardAt - saved.Clock() : 0 } : HorseAffinity::View {};
}
}
namespace HorseAffinity {
 Scene scene { 1, 2, 3, 4 };
 Scene ReadCareScene(unsigned) { return scene; }
 HorseAffinityTravel::Sample ReadRide() { return sample; }
}
}
'''
# MSVC's array-sized sprintf_s overload has no size argument at the callsite.
fixture = fixture.replace('#define sprintf_s snprintf', r'''
template<size_t N, class... A> int sprintf_s(char (&buffer)[N], const char* format, A... args) {
 return snprintf(buffer, N, format, args...);
}
''')
tests = r'''
using namespace Drivables;
using namespace HorseAffinity;
using namespace HorseAffinityPolicy;
unsigned checks = 0;
void CheckAt(bool value, int line) { ++checks; if (!value) fprintf(stderr,"runtime failure at line %d check %u\n",line,checks); assert(value); }
#define Check(value) CheckAt(value,__LINE__)
void Fresh() {
 Reset(); saved.Clear(); scene = {1,2,3,4}; messages.clear(); onMessage = {}; s_cfgGlobal = {};
 saved.RegisterStable(1, 0, HorseOwnershipPolicy::kOwned);
 saved.RegisterStable(2, 0, HorseOwnershipPolicy::kOwned);
 sample = { 1, 2, 3, 0, 0, 91.875f, 91.875f, 800, true, true, false };
}
void Step(float dt, bool active = true) { if(active) sample.x += 91.875 * double(dt); Update(dt, active); }
int main() {
 for (unsigned hz : { 10, 30, 60, 144 }) {
  Fresh(); for (unsigned i=0; i<hz*61; ++i) Step(1.f/hz);
  auto* entry = saved.Find(1);
  Check(entry->experience.bond >= 60 && entry->experience.bond <= 61);
  Check(saved.Clock() >= 61*kSecond-10 && saved.Clock() <= 61*kSecond+10);
  Check(saved.Find(2)->experience.bond == 0 && !entry->experience.rideMS && !entry->experience.careCooldownMS);
 }
 Fresh(); Step(.25f); auto token = BeginCare(1, Care::Pat);
 Check(CompleteCare(1, token, true) && Get(1).bond == 100);
 Check(!CompleteCare(1, token, true)); Check(Get(1).careRemaining == 300*kSecond);
 auto clock = saved.Clock();
 for (unsigned i=0;i<100;++i) Step(1, false);
 Check(saved.Clock() == clock && Get(1).bond == 100);
 sample.x += 9000; Update(.25f, true); Check(Get(1).bond == 100);
 auto feed = BeginCare(2, Care::Feed);
 Check(!CompleteCare(2, feed, true, false) && Get(2).bond == 0);
 feed = BeginCare(2, Care::Feed);
 Check(CompleteCare(2, feed, true, true) && Get(2).bond == 150);
 Check(!CompleteCare(2, feed, true, true));
 Fresh(); token = BeginCare(1, Care::Brush);
 Check(!CompleteCare(1, token, true, false) && Get(1).bond == 0 && !Get(1).careRemaining);
 token = BeginCare(1, Care::Brush);
 Check(!CompleteCare(1, token, false, true) && !Get(1).careRemaining);
 token = BeginCare(1, Care::Brush);
 Check(CompleteCare(1, token, true, true) && Get(1).bond == 100);
 Check(!CompleteCare(1, token, true, true));
 token = BeginCare(1, Care::Brush);
 Check(!CompleteCare(1, token, true, true) && Get(1).bond == 100);
 token = BeginCare(1, Care::Pat);
 Check(!CompleteCare(1, token, true) && Get(1).bond == 100);
 token = BeginCare(1, Care::Feed);
 Check(!CompleteCare(1, token, true, true) && Get(1).bond == 100);
 saved.AdvanceClock(300*kSecond);
 token = BeginCare(1, Care::Brush);
 Check(!CompleteCare(1, token, true, false) && !Get(1).careRemaining);
 token = BeginCare(1, Care::Brush);
 Check(CompleteCare(1, token, true, true) && Get(1).bond == 200);
 Fresh(); token = BeginCare(1, Care::Pat);
 Check(CompleteCare(1, token, true) && Get(1).bond == 100);
 auto stale = BeginCare(1, Care::Pat); Reset();
 auto current = BeginCare(1, Care::Pat); Check(current > stale && !CompleteCare(1, stale, true));
 Check(!CompleteCare(1, current, false));
 saved.AdvanceClock(300*kSecond);
 s_cfgGlobal.horseAffinity = false; token = BeginCare(1, Care::Pat);
 Check(!CompleteCare(1, token, true)); Check(Get(1).careRemaining == 0);
 for(unsigned i=0;i<20;++i) Step(.25f);
 Check(Get(1).bond == 100);
 s_cfgGlobal.horseAffinity = true; token = BeginCare(1, Care::Pat);
 Check(CompleteCare(1, token, true) && Get(1).bond == 200);
 Check(!Get(999).known && Get(1).stage == Unfamiliar);
 Fresh(); sample.intent = false;
 for (unsigned i=0;i<400;++i) Step(.25f); Check(Get(1).bond == 0);
 sample.intent = true; sample.safe = false;
 for (unsigned i=0;i<400;++i) Step(.25f); Check(Get(1).bond == 0);
 sample.safe = true; sample.horse = 999;
 for (unsigned i=0;i<400;++i) Step(.25f); Check(Get(1).bond == 0);
 Fresh(); auto horse = saved.Find(1)->experience; horse.bond = 999; saved.SetExperience(1, horse);
 onMessage = [](){ Reset(); saved.Clear(); };
 for (unsigned i=0;i<8;++i) Step(.25f);
 Check(messages.size() == 1 && !saved.Size());
 Fresh(); horse = saved.Find(1)->experience; horse.bond = 8000; saved.SetExperience(1, horse);
 for (unsigned i=0;i<8;++i) Step(.25f); Check(messages.empty() && Get(1).stage == Close);
 Fresh(); token = BeginCare(1, Care::Pat); saved.AdvanceClock(60*kSecond);
 Check(!CompleteCare(1, token, true)); Check(Get(1).careRemaining == 0);
 for (unsigned i=3;i<11;++i) { saved.RegisterStable(i, 0, HorseOwnershipPolicy::kOwned); Check(BeginCare(i, Care::Pat) != 0); }
 Check(BeginCare(1, Care::Pat) == 0); saved.AdvanceClock(60*kSecond); Check(BeginCare(1, Care::Pat) != 0);
 Fresh(); token = BeginCare(1, Care::Pat); scene.horseRoot = 99;
 Check(!CompleteCare(1, token, true) && Get(1).bond == 0);
 Fresh(); token = BeginCare(1, Care::Pat); scene = {};
 Check(!CompleteCare(1, token, true) && Get(1).bond == 0);
 Fresh(); s_cfgGlobal.horseAffinityGain = .25f; token = BeginCare(1, Care::Feed);
 Check(CompleteCare(1, token, true, true) && Get(1).bond == 37 && saved.Find(1)->affinity.progress == 500000);
 Fresh(); auto first = BeginCare(1, Care::Pat); auto other = BeginCare(2, Care::Pat);
 Check(SetForDebug(1, 50) && Get(1).bond == 5000 && Get(1).stage == Trusted);
 Check(!CompleteCare(1, first, true) && CompleteCare(2, other, true));
 Check(messages.empty());
 Step(.25f); Check(Get(1).bond == 5000);
 Check(SetForDebug(1, 49) && Get(1).stage == Familiar);
 Check(SetForDebug(1, 80) && Get(1).stage == Close);
 Check(!SetForDebug(1, NAN) && Get(1).bond == 8000);
 s_cfgGlobal.horseAffinity = false;
 Check(SetForDebug(1, 25) && Get(1).bond == 2500);
 Fresh(); Step(.25f); Step(.25f);
 Check(SetForDebug(1, 10));
 Step(.25f); Check(saved.Find(1)->affinity.progress == 0);
 for (unsigned i = 0; i < 4; ++i) Step(.25f);
 Check(Get(1).bond == 1001 && messages.empty());
 Fresh();s_cfgGlobal.horseAffinity=false;
 for(unsigned i=0;i<130;++i)Step(.25f);
 Check(HorseJourney::Pending(1)&&Get(1).bond==0);
 Fresh();Check(SetForDebug(1,100));
 for(unsigned i=0;i<130;++i)Step(.25f);
 Check(HorseJourney::Pending(1)&&Get(1).bond==10000);
 printf("affinity runtime: %u checks passed\n", checks);
}
'''
with TemporaryDirectory(prefix='horse-affinity-') as tmp:
    cpp, exe = Path(tmp)/'runtime.cpp', Path(tmp)/'runtime'
    journey = "\n".join(line for line in (ROOT/"drivables/HorseJourney.cpp").read_text().splitlines() if not line.startswith("#include"))
    cpp.write_text(fixture+journey+production+tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
