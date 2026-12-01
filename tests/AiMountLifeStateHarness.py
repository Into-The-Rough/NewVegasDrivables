"""A save writes an AI-ridden horse with its own life state through the bare engine setter and the
next ride frame takes the restraint back the same way, so a save never stops combat, resets the
process or zeroes the horse's velocity. Any other return to the restraint keeps the full setter."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
core = (root / 'Drivables.cpp').read_text()
end = (root / 'drivables/AiRideEnd.cpp').read_text()


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    stop, depth = brace + 1, 1
    while depth:
        depth += (source[stop] == '{') - (source[stop] == '}')
        stop += 1
    return source[start:stop]


bare = block(end, 'static void SetLifeStateOnly(Actor* mount, UInt32 state)')
lend = block(end, 'void LendMountLifeStateForSave()')
hold = block(end, 'void HoldMountRestrained(Actor* mount)')
assert 'kAddr_SetLifeState' in bare and 'SetVehicleLifeState' not in lend

save = block(core, 'void OnSaveGame()')
assert 'if (s_aiDriving) AiRideEnd::LendMountLifeStateForSave();' in save and 'RestoreMountLifeState' not in save
update = block(core, 'static void UpdateAiLivingMount(')
assert 'AiRideEnd::HoldMountRestrained(mount);' in update and 'SetVehicleLifeState' not in update
stop = block(core, 'static void StopDriving(bool placeAtVehicle, bool audioFade, bool deferPlayerHandoff,')
assert stop.index('s_cur->livingMountLifeStateLent = false;') < stop.index('if (s_cfg.livingMount) {')
assert core.count('s_aiHandoverMountID = 0;\n\t\ts_cur->aiHandoverRob = false;\n\t\ts_cur->livingMountLifeStateLent = false;') == 3

fixture = r'''
#include <cassert>
#include <cstdio>
using UInt32 = unsigned; using UInt8 = unsigned char;
struct TESObjectREFR { bool IsActor() const { return true; } };
struct Actor : TESObjectREFR {
	static constexpr UInt32 kLifeState_Alive = 0, kLifeState_Unconscious = 3, kLifeState_Restrained = 5;
	UInt32 lifeState = kLifeState_Alive; bool dead = false;
	bool GetDead() const { return dead; }
};
Actor horse;
unsigned bareCalls = 0, fullCalls = 0;
float velocity = 3;
namespace Drivables {
constexpr UInt32 kAddr_SetLifeState = 0;
struct Config { bool livingMount = true; };
struct Bank { Config cfg; UInt8 livingMountSavedLifeState = 0; bool livingMountLifeStateSaved = true;
	bool livingMountLifeStateLent = false; } bank;
Bank* s_cur = &bank;
#define s_cfg (s_cur->cfg)
#define s_livingMountSavedLifeState (s_cur->livingMountSavedLifeState)
#define s_livingMountLifeStateSaved (s_cur->livingMountLifeStateSaved)
TESObjectREFR* ResolveVehicleRef() { return &horse; }
//the full setter: the engine write plus stop combat, the process reset and a zeroed velocity
void SetVehicleLifeState(Actor* veh, UInt32 target)
{
	if (veh->lifeState == target) return;
	++fullCalls; veh->lifeState = target; velocity = 0;
}
}
void BareSetter(Actor* veh, UInt32 state) { ++bareCalls; veh->lifeState = state; }
namespace Drivables::AiRideEnd {
'''

tests = r'''
}
using namespace Drivables;
void Frame() { AiRideEnd::HoldMountRestrained(&horse); }
int main()
{
	//the ride starts with the full restraint, later frames find it held
	SetVehicleLifeState(&horse, Actor::kLifeState_Restrained);
	velocity = 3; fullCalls = 0;
	for (int i = 0; i < 30; i++) Frame();
	assert(fullCalls == 0 && bareCalls == 0 && velocity == 3);
	//the save writes the horse alive and the next frame takes the restraint back, nothing else moves
	for (int save = 0; save < 3; save++) {
		AiRideEnd::LendMountLifeStateForSave();
		assert(horse.lifeState == Actor::kLifeState_Alive && bank.livingMountLifeStateLent);
		Frame();
		assert(horse.lifeState == Actor::kLifeState_Restrained && !bank.livingMountLifeStateLent);
	}
	assert(bareCalls == 6 && fullCalls == 0 && velocity == 3);
	//anything else that freed the horse is restrained in full, as a fresh ride would be
	horse.lifeState = Actor::kLifeState_Alive;
	Frame();
	assert(fullCalls == 1 && velocity == 0);
	//a lent state that changed before the frame is not taken back blind
	AiRideEnd::LendMountLifeStateForSave(); horse.lifeState = Actor::kLifeState_Unconscious; velocity = 3;
	Frame();
	assert(fullCalls == 2 && bareCalls == 7 && horse.lifeState == Actor::kLifeState_Restrained);
	//a horse that is not restrained or is dead is never lent
	horse.lifeState = Actor::kLifeState_Alive; bareCalls = 0;
	AiRideEnd::LendMountLifeStateForSave(); assert(bareCalls == 0 && !bank.livingMountLifeStateLent);
	horse.lifeState = Actor::kLifeState_Restrained; horse.dead = true;
	AiRideEnd::LendMountLifeStateForSave(); assert(bareCalls == 0);
	std::puts("PASS ai mount life state: saves lend the state and take it back bare, other returns restrain in full");
}
'''

with TemporaryDirectory(prefix='ai-mount-life-') as directory:
    path = Path(directory)
    shim = bare.replace('((void(__thiscall*)(Actor*, UInt32))kAddr_SetLifeState)(mount, state);',
                        'BareSetter(mount, state);')
    assert shim != bare
    (path / 'test.cpp').write_text(fixture + shim + '\n' + lend + '\n' + hold + '\n' + tests)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', *flags, str(path / 'test.cpp'),
                        '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
