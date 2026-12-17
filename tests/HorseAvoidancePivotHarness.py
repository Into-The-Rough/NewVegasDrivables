"""Replay pedestrian avoidance through the production reins and paired-turn routing."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
navigation = (root / 'drivables/RideNavigation.cpp').read_text()
start = navigation.index('FormationFollow::Command followCommand =')
avoidance = navigation[start:navigation.index('cmd.throttle = followCommand.throttle;', start)]
start = navigation.index('bool patrolHeld =')
road_avoidance = navigation[start:navigation.index('if (!state.chaseTargetID && (!state.following || column)', start)]
road_avoidance += 'RoadGate::Apply(&gate, a); if (roadPeople) state.formation=gate.next;\n'
start = navigation.index('struct RoadGate {')
road_gate = navigation[start:navigation.index('\n\tDriveActions Controls(', start)]
mount = (root / 'drivables/HorseMount.cpp').read_text()
start = mount.index('float pivot = std::isfinite(signals.pivot)')
routing = mount[start:mount.index('bool action = UpdateAction(', start)]
start = navigation.index('const bool actionHolds =')
action_holds = navigation[start:navigation.index('\n', start)]
start = navigation.index('RiderJourneys::Controls(veh, config, motion.heading, motion.measuredSpeed, dt, ')
start = navigation.index(' dt, ', start) + len(' dt, ')
journey_hold = navigation[start:navigation.index(',', start)]
core = (root / 'Drivables.cpp').read_text()
start = core.index('if (actionLocked && !actionCoasts) command = LivingMount::Input();')
restrain = core[start:core.index('MountTemperament::PollHealth(', start)]

fixture = r'''
#include "dynamics/FormationPeople.h"
#include "drivables/AiMountReins.h"
#include "drivables/HorseAction.h"
#include "dynamics/RoadSectionFollow.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using UInt8 = unsigned char;
using UInt32 = unsigned;
using DriveActions = FormationFollow::Command;
constexpr unsigned kPivotLeft = 6, kPivotRight = 7, kActionCount = 10;
struct Rider {
	HorseAction::State action;
	bool player = false, actionStopping = false, pendingGrounded = false;
	unsigned pendingAction = kActionCount, starts = 0, stops = 0;
	float pivotRate = 0, stopSeconds = 0;
};
struct Signals {
	float pivot = 0;
	bool locomotionRequested = false, soloBusy = false, grounded = true;
	bool airborne = false, canRear = true, controllerValid = true;
};
void BeginActionStop(Rider& r, const char*) { r.actionStopping = true; ++r.stops; }
bool StartAction(Rider& r, void*, void*, unsigned action, bool grounded)
{
	HorseAction::Spec spec{10, 0, 1, true, true, true, false, 0, true};
	if (!HorseAction::Start(r.action, action, spec, grounded)) return false;
	++r.starts;
	return true;
}
void Route(Rider& r, const Signals& signals)
{
	void* rider = nullptr;
	void* horse = nullptr;
	struct {bool Current() const {return true;}} continuation;
ROUTING
}
namespace HorseMount {
	bool coasts = true;
	bool AiActionCoasts(unsigned) { return coasts; }
}
struct Config { bool livingMount = true; };
struct Vehicle { unsigned refID = 42; struct {float x = 0, y = 0;} position; };
struct Motion { float heading, measuredSpeed; };
struct State {
	FormationFollow::State formation;
	FormationPeople::Clearance people;
	float peopleTimer = 0;
	unsigned peopleVehicle = 0;
	unsigned chaseTargetID = 0;
	bool following = false;
};
struct Tuning {};
float CruiseMS(const State&, const Config&, Tuning) { return 4.8f; }
float PlanningBraking(const Config&) { return 2.2f; }
float EffectiveDynamicsFrontDistance(const Config&) { return 130; }
float EffectiveDynamicsRearDistance(const Config&) { return 110; }
float EffectiveDynamicsHalfTrack(const Config&, float) { return 60; }
namespace RideContinuation {bool Current(unsigned){return true;}}
namespace PatrolRoads {unsigned Serial(unsigned){return 1;}bool Piloted(unsigned){return false;}}
ROAD_GATE
namespace WanderPeople {
	FormationPeople::Clearance observed;
	unsigned queries = 0;
	bool geometry = false;
	float personX = 0, personY = 0, radius = 35;
	void Following(FormationPeople::Clearance& out, Vehicle* vehicle, float heading, float nose, float tail, float width)
	{
		out = observed;
		if (geometry) {
			out = {};
			float dx = personX - vehicle->position.x, dy = personY - vehicle->position.y;
			float s = std::sin(heading), c = std::cos(heading);
			FormationPeople::Fold(out, dx * s + dy * c, dx * c - dy * s, radius, nose, tail, width);
		}
		++queries;
	}
}
float destination = 700;
FormationFollow::Command Navigate(State& state, Vehicle* veh, Motion motion,
	bool held, bool actionActive, float dt)
{
	Config config;
	Tuning globalTuning;
	unsigned index = 0;
	FormationFollow::Target target{0, destination, 0, 0, true};
	FormationFollow::Feelers feelers;
	FormationFollow::Tuning tuning;
ACTION_HOLDS
AVOIDANCE
	return followCommand;
}
FormationFollow::Command RoadNavigate(State& state, Vehicle* veh, Motion motion,
	bool held, bool actionActive, float dt)
{
	Config config;
	unsigned index = 0;
	unsigned column = 0, continuation = 0;
	FormationFollow::Command a;
ACTION_HOLDS
	bool stopped=held || actionHolds;
	a.throttle = stopped ? 0 : 1;
	a.brake = stopped ? 1 : 0;
	a.pace = stopped ? 0 : 4.8f;
	a.steer = .05f;
ROAD_AVOIDANCE
	return a;
}
//a trip ride's road follower, held where something stands close ahead in every lane, turning onto its road where it stands
RoadSectionFollow::Route journeyRoad;
FormationFollow::Command JourneyNavigate(RoadSectionFollow::State& state, Vehicle* veh, Motion motion,
	bool held, bool actionActive, float dt)
{
	unsigned index = 0;
ACTION_HOLDS
	RoadSectionFollow::Input in;
	in.pose = {{veh->position.x, veh->position.y, 0}, motion.heading};
	in.speed = motion.measuredSpeed;
	in.dt = dt;
	in.cruise = 4.8f;
	in.halfWidth = 40;
	in.wheelbase = 164;
	in.turn = ReinLaw::Mount(true, 75, .5f);
	in.held = JOURNEY_HOLD;
	RoadSectionFollow::Probes probes;
	for (auto& lane : probes.lanes) lane = {true, true, 40, 1e9f};
	auto command = RoadSectionFollow::Step(state, RoadSectionFollow::Plan(journeyRoad, state, in), in, probes);
	return {command.throttle, command.brake, command.reverse, command.steer, command.pace};
}
int main()
{
	const LivingMount::Params params{708.75f, 91.875f, 156.1875f, 75, 216.7685f, 140,
		708.75f, 620, 336, 260, 84.375f, .8f, .5f, .65f, 507.2f, 420};
	for (float dt : {1.f / 30, 1.f / 75, 1.f / 144}) {
		for (float fade : {.12f, .667f}) {
			Rider rider;
			Vehicle vehicle;
			State navigation;
			LivingMount::State horse{};
			unsigned firstStarts = 0;
			unsigned queries = WanderPeople::queries;
			for (float time = 0; time < 10; time += dt) {
				WanderPeople::observed = {};
				if (time < 2) WanderPeople::observed = {0, FormationPeople::kClear, 1, .25f};
				bool actionLocked = HorseAction::Active(rider.action);
				bool actionCoasts = actionLocked;
				auto drive = Navigate(navigation, &vehicle, {horse.heading, horse.speed / 70}, false, actionLocked, dt);
				auto command = AiMountReins::Reins({drive.throttle, drive.reverse, drive.brake,
					drive.steer, 4.8f, false, drive.pace});
RESTRAIN
				auto motion = LivingMount::Step(horse, params, command, 91.875f, dt);
				vehicle.position.x += motion.worldX * dt;
				vehicle.position.y += motion.worldY * dt;
				Route(rider, {motion.pivot});
				if (rider.actionStopping) {
					rider.stopSeconds += dt;
					if (rider.stopSeconds >= fade) {
						rider.action = {};
						rider.actionStopping = false;
						rider.stopSeconds = 0;
					}
				}
				if (time < 2) firstStarts = rider.starts;
			}
			std::printf("%.0f fps fade %.3f: blocked turn starts %u, progress %.1f\n",
				1 / dt, fade, firstStarts, vehicle.position.y);
			std::fflush(stdout);
			assert(firstStarts == 1);
			assert(vehicle.position.y > 330);
			assert(navigation.formation.recoveries == 0);
			assert(WanderPeople::queries - queries <= 101);
		}
	}
	//a trip horse turning where it stands keeps one pivot until it faces its road
	for (unsigned i = 0; i < 24; ++i) journeyRoad.nodes.push_back({{0, i * 150.0f - 300, 0}, 180, 100, 5, true});
	assert(!RoadSectionFollow::Prepare(journeyRoad));
	for (float dt : {1.f / 30, 1.f / 75, 1.f / 144}) {
		for (float fade : {.12f, .667f}) {
			for (float facing : {.9f, -1.4f, 2.4f}) {
				Rider rider;
				Vehicle vehicle;
				RoadSectionFollow::State road;
				road.progress = road.progressAnchor = 300;
				LivingMount::State horse{};
				horse.heading = facing;
				float faced = -1;
				for (float time = 0; time < 8; time += dt) {
					bool actionLocked = HorseAction::Active(rider.action);
					bool actionCoasts = actionLocked;
					auto drive = JourneyNavigate(road, &vehicle, {horse.heading, horse.speed / 70}, false, actionLocked, dt);
					auto command = AiMountReins::Reins({drive.throttle, drive.reverse, drive.brake, drive.steer, 4.8f, false, drive.pace});
RESTRAIN
					auto motion = LivingMount::Step(horse, params, command, 91.875f, dt);
					vehicle.position.x += motion.worldX * dt;
					vehicle.position.y += motion.worldY * dt;
					Route(rider, {motion.pivot});
					if (rider.actionStopping) {
						rider.stopSeconds += dt;
						if (rider.stopSeconds >= fade) {
							rider.action = {};
							rider.actionStopping = false;
							rider.stopSeconds = 0;
						}
					}
					if (faced < 0 && std::fabs(std::remainder(horse.heading, 6.2831853f)) < .15f) faced = time;
				}
				std::printf("%.0f fps fade %.3f: trip horse facing %.1f turns where it stands, starts %u, faces its road at %.2f s\n",
					1 / dt, fade, facing, rider.starts, faced);
				std::fflush(stdout);
				assert(rider.starts == 1 && faced >= 0 && faced < 4);
				assert(std::hypot(vehicle.position.x, vehicle.position.y) < 1);
			}
		}
	}
	for (auto navigate : {Navigate, RoadNavigate}) {
		for (bool held : {false, true}) {
			State state;
			Vehicle vehicle;
			HorseMount::coasts = false;
			unsigned queries = WanderPeople::queries;
			navigate(state, &vehicle, {}, held, true, .016f);
			assert(WanderPeople::queries == queries);
		}
		HorseMount::coasts = true;
		State state;
		Vehicle vehicle;
		unsigned queries = WanderPeople::queries;
		navigate(state, &vehicle, {}, true, true, .016f);
		assert(WanderPeople::queries == queries);
		WanderPeople::observed = {0, FormationPeople::kClear, 1, .25f};
		state.formation.passTime = FormationPeople::kPassTime;
		state.formation.passSide = -1;
		for (unsigned i = 0; i < 150; ++i) {
			auto command = navigate(state, &vehicle, {}, false, true, 1.f / 75);
			assert(command.steer < -.5f);
		}
		assert(WanderPeople::queries > queries && WanderPeople::queries - queries <= 21);
		WanderPeople::observed = {};
		auto clear = navigate(state, &vehicle, {}, false, true, .1f);
		assert(clear.steer == 0);
		state = {};
		state.formation.passTime = FormationPeople::kPassTime;
		state.formation.passSide = -1;
		WanderPeople::observed = {0, 0, 0, 0};
		bool yielded = false;
		for (float time = 0; time < FormationPeople::kPassTurnTime + .1f; time += 1.f / 75) {
			auto boxed = navigate(state, &vehicle, {}, false, true, 1.f / 75);
			assert(boxed.throttle == 0 && boxed.reverse == 0 && boxed.brake == 1);
			if (boxed.steer == 0) yielded = true;
		}
		assert(yielded);
	}
	//a person beside the horse blocks its standing turn
	WanderPeople::geometry = true;
	for (auto navigate : {Navigate, RoadNavigate}) {
		for (float dt : {1.f / 30, 1.f / 75, 1.f / 144}) {
			for (bool turning : {false, true}) {
				Rider rider;
				Vehicle vehicle;
				State navigation;
				LivingMount::State horse{};
				WanderPeople::personX = 140;
				WanderPeople::personY = 0;
				WanderPeople::radius = 35;
				if (turning) {
					Route(rider, {-.5f});
					horse.yawRate = -params.pivotRateDegrees * .5f;
					navigation.formation.passTime = FormationPeople::kPassTime;
					navigation.formation.passSide = -1;
				}
				unsigned before = rider.starts;
				for (float time = 0; time < 10; time += dt) {
					bool actionLocked = HorseAction::Active(rider.action);
					bool actionCoasts = actionLocked;
					auto drive = navigate(navigation, &vehicle, {horse.heading, horse.speed / 70}, false, actionLocked, dt);
					assert(drive.throttle == 0 && drive.reverse == 0 && drive.brake == 1 && drive.steer == 0 && drive.pace == 0);
					auto command = AiMountReins::Reins({drive.throttle, drive.reverse, drive.brake, drive.steer, 4.8f, false, drive.pace});
RESTRAIN
					auto motion = LivingMount::Step(horse, params, command, 91.875f, dt);
					vehicle.position.x += motion.worldX * dt;
					vehicle.position.y += motion.worldY * dt;
					Route(rider, {motion.pivot});
					if (rider.actionStopping) {
						rider.stopSeconds += dt;
						if (rider.stopSeconds >= .667f) {
							rider.action = {};
							rider.actionStopping = false;
							rider.stopSeconds = 0;
						}
					}
					assert(rider.starts == before && navigation.formation.recoveries == 0);
				}
				assert(!HorseAction::Active(rider.action) && horse.yawRate == 0 && horse.speed == 0);
				assert(vehicle.position.x == 0 && vehicle.position.y == 0);
				WanderPeople::personX = 1000;
				for (float time = 0; time < 3; time += dt) {
					auto drive = navigate(navigation, &vehicle, {horse.heading, horse.speed / 70}, false, false, dt);
					auto command = AiMountReins::Reins({drive.throttle, drive.reverse, drive.brake, drive.steer, 4.8f, false, drive.pace});
					auto motion = LivingMount::Step(horse, params, command, 91.875f, dt);
					vehicle.position.x += motion.worldX * dt;
					vehicle.position.y += motion.worldY * dt;
				}
				assert(vehicle.position.y > 200);
			}
		}
	}
	//a person who stays beside the horse is waited on for its patience, then walked straight past untouched
	for (auto navigate : {Navigate, RoadNavigate}) {
		for (float dt : {1.f / 30, 1.f / 144}) {
			Rider rider;
			Vehicle vehicle;
			State navigation;
			LivingMount::State horse{};
			WanderPeople::personX = 140;
			WanderPeople::personY = 0;
			WanderPeople::radius = 35;
			float stood = 0, minimumGap = 1e9f;
			for (float time = 0; time < FormationPeople::kBoxedPatience + 10; time += dt) {
				bool actionLocked = HorseAction::Active(rider.action);
				bool actionCoasts = actionLocked;
				auto drive = navigate(navigation, &vehicle, {horse.heading, horse.speed / 70}, false, actionLocked, dt);
				auto command = AiMountReins::Reins({drive.throttle, drive.reverse, drive.brake, drive.steer, 4.8f, false, drive.pace});
RESTRAIN
				auto motion = LivingMount::Step(horse, params, command, 91.875f, dt);
				vehicle.position.x += motion.worldX * dt;
				vehicle.position.y += motion.worldY * dt;
				Route(rider, {motion.pivot});
				if (rider.actionStopping) {
					rider.stopSeconds += dt;
					if (rider.stopSeconds >= .667f) {
						rider.action = {};
						rider.actionStopping = false;
						rider.stopSeconds = 0;
					}
				}
				if (vehicle.position.y < 1) stood += dt;
				float dx = 140 - vehicle.position.x, dy = -vehicle.position.y;
				float s = std::sin(horse.heading), c = std::cos(horse.heading);
				float along = dx * s + dy * c, across = dx * c - dy * s;
				float longitudinal = std::fmax(0.f, along > 0 ? along - 130 : -along - 110);
				float lateral = std::fmax(0.f, std::fabs(across) - 60);
				minimumGap = std::fmin(minimumGap, std::hypot(longitudinal, lateral) - 35);
			}
			std::printf("person staying beside %.0f fps: stood %.1f s, gap %.1f, progress %.1f\n", 1 / dt, stood, minimumGap, vehicle.position.y);
			std::fflush(stdout);
			assert(stood > 10 && minimumGap > 0 && vehicle.position.y > 200 && navigation.formation.recoveries == 0);
		}
	}
	destination = 1500;
	for (float dt : {1.f / 30, 1.f / 75, 1.f / 144}) {
		for (float fade : {.12f, .667f}) {
			unsigned mostStarts = 0;
			float leastGap = 1e9f, leastProgress = 1e9f;
			for (float radius : {35.f, 100.f, 150.f}) {
				for (float x : {-120.f, -20.f, 0.f, 20.f, 120.f}) {
					for (float y : {350.f, 500.f}) {
						Rider rider;
						Vehicle vehicle;
						State navigation;
						LivingMount::State horse{};
						WanderPeople::personX = x;
						WanderPeople::personY = y;
						WanderPeople::radius = radius;
						float minimumGap = 1e9f;
						for (float time = 0; time < 30 && vehicle.position.y < 1000; time += dt) {
							bool actionLocked = HorseAction::Active(rider.action);
							bool actionCoasts = actionLocked;
							auto drive = Navigate(navigation, &vehicle, {horse.heading, horse.speed / 70}, false, actionLocked, dt);
							auto command = AiMountReins::Reins({drive.throttle, drive.reverse, drive.brake,
								drive.steer, 4.8f, false, drive.pace});
RESTRAIN
							auto motion = LivingMount::Step(horse, params, command, 91.875f, dt);
							vehicle.position.x += motion.worldX * dt;
							vehicle.position.y += motion.worldY * dt;
							Route(rider, {motion.pivot});
							if (rider.actionStopping) {
								rider.stopSeconds += dt;
								if (rider.stopSeconds >= fade) {
									rider.action = {};
									rider.actionStopping = false;
									rider.stopSeconds = 0;
								}
							}
							float dx = x - vehicle.position.x, dy = y - vehicle.position.y;
							float s = std::sin(horse.heading), c = std::cos(horse.heading);
							float along = dx * s + dy * c, across = dx * c - dy * s;
							float longitudinal = std::fmax(0.f, along > 0 ? along - 130 : -along - 110);
							float lateral = std::fmax(0.f, std::fabs(across) - 60);
							minimumGap = std::fmin(minimumGap, std::hypot(longitudinal, lateral) - radius);
						}
						if (vehicle.position.y < 1000 || minimumGap <= 0 || rider.starts > 4)
							std::printf("FAIL %.0f fps fade %.3f person %.0f/%.0f radius %.0f: starts %u progress %.1f gap %.1f\n",
								1 / dt, fade, x, y, radius, rider.starts, vehicle.position.y, minimumGap);
						std::fflush(stdout);
						assert(vehicle.position.y >= 1000 && minimumGap > 0 && rider.starts <= 4);
						assert(navigation.formation.recoveries == 0);
						mostStarts = std::max(mostStarts, rider.starts);
						leastGap = std::fmin(leastGap, minimumGap);
						leastProgress = std::fmin(leastProgress, vehicle.position.y);
					}
				}
			}
			std::printf("stationary people %.0f fps fade %.3f: starts <= %u, gap >= %.1f, progress >= %.1f\n",
				1 / dt, fade, mostStarts, leastGap, leastProgress);
		}
	}
	std::puts("PASS avoidance survives paired turns, releases to travel, and respects seat and non-coasting holds");
}
'''.replace('JOURNEY_HOLD', journey_hold).replace('ACTION_HOLDS', action_holds).replace('ROUTING', routing).replace('ROAD_GATE', road_gate).replace('ROAD_AVOIDANCE', road_avoidance).replace('AVOIDANCE', avoidance).replace('RESTRAIN', restrain)

with tempfile.TemporaryDirectory(prefix='horse-avoidance-') as directory:
    source = Path(directory) / 'replay.cpp'
    source.write_text(fixture)
    for mode, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
        binary = Path(directory) / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
