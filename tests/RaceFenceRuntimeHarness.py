"""exercise the shared mounted race adapter and its once-per-miss sound dispatch."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/Racing.cpp').read_text()
start = source.index('\tvoid MountFenceControls(')
end = source.index('\tvoid RiderControls(', start)
function = source[start:end]
main = (root / 'Drivables.cpp').read_text()
motion_source = (root / 'drivables/MountMotion.cpp').read_text()
advance = motion_source[motion_source.index('LivingMount::Output Advance('):]
advance = advance[:advance.index('\n\t}\n')]
assert 'LivingMount::Step(plan.motion, plan.params, command,' in advance
for start_name, end_name in [('static void UpdateLivingMount(', 'static void UpdateAiLivingMount('),
                             ('static void UpdateAiLivingMount(', '\n\tstatic ',)]:
    begin = main.index(start_name)
    end = main.index(end_name, begin + len(start_name))
    body = main[begin:end]
    assert body.count('Racing::MountFenceControls(') == 1
    assert body.count('MountMotion::Advance(') == 1
    assert body.index('Racing::MountFenceControls(') < body.index('MountMotion::Advance(')

fixture = r'''
#include "dynamics/RaceFence.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace RaceCore;
using UInt32=unsigned long;
enum Phase { Idle,Running,Results };
Phase s_phase=Running;
unsigned s_entrants=2;
Track s_track;
struct Racer {
    UInt32 vehicle=0; Car car; bool remote=false;
    struct { bool finished=false,dnf=false; } progress;
    RaceFence::State fencePenalty; const char* name="test";
} s_racers[8];
struct Bank { UInt32 vehRefID=0; unsigned livingMountRaceEntrant=~0u; } banks[2];
Bank* s_cur=&banks[0];
unsigned sounds=0,voices=0,impacts=0,messages=0;
void Log(const char*,...) {}
void CornerMessage(const char*) { ++messages; }
void PlayVehicleSound(const char* path,float gain) {
    ++sounds;
    if(std::strstr(path,"hap_horse\\pain\\")) {++voices;assert(gain==.75f);}
    else {++impacts;assert(std::strstr(path,"sledge\\wood\\") && gain==.45f);}
}
void PlayAttachedVehicleSound(const char* path,float gain){PlayVehicleSound(path,gain);}
namespace RaceAnnouncerCore { enum class Moment { Kick, Fence, Dynamite, Record }; }
namespace RaceAnnouncer { void Moment(RaceAnnouncerCore::Moment, unsigned) {} void Reset() {} void ReloadSettings(const char*) {} }

FUNCTION
int main() {
    s_track.count=4;s_track.length=400000;s_track.halfWidth=420;
    s_track.points[0]={0,0,0};s_track.points[1]={100000,0,0};
    s_track.points[2]={100000,100000,0};s_track.points[3]={0,100000,0};
    s_track.jumpCount=1;s_track.jumps[0]={50000,0,482,42};
    for(unsigned i=0;i<2;++i) {
        s_cur=&banks[i];s_cur->vehRefID=10+i;
        auto& r=s_racers[i];r.vehicle=10+i;r.car.mount=true;r.car.topSpeed=10;r.car.halfWidth=30;r.car.halfLength=80;
        LivingMount::State motion={600}; LivingMount::Input command={1,0,0,0,true,false};command.cap=608;
        MountFenceControls(10+i,{49990,0,0},true,false,216,.02f,motion,command);
        MountFenceControls(10+i,{50010,0,0},true,false,216,.02f,motion,command);
        assert(sounds==(i+1)*2 && voices==i+1 && impacts==i+1);
        assert(motion.speed==216 && !command.sprint && command.cap==216);
        MountFenceControls(10+i,{50015,0,0},true,false,216,.02f,motion,command);
        assert(sounds==(i+1)*2);
        assert(s_cur->livingMountRaceEntrant==i);
    }
    assert(messages==1);
    LivingMount::State motion={600};LivingMount::Input command={1,0,0,0,true,false};command.cap=608;
    s_phase=Results;
    MountFenceControls(11,{50015,0,0},true,false,216,.02f,motion,command);
    assert(motion.speed==600 && command.sprint);
    s_phase=Running;s_racers[1].progress.dnf=true;
    MountFenceControls(11,{50015,0,0},true,false,216,.02f,motion,command);
    assert(motion.speed==600 && sounds==4);
    s_racers[1].progress.dnf=false;s_racers[1].vehicle=12;
    MountFenceControls(11,{50015,0,0},true,false,216,.02f,motion,command);
    assert(motion.speed==600 && sounds==4 && s_cur->livingMountRaceEntrant==s_entrants);
    std::puts("race fence runtime: player/NPC parity, cached identity, race scope and once-per-miss voice/foley passed");
}
'''.replace('FUNCTION', function)
with TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / 'runtime.cpp').write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(root), str(path / 'runtime.cpp'), '-o', str(path / 'runtime')], check=True)
    subprocess.run([str(path / 'runtime')], check=True)
