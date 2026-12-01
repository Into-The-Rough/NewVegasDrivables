"""An ai ride's exit once it has pulled up: the production RideExit run against a stub bank (passengers out in seat order,
the rider's clip refused for each missing piece and logged, played at the stop's rate otherwise, the driver's door
following the clip and shut at the end), the car clip's pacing, and the wiring that gives npc riders the player's own
get-out and swing-off clips without changing the player's."""
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(name):
	return (ROOT / name).read_text(encoding='utf-8')


def squash(text):
	return re.sub(r'\s+', '', text)


def block(source, signature):
	start = source.index(signature)
	brace = source.index('{', start)
	end, depth = brace + 1, 1
	while depth:
		depth += (source[end] == '{') - (source[end] == '}')
		end += 1
	return source[start:end]


def compile_run(tmp, name, code):
	path = Path(tmp) / f'{name}.cpp'
	path.write_text(code)
	for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
		binary = Path(tmp) / f'{name}-{mode}'
		subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter',
			'-Wno-unused-function', '-I', str(ROOT), *flags, str(path), '-o', str(binary)], check=True)
		subprocess.run([str(binary)], check=True)


PACING = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "dynamics/CarTransitionPlayback.h"
using namespace CarTransitionPlayback;
int main()
{
	//the player's own hurry: combat or a fresh activate press, never a rate the caller set
	State player;
	player.Begin(false, true);
	assert(player.Rate() == 1.0f && !player.Update(false, true) && player.Rate() == 1.0f);
	assert(player.Update(false, false) == false && player.Update(false, true) && player.Rate() == kFastRate);
	player.Begin(true, false);
	assert(player.Rate() == kFastRate);
	//an npc's exit plays at the rate its stop set, the player's hurry inputs never reach it
	State npc;
	npc.Begin(false, false);
	npc.Pace(1.5f);
	assert(npc.Rate() == 1.5f && !npc.Update(false, false) && npc.Rate() == 1.5f);
	npc.Pace(1.0f);
	assert(npc.Rate() == 1.0f);
	npc.Pace(NAN);
	assert(npc.paced == 0 && npc.Rate() == 1.0f);
	npc.Pace(-2);
	assert(npc.paced == 0);
	//a new transition forgets the last one's pace
	npc.Pace(1.5f);
	npc.Begin(false, false);
	assert(npc.paced == 0 && npc.Rate() == 1.0f);
	puts("car transition pacing: the player's hurry, a set rate, invalid rates and a fresh transition passed");
	return 0;
}
'''

FIXTURE = r'''
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "drivables/RideStop.h"
using UInt8 = unsigned char;
using UInt32 = unsigned;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct NiNode {};
struct TESObjectREFR { UInt32 refID = 0; };
struct Actor : TESObjectREFR { NiNode* node = nullptr; NiNode* GetRefNiNode() { return node; } };
namespace CarAnim {
	struct Rider { bool active = false, transitions = false, playing = false; float open = 0; };
	bool Active(const Rider& r) { return r.active; }
	bool TransitionAvailable(const Rider& r) { return r.transitions; }
	bool TransitionActive(const Rider& r) { return r.playing; }
	float TransitionDoorOpen(const Rider& r, Actor*) { return r.open; }
	float TransitionBudget(const Rider&) { return 5.0f; }
	const char* DismountClip(const Rider&) { return "get-out.kf"; }
}
namespace CycleAnim {
	struct Rider { bool active = false; };
	bool Active(const Rider& r) { return r.active; }
	const char* DismountClip() { return "cycle-dismount.kf"; }
	float DismountBudget(float rate) { return 1.7f / rate + 2.5f; }
}
namespace Drivables {
	constexpr UInt32 kPassengerCapacity = 3;
	struct Npc { Actor* actor = nullptr; Actor* Resolve() { return actor; } UInt32 RefID() { return 0x31; } };
	struct Bank { UInt32 vehRefID = 0x20; Npc aiNpc; CarAnim::Rider carAnim; CycleAnim::Rider cycleAnim; UInt8 aiDismountStage = 0; RideStop::Plan aiStop; } bank;
	Bank* s_cur = &bank;
#define s_vehRefID (s_cur->vehRefID)
#define s_aiNpc (s_cur->aiNpc)
#define s_carAnim (s_cur->carAnim)
#define s_cycleAnim (s_cur->cycleAnim)
	TESObjectREFR car;
	bool carLoaded = true;
	TESObjectREFR* ResolveVehicleRef(UInt32 id) { return carLoaded && id == car.refID ? &car : nullptr; }
	std::vector<std::string> logs;
	void Log(const char* format, ...)
	{
		char line[512];
		va_list args;
		va_start(args, format);
		vsnprintf(line, sizeof(line), format, args);
		va_end(args);
		logs.push_back(line);
	}
	bool Logged(const char* text)
	{
		for (auto& line : logs)
			if (line.find(text) != std::string::npos) return true;
		return false;
	}
	namespace SeatOccupancy {
		UInt32 seats[kPassengerCapacity] = {};
		std::vector<std::string> reasons;
		std::vector<UInt32> released;
		UInt32 Count(UInt32 vehicle) { unsigned n = 0; for (UInt32 s : seats) n += vehicle == 0x20 && s; return n; }
		UInt32 At(UInt32 vehicle, UInt32 seat) { return vehicle == 0x20 && seat && seat <= kPassengerCapacity ? seats[seat - 1] : 0; }
		UInt32 dead = 0;
		UInt32 Crew(UInt32 vehicle, UInt32 seat) { UInt32 id = At(vehicle, seat); return id == dead ? 0 : id; }
		UInt32 CrewCount(UInt32 vehicle) { unsigned n = 0; for (UInt32 s = 1; s <= kPassengerCapacity; s++) n += Crew(vehicle, s) != 0; return n; }
		bool ReleaseSeat(UInt32 vehicle, UInt32 seat, const char* reason)
		{
			if (!At(vehicle, seat)) return false;
			released.push_back(seats[seat - 1]);
			reasons.push_back(reason);
			seats[seat - 1] = 0;
			return true;
		}
	}
	namespace RideTransition {
		struct State { UInt32 phase = 0; float timer = 0; UInt32 vehicleID = 0; UInt8 doorMask = 1; };
		bool doorPresent = true;
		UInt8 DriverDoor(TESObjectREFR*) { return 1; }
		UInt8 PresentDoors(TESObjectREFR*, UInt8 mask) { return doorPresent ? mask : 0; }
		bool DriverClipAvailable(TESObjectREFR*) { return doorPresent; }
		std::vector<float> poses;
		std::vector<UInt32> masks;
		UInt32 posedVehicle = 0, posedMask = 0;
		void ApplyDoorPose(const State& state, float open) { poses.push_back(open); masks.push_back(state.doorMask); posedVehicle = state.vehicleID; posedMask = state.doorMask; }
	}
	namespace PassengerDoors {
		UInt8 doors[kPassengerCapacity] = {};
		UInt8 SeatDoor(UInt32 vehicle, UInt32 seat) { return vehicle == 0x20 && seat && seat <= kPassengerCapacity ? doors[seat - 1] : 0; }
	}
	namespace Boarding {
		unsigned changes = 0; bool leaving = false;
		void SeatChange(TESObjectREFR*, const NiVector3&, bool out) { ++changes; leaving = out; }
	}
	namespace RideContinuation {
		struct Token { unsigned generation = 0; };
		unsigned generation = 0;
		Token Capture(Actor* = nullptr) { return {generation}; }
		bool Current(const Token& token) { return token.generation == generation; }
	}
	bool ResolveDriverBodySeat(TESObjectREFR*, NiVector3& seat) { seat = {-10, 29, 20}; return true; }
	float dismountSeconds = 3.0f, dismountRate = -1;
	unsigned dismounts = 0;
	bool breaksRide = false, transitionActive = false;
	float BeginSeatedRiderDismount(Actor*, float rate)
	{
		++dismounts;
		dismountRate = rate;
		if (breaksRide) ++RideContinuation::generation;
		return dismountSeconds;
	}
	bool SeatedRiderTransitionActive() { return transitionActive; }
}
'''

TESTS = r'''
using namespace Drivables;
static Actor driver;
static NiNode body;
static void Fresh()
{
	bank = Bank();
	car = TESObjectREFR(); car.refID = 0x20; carLoaded = true;
	driver = Actor(); driver.refID = 0x31; driver.node = &body;
	bank.aiNpc.actor = &driver;
	bank.carAnim.active = bank.carAnim.transitions = true;
	logs.clear();
	for (UInt32& s : SeatOccupancy::seats) s = 0;
	SeatOccupancy::dead = 0;
	SeatOccupancy::reasons.clear(); SeatOccupancy::released.clear();
	RideTransition::doorPresent = true; RideTransition::poses.clear(); RideTransition::masks.clear(); RideTransition::posedVehicle = RideTransition::posedMask = 0;
	for (UInt8& d : PassengerDoors::doors) d = 0;
	Boarding::changes = 0; Boarding::leaving = false;
	dismountSeconds = 3.0f; dismountRate = -1; dismounts = 0; breaksRide = transitionActive = false;
}
static RideStop::Plan Stop(RideStop::Reason reason)
{
	RideStop::Plan plan;
	plan.reason = reason;
	plan.kind = RideStop::Kind::Car;
	return plan;
}
int main()
{
	//passengers get out in seat order, an empty seat skipped, each with a line, the reason in the release
	Fresh(); SeatOccupancy::seats[0] = 0x41; SeatOccupancy::seats[2] = 0x43;
	assert(RideExit::Aboard() == 2);
	RideStop::Plan plan = Stop(RideStop::Reason::Calm);
	plan.seconds = 2.5f; plan.crewClock = 0;
	assert(RideExit::PassengerOut(plan, 1.2f) && SeatOccupancy::released.back() == 0x41 && RideExit::Aboard() == 1);
	assert(Logged("exit: 00000020 passenger 00000041 seat 1 gets out 2.50 s into the stop at 1.2 m/s, 0.00 s after the first, 2 aboard"));
	plan.crewClock = .4f;
	assert(RideExit::PassengerOut(plan, 0) && SeatOccupancy::released.back() == 0x43 && RideExit::Aboard() == 0);
	assert(SeatOccupancy::reasons.back() == "gets out of its stopped ride");
	assert(!RideExit::PassengerOut(plan, 0) && SeatOccupancy::released.size() == 2);
	Fresh(); SeatOccupancy::seats[1] = 0x42;
	plan = Stop(RideStop::Reason::Urgent);
	assert(RideExit::PassengerOut(plan, 0) && SeatOccupancy::reasons.back() == "bails out of its stopping ride");
	//a passenger killed in its seat is not aboard and never takes a turn, it stays seated for the ride's end
	Fresh(); SeatOccupancy::seats[0] = 0x41; SeatOccupancy::seats[1] = 0x42; SeatOccupancy::dead = 0x41;
	assert(RideExit::Aboard() == 1);
	plan = Stop(RideStop::Reason::Calm);
	assert(RideExit::PassengerOut(plan, 0) && SeatOccupancy::released.back() == 0x42);
	assert(RideExit::Aboard() == 0 && !RideExit::PassengerOut(plan, 0) && SeatOccupancy::seats[0] == 0x41);
	//a passenger with a door to swing waits for it to stand open, then gets out, and the door swings shut on its own
	Fresh(); SeatOccupancy::seats[0] = 0x41; PassengerDoors::doors[0] = 2;
	plan = Stop(RideStop::Reason::Calm); plan.seconds = 3;
	assert(!RideExit::PassengerOut(plan, 0) && SeatOccupancy::released.empty() && plan.crewDoorAt[1] == 3);
	assert(Logged("exit: 00000020 passenger 00000041 seat 1 opens door mask 2 3.00 s into the stop"));
	logs.clear();
	plan.seconds = 3 + RideStop::kCrewDoorOpening * .5f;
	assert(!RideExit::PassengerOut(plan, 0) && plan.crewDoorAt[1] == 3 && !Logged("opens door"));
	bank.aiStop = plan;
	RideExit::PresentDoors();
	assert(RideTransition::masks.back() == 2 && std::fabs(RideTransition::poses.back() - .5f) < 1e-4f);
	plan.seconds = 3 + RideStop::kCrewDoorOpening;
	assert(RideExit::PassengerOut(plan, 0) && SeatOccupancy::released.back() == 0x41);
	bank.aiStop = plan;
	RideExit::PresentDoors();
	assert(RideTransition::poses.back() == 1 && RideTransition::masks.back() == 2);
	bank.aiStop.seconds = 3 + RideStop::kCrewDoorOpening + RideStop::kCrewDoorHeld + RideStop::kCrewDoorClosing;
	RideExit::PresentDoors();
	assert(RideTransition::poses.back() == 0 && bank.aiStop.crewDoorAt[1] < 0);
	size_t posed = RideTransition::poses.size();
	RideExit::PresentDoors();
	RideExit::CloseDoors();
	assert(RideTransition::poses.size() == posed);
	//an urgent stop swings it at the clip's hurry
	Fresh(); SeatOccupancy::seats[0] = 0x41; PassengerDoors::doors[0] = 4;
	plan = Stop(RideStop::Reason::Urgent);
	assert(!RideExit::PassengerOut(plan, 0));
	plan.seconds = RideStop::kCrewDoorOpening / RideStop::kUrgentClipRate + 1e-4f;
	assert(RideExit::PassengerOut(plan, 0) && SeatOccupancy::released.back() == 0x41);
	//the next passenger by a door already shutting turns it back from where it stands, never snapping it open
	Fresh(); SeatOccupancy::seats[1] = 0x42; PassengerDoors::doors[1] = 2;
	plan = Stop(RideStop::Reason::Calm);
	plan.crewDoorAt[1] = 0;
	plan.seconds = RideStop::kCrewDoorOpening + RideStop::kCrewDoorHeld + RideStop::kCrewDoorClosing * .25f;
	float before = RideStop::CrewDoorOpen(plan, 1);
	assert(before > 0 && before < 1 && !RideExit::PassengerOut(plan, 0) && SeatOccupancy::released.empty());
	assert(std::fabs(RideStop::CrewDoorOpen(plan, 1) - before) < 1e-4f && !Logged("opens door"));
	plan.seconds += RideStop::kCrewDoorOpening;
	assert(RideExit::PassengerOut(plan, 0) && SeatOccupancy::released.back() == 0x42);
	//a passenger by the driver's door shares the driver's pose, the wider of the two
	Fresh(); bank.aiDismountStage = RideStop::kClip; bank.carAnim.playing = true; bank.carAnim.open = .3f;
	bank.aiStop.seconds = RideStop::kCrewDoorOpening; bank.aiStop.crewDoorAt[0] = 0;
	RideExit::PresentDoors();
	assert(RideTransition::poses.size() == 1 && RideTransition::masks.back() == 1 && RideTransition::poses.back() == 1);
	assert(bank.aiStop.doorOpen == .3f);
	bank.aiStop.crewDoorAt[0] = -1;
	RideExit::PresentDoors();
	assert(RideTransition::poses.size() == 2 && RideTransition::poses.back() == .3f);
	//the ride's end shuts a passenger door mid swing together with the driver's
	Fresh(); bank.aiStop.doorOpen = .5f; bank.aiStop.crewDoorAt[3] = 0; bank.aiStop.seconds = .2f;
	RideExit::CloseDoors();
	assert(RideTransition::poses.size() == 1 && RideTransition::poses.back() == 0 && RideTransition::masks.back() == (1 | 8));
	assert(bank.aiStop.crewDoorAt[3] < 0 && bank.aiStop.doorOpen == 0);

	//every missing piece leaves the instant step out and says why, nothing is played or rocked
	struct { void (*setup)(); const char* why; } refusals[] = {
		{[]() { bank.aiNpc.actor = nullptr; }, "no rider to animate"},
		{[]() { carLoaded = false; }, "its vehicle is gone"},
		{[]() { driver.node = nullptr; }, "the rider has no 3d"},
		{[]() { bank.carAnim.active = false; }, "no driver pack on this ride"},
		{[]() { bank.carAnim.transitions = false; }, "its driver pack has no get-out clip"},
		{[]() { RideTransition::doorPresent = false; }, "its driver's door is missing"},
		{[]() { dismountSeconds = 0; }, "its driver pack refused the clip"},
	};
	for (auto& r : refusals) {
		Fresh(); r.setup();
		assert(RideExit::BeginDriverClip(Stop(RideStop::Reason::Urgent)) == 0);
		assert(Logged("exit: 00000020 rider 00000031 steps out at once") && Logged(r.why));
		assert(Boarding::changes == 0);
	}
	//a rider whose clip start ended the ride gets nothing back
	Fresh(); breaksRide = true;
	assert(RideExit::BeginDriverClip(Stop(RideStop::Reason::Calm)) == 0 && dismounts == 1 && Boarding::changes == 0);

	//the car clip plays at the stop's rate, the seat rocks as the driver leaves, the stop waits the pack's budget
	Fresh();
	assert(RideExit::BeginDriverClip(Stop(RideStop::Reason::Urgent)) == 5.0f && dismountRate == RideStop::kUrgentClipRate);
	assert(Boarding::changes == 1 && Boarding::leaving);
	assert(Logged("exit: 00000020 rider 00000031 plays get-out.kf at 1.50x (urgent), door mask 1"));
	Fresh();
	assert(RideExit::BeginDriverClip(Stop(RideStop::Reason::Calm)) == 5.0f && dismountRate == RideStop::kCalmClipRate);
	assert(Logged("plays get-out.kf at 1.00x (calm)"));
	//a cyclist swings off whatever the car pack says, no door to need
	Fresh(); bank.cycleAnim.active = true; bank.carAnim.active = false; RideTransition::doorPresent = false;
	float budget = RideExit::BeginDriverClip(Stop(RideStop::Reason::Urgent));
	assert(dismountRate == RideStop::kUrgentClipRate && std::fabs(budget - (1.7f / 1.5f + 2.5f)) < 1e-5f);
	assert(Logged("plays cycle-dismount.kf at 1.50x (urgent), door mask 0"));
	Fresh(); transitionActive = true;
	assert(RideExit::DriverClipPlaying());

	//the driver's door follows the clip while it plays, then shuts once when the ride ends
	Fresh(); bank.aiDismountStage = RideStop::kPullingUp; bank.carAnim.playing = true; bank.carAnim.open = .6f;
	RideExit::PresentDoors();
	assert(RideTransition::poses.empty());
	bank.aiDismountStage = RideStop::kClip;
	RideExit::PresentDoors();
	assert(RideTransition::poses.size() == 1 && RideTransition::poses.back() == .6f && bank.aiStop.doorOpen == .6f);
	assert(RideTransition::posedVehicle == 0x20 && RideTransition::posedMask == 1);
	bank.carAnim.open = 0;
	RideExit::PresentDoors();
	assert(RideTransition::poses.size() == 2 && RideTransition::poses.back() == 0 && bank.aiStop.doorOpen == 0);
	RideExit::PresentDoors();
	assert(RideTransition::poses.size() == 2);
	RideExit::CloseDoors();
	assert(RideTransition::poses.size() == 2);
	//a clip cut short leaves the door open, the ride's end shuts it
	bank.carAnim.open = .9f;
	RideExit::PresentDoors();
	bank.carAnim.playing = false;
	RideExit::PresentDoors();
	assert(RideTransition::poses.back() == .9f);
	RideExit::CloseDoors();
	assert(RideTransition::poses.back() == 0 && bank.aiStop.doorOpen == 0);
	RideExit::CloseDoors();
	assert(RideTransition::poses.size() == 4);
	//a ride whose clip never opened a door is never posed
	Fresh(); bank.aiDismountStage = RideStop::kClip; bank.carAnim.playing = true;
	RideExit::PresentDoors();
	RideExit::CloseDoors();
	assert(RideTransition::poses.empty());
	puts("ride exit: passengers in seat order, every refusal logged, clip rates by reason, the cycle clip and the door passed");
	return 0;
}
'''


def runtime(tmp):
	source = read('drivables/RideExit.cpp')
	body = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
	assert body.count('namespace Drivables::RideExit {') == 1
	compile_run(tmp, 'exit', FIXTURE + body + TESTS)
	compile_run(tmp, 'pacing', PACING)


def wiring():
	#the stop hands a vehicle's rider and crew to the exit, a mount keeps its own clip
	stop = squash(read('drivables/RideStopRuntime.cpp'))
	clip = squash(block(read('drivables/RideStopRuntime.cpp'), 'static float BeginExitClip(uint32_t index, const RideStop::Plan& plan)'))
	assert 'if(s_cfg.livingMount)returnHorseMount::AiBeginDismountClip(index,s_cur->aiMountRight);returnRideExit::BeginDriverClip(plan);' in clip
	assert 'returns_cfg.livingMount?HorseMount::AiDismountClipActive(index):RideExit::DriverClipPlaying();' in stop
	assert 'RideStop::DriverDue(plan,RideExit::Aboard(),RideStop::TimedOut(plan,timer))' in stop
	assert 'boolout=RideExit::PassengerOut(plan,speed);if(!s_cur->driving||s_vehRefID!=ride||s_cur->aiDismountStage!=RideStop::kPullingUp)returnfalse;' in stop
	#a passenger's door is the seat's own side, chosen once for the npc and the companion alike
	doors = squash(read('drivables/PassengerDoors.cpp'))
	assert '!SeatOccupancy::Inspect(vehicleID,seat-1,info)||info.enclosed' in doors
	assert '!config->animatedDoors||config->passengerSeats[seat-1].doorNode[0]' in doors
	assert 'DoorAnimation::SeatDoor(*profile,info.seatX,info.seatY)' in doors and 'returnRideTransition::PresentDoors(vehicle,(UInt8)door);' in doors
	exit = squash(read('drivables/RideExit.cpp'))
	assert 'constfloatrate=RideStop::ClipRate(plan.reason);' in exit and 'floatseconds=BeginSeatedRiderDismount(rider,rate);' in exit

	#the npc rider takes the player's own dismount, the player's call is unchanged
	rider = read('drivables/RiderAnim.cpp')
	dismount = squash(block(rider, 'float BeginSeatedRiderDismount(Actor* rider, float rate)'))
	assert 'if(IsPlayerRider(rider)&&CycleAnim::Active())returnCycleAnim::BeginDismount((PlayerCharacter*)rider,s_dynamics.forward);' in dismount
	assert 'if(!IsPlayerRider(rider)&&CycleAnim::Active(s_cycleAnim))returnCycleAnim::BeginDismount(s_cycleAnim,rider,s_dynamics.forward,rate);' in dismount
	assert dismount.endswith('returnCarAnim::BeginDismount(s_carAnim,rider,rate);}')
	active = squash(block(rider, 'bool SeatedRiderTransitionActive()'))
	assert '(s_cur==&s_playerSession?CycleAnim::TransitionActive():CycleAnim::TransitionActive(s_cycleAnim))' in active
	assert 'floatBeginSeatedRiderDismount(Actor*rider,floatrate=0);' in squash(read('drivables/DriverTransitionApi.h'))
	transition = squash(read('drivables/RideTransition.cpp'))
	assert 'floatseconds=BeginSeatedRiderDismount(pc);' in transition
	for site in ('CycleMountPose::SeatWeight(actor)', 'CycleMountPose::HandWeight(actor'):
		assert site not in rider, site

	#every npc driver binds its vehicle's transition pack, a pack it cannot load still leaves it its driver pack
	car = read('drivables/CarAnim.cpp')
	profile = squash(block(car, 'bool BeginProfile(Rider& r, Actor* actor, TESIdleForm* source,'))
	assert 'if(config.transitionPack[0]){' in profile and 'elseif(!config.qualifiedForms&&!config.driverPack[0])' in profile
	assert profile.count('if(player)returnfalse;') == 1 and profile.count('if(config.transitionPack[0]&&player)returnfalse;') == 1
	assert 'if(animateMount&&TransitionAvailable(r))ArmTransition(r,actor,kTransitionMount);' in profile
	#only the player hurries a clip by fighting or pressing activate
	arm = squash(block(car, 'static void ArmTransition(Rider& r, Actor* actor, UInt8 transition)'))
	assert 'boolplayer=pc&&actor==(Actor*)pc;' in arm
	assert 'r.transitionPlayback.Begin(player&&pc->pcInCombat,player&&Drivables::RideControls::ControlHeld(' in arm
	update = squash(block(car, 'static void UpdateTransition(Rider& r, Actor* actor, AnimData* animData, float dt)'))
	assert 'boolcombat=player&&pc->pcInCombat;' in update and 'r.transitionPlayback.Update(combat,player&&' in update
	assert '&&TransitionRate(r)>1.0f&&CarTransitionPlayback::ReachedEnd(' in update
	begin = squash(block(car, 'float BeginDismount(Rider& r, Actor* actor, float rate)'))
	assert 'ArmTransition(r,actor,kTransitionDismount);r.transitionPlayback.Pace(rate);' in begin

	#the cycle dismount is the rider's own machine, the player's wrapper hands it the player's
	cycle = read('drivables/CycleAnim.cpp')
	assert 'floatBeginDismount(PlayerCharacter*pc,floatspeedMS){returnBeginDismount(s_player,(Actor*)pc,speedMS);}' in squash(cycle)
	cycleBegin = squash(block(cycle, 'float BeginDismount(Rider& r, Actor* actor, float speedMS, float rate)'))
	assert 'TransitionActive(r)' in cycleBegin and 'r.rate=std::isfinite(rate)&&rate>0?rate:0;' in cycleBegin
	assert 'PaceDismount(r,animData,!r.transition.done);' in squash(block(cycle, 'void Update(Rider& r, Actor* actor, const Signals& in, float dt)'))
	end = squash(block(cycle, 'void End(Rider& r, Actor* actor)'))
	assert end.index('PaceDismount(r,animData,false);') < end.index('Clear(r.machine);')
	pace = squash(block(cycle, 'static void PaceDismount(Rider& r, AnimData* data, bool playing)'))
	assert 'if(!(r.rate>0)' in pace and 'sequence->frequency=playing?r.rate:1.0f;' in pace
	pose = squash(read('drivables/CycleMountPose.cpp'))
	assert 'if(rider&&rider->cyclePack)returnCycleAnim::Active(*rider->cyclePack)?&CycleAnim::Transition(*rider->cyclePack):nullptr;' in pose

	#the door follows an npc's clip after animation even when seatedRiderActive is false, the ride's end shuts it before the parked pose is taken
	camera = squash(read('drivables/DriveCamera.cpp'))
	assert 'if(!s_aiSessions[i].driving)continue;BankScopeai(&s_aiSessions[i]);if(s_aiSessions[i].seatedRiderActive){' in camera
	assert 'elseif(ApplySeatedRiderVisual(aiDriver))ApplyDriverFootrestPose(aiDriver);}}RideExit::PresentDoors();}' in camera
	core = read('Drivables.cpp')
	stopping = squash(block(core, 'static void StopDriving(bool placeAtVehicle, bool audioFade, bool deferPlayerHandoff,'))
	assert stopping.index('Boarding::Restore();if(!playerSession)RideExit::CloseDoors();') < stopping.index('ParkedPoseBeginCapture(')
	release = squash(block(core, 'static void AiNpcEnd(bool restoreWeapon)'))
	assert 'AiRideEnd::Place(npc,vehicle,s_cfg,s_prevPos,s_heading,s_cur->aiMountRight,s_cur->aiStop.clipSeconds>0);' in release
	place = squash(read('drivables/AiRideEnd.cpp'))
	assert ':exitClip&&RideTransition::StandingPoint(vehicle,stand,standYaw));' in place

	#a package that ends a vehicle's ride pulls it up like every other end, one that cannot pull up parks where it is
	intent = squash(read('drivables/RideIntent.cpp'))
	assert 'if(!config.livingMount||HorseMount::AiActive(driver.bankIndex))return{PullUp,npc->refID,intent.arrived};' in intent
	brain = squash(block(core, 'static void AiBrainFrame(TESObjectREFR* veh, float dt)\n\t{'))
	assert 'if(result.disposition==RideIntent::PullUp&&RideStopRuntime::Begin(RideStop::Reason::Calm)){s_cur->aiStop.parks=true;' in brain
	assert 'elseif(result.disposition!=RideIntent::Unchanged){' in brain
	assert 'if(result.disposition==RideIntent::PullUp)RiderBrain::NoteParked(result.driverID,veh->refID);' in brain
	ending = squash(block(core, 'static bool EndAiVehicleStop(float dt)'))
	assert ending.index('if(s_cur->aiStop.parks)if(Actor*npc=s_aiNpc.Resolve())RiderBrain::NoteParked(npc->refID,s_vehRefID);') < ending.index('StopAiRide();')

	#one passenger at a time out of a live ride, nobody new seated while it stops
	seats = squash(block(read('drivables/SeatOccupancy.cpp'), 'bool ReleaseSeat(UInt32 vehicleID, UInt32 seat, const char* reason)'))
	assert 'ReleasePassenger(state,true,true,reason);returntrue;' in seats and 'state.vehicleRefID!=vehicleID' in seats
	crews = squash(read('drivables/RideCrews.cpp'))
	assert 'boolstopping=bank&&bank->aiDismountStage;if(RideCrewsPolicy::SpawnDue(!stopping,' in crews

	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	for name in ('drivables\\RideExit.cpp', 'drivables\\RideExit.h', 'drivables\\PassengerDoors.cpp', 'drivables\\PassengerDoors.h'):
		assert name in project, name


def main():
	with tempfile.TemporaryDirectory(prefix='ride-exit-') as tmp:
		runtime(tmp)
	wiring()
	print('ride exit: runtime, pacing and wiring passed')


if __name__ == '__main__':
	main()
