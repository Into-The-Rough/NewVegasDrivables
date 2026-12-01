"""AI ride stops: the pure rules (the kind each profile is, the style each reason, speed, nerve and obstacle chooses and
why, deadlines, the controls of each style, the stages), the runtime pull up run against stub banks (a confident car
slides, a crowded or towing one brakes, an aircraft ends where it is, an overturned car is cut short, a horse reins in
and plays its clip, a calm car coasts), and the wiring: every pull up begins through one place, the traffic reasons,
the car frame's order and a vehicle's end matching the stop it replaces."""
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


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


def compile_run(tmp, name, sources):
	for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
		binary = Path(tmp) / f'{name}-{mode}'
		subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter',
			'-Wno-unused-function', '-I', str(ROOT), *flags, *map(str, sources), '-o', str(binary)], check=True)
		subprocess.run([str(binary)], check=True)


RUNTIME_FIXTURE = r'''
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "drivables/RideStop.h"
#include "drivables/RideStopRuntime.h"
using UInt32 = unsigned;
using UInt8 = unsigned char;
enum { kFormType_TESObjectREFR = 0x3A };
enum { kAVCode_Confidence = 9 };
struct Point { float x = 0, y = 0, z = 0; };
struct TESForm { UInt32 refID = 0; UInt8 typeID = kFormType_TESObjectREFR; bool actor = false; bool IsActor() const { return actor; } };
struct TESObjectREFR : TESForm { Point position; void* parentCell = (void*)1; };
struct Actor : TESObjectREFR { struct { float confidence = 2; float GetActorValue(unsigned code) { assert(code == kAVCode_Confidence); return confidence; } } avOwner; };
namespace Drivables {
	struct Config {
		unsigned livingMount = 0, boat = 0, hoverBike = 0, hopper = 0, bicycle = 0, motorcycle = 0, deckPropulsion = 0,
			tracked = 0, differentialSteering = 0, fixedWing = 0, havokDrive = 1;
		bool vtol = false, standing = false;
	};
	bool IsVtolAircraft(const Config& c) { return c.vtol; }
	bool HasExposedRider(const Config& c) { return c.standing || c.livingMount || c.bicycle; }
	struct DriveActions { float throttle = 0, brake = 0, reverse = 0, steer = 0, pace = 0, handbrake = 0; bool analogueSteer = false, boost = false; };
	struct Npc { Actor* actor = nullptr; Actor* Resolve() const { return actor; } };
	struct VehicleSessionState {
		bool driving = false; UInt32 vehRefID = 0; Config cfg; Npc aiNpc; DriveActions actions;
		UInt8 aiDismountStage = 0; float aiDismountTimer = 0; RideStop::Plan aiStop; bool aiMountRight = false;
		struct { bool rear = false; } mountTemperament;
		bool airborne = false; struct { bool rollover = false; } rolloverPose; struct { bool active = false; } hkRollover;
		float trueHorizMS = 0; struct { float speed = 0, fvWX = 0, fvWY = 0; } planarMotion;
	};
	constexpr unsigned kMaxAiSessions = 8;
	VehicleSessionState s_playerSession;
	VehicleSessionState s_aiSessions[kMaxAiSessions];
	VehicleSessionState* s_cur = &s_aiSessions[0];
#define s_cfg (s_cur->cfg)
#define s_vehRefID (s_cur->vehRefID)
#define s_aiNpc (s_cur->aiNpc)
#define s_actions (s_cur->actions)
#define s_airborne (s_cur->airborne)
#define s_rollover (s_cur->rolloverPose.rollover)
#define s_hkRollover (s_cur->hkRollover)
#define s_trueHorizMS (s_cur->trueHorizMS)
	std::vector<TESObjectREFR*> world;
	TESForm* LookupForm(UInt32 id)
	{
		for (TESObjectREFR* r : world)
			if (r->refID == id) return r;
		return nullptr;
	}
	TESObjectREFR* ResolveVehicleRef(UInt32 id) { return (TESObjectREFR*)LookupForm(id); }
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
	namespace HorseMount {
		unsigned begun = 0; bool playing = false; float clip = 1.73f; bool right = false; bool acting = false;
		bool AiActionActive(unsigned) { return acting; }
		float AiBeginDismountClip(unsigned, bool fromRight) { ++begun; right = fromRight; playing = clip > 0; return clip; }
		bool AiDismountClipActive(unsigned) { return playing; }
	}
	namespace Trailer { UInt32 trailer = 0; UInt32 TrailerOf(UInt32) { return trailer; } }
	//a vehicle's crew in seat order and its rider's exit clip, each call stamped with the stop's clock and speed
	namespace RideExit {
		struct Out { unsigned seat; float at, speed; };
		std::vector<Out> out;
		unsigned aboard = 0, stuck = 0, doorWait = 0, clipBegun = 0;
		float clip = 0, clipAt = -1, clipSpeed = -1;
		bool clipPlaying = false, endsRide = false;
		RideStop::Reason clipReason = RideStop::Reason::Calm;
		float Speed();
		unsigned Aboard() { return aboard; }
		bool PassengerOut(const RideStop::Plan& plan, float speed)
		{
			if (!aboard || stuck) return false;
			if (doorWait) { --doorWait; return false; }
			out.push_back({(unsigned)out.size() + 1, plan.seconds, speed});
			--aboard;
			if (endsRide) { s_cur->driving = false; s_cur->vehRefID = 0; }
			return true;
		}
		float BeginDriverClip(const RideStop::Plan& plan)
		{
			++clipBegun; clipAt = plan.seconds; clipReason = plan.reason; clipSpeed = Speed();
			clipPlaying = clip > 0;
			return clip;
		}
		bool DriverClipPlaying() { return clipPlaying; }
		void Reset() { out.clear(); aboard = stuck = doorWait = clipBegun = 0; clip = 0; clipAt = clipSpeed = -1; clipPlaying = endsRide = false; }
		float Speed() { return s_cur->cfg.livingMount ? s_cur->planarMotion.speed / 70 : std::hypot(s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY); }
	}
}
'''

RUNTIME_TESTS = r'''
using namespace Drivables;
static TESObjectREFR car, other;
static Actor driver, horse;
static bool Logged(const char* text)
{
	for (auto& line : logs)
		if (line.find(text) != std::string::npos) return true;
	return false;
}
static void Fresh(bool living = false)
{
	for (auto& b : s_aiSessions) b = VehicleSessionState();
	s_playerSession = VehicleSessionState();
	s_cur = &s_aiSessions[0];
	world.clear(); logs.clear();
	car = {}; car.refID = 0x20; other = {}; other.refID = 0x40; other.position = {50000, 0, 0};
	horse = {}; horse.refID = 0x20; horse.actor = true;
	driver = {}; driver.refID = 0x30; driver.actor = true;
	world = {living ? (TESObjectREFR*)&horse : &car, &other};
	s_cur->driving = true; s_cur->vehRefID = 0x20; s_cur->aiNpc.actor = &driver;
	s_cur->cfg.livingMount = living;
	s_aiSessions[1].driving = true; s_aiSessions[1].vehRefID = 0x40;
	HorseMount::begun = 0; HorseMount::playing = false; HorseMount::clip = 1.73f; HorseMount::acting = false;
	Trailer::trailer = 0;
	RideExit::Reset();
}
//a car along +x whose speed the stop's controls bring down
static unsigned Run(float decel, unsigned frames, bool (*until)() = nullptr)
{
	unsigned f = 0;
	for (; f < frames && s_cur->aiDismountStage != RideStop::kDone; ++f) {
		if (until && until()) break;
		s_actions = DriveActions();
		s_actions.steer = -.6f;
		RideStopRuntime::Frame(0, 1.0f / 60);
		float v = s_cur->planarMotion.fvWX;
		v = std::fmax(0.0f, v - decel * std::fmax(s_actions.brake, s_actions.handbrake) / 60);
		s_cur->planarMotion.fvWX = v;
		s_cur->planarMotion.speed = s_cur->cfg.livingMount ? std::fmax(0.0f, s_cur->planarMotion.speed - 420.0f * s_actions.brake / 60) : v * 70;
	}
	return f;
}
int main()
{
	//a confident driver at speed slides: brakes in, handbrakes with a little steer to the kerb, then locks up straight
	Fresh(); driver.avOwner.confidence = 4; s_cur->planarMotion.fvWX = 20;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent));
	assert(s_cur->aiDismountStage == RideStop::kPullingUp && s_cur->aiStop.style == RideStop::Style::Slide);
	assert(s_cur->aiStop.reason == RideStop::Reason::Urgent && s_cur->aiStop.kind == RideStop::Kind::Car);
	assert(Logged("stop: 00000020 car urgent, slides at 20.0 m/s, confidence 4.0") && Logged("(confident)"));
	bool sawHandbrake = false, sawSteer = false;
	for (int f = 0; f < 60; ++f) {
		s_actions = DriveActions(); s_actions.steer = -.6f;
		RideStopRuntime::Frame(0, 1.0f / 60);
		assert(s_actions.throttle == 0 && s_actions.analogueSteer && s_actions.pace == 0 && !s_actions.boost);
		sawHandbrake |= s_actions.handbrake == 1;
		sawSteer |= s_actions.steer > 0 && s_actions.handbrake == 1;
	}
	assert(sawHandbrake && sawSteer);
	s_cur->planarMotion.fvWX = 6;
	Run(8, 600);
	assert(s_cur->aiDismountStage == RideStop::kDone && HorseMount::begun == 0);
	assert(Logged("stop: 00000020 pulled up in") && !Logged("timed out") && Logged("exit clip 0.00 s"));

	//an average driver overcooks it
	Fresh(); driver.avOwner.confidence = 2; s_cur->planarMotion.fvWX = 20;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.style == RideStop::Style::Overcooked);
	//no driver to read reads as average
	Fresh(); s_cur->aiNpc.actor = nullptr; s_cur->planarMotion.fvWX = 20;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.style == RideStop::Style::Overcooked);

	//another ride close by, a trailer or a standing rider: a straight brake that keeps navigation's steer
	Fresh(); driver.avOwner.confidence = 4; s_cur->planarMotion.fvWX = 20; other.position = {800, 600, 0};
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.style == RideStop::Style::Brake);
	assert(Logged("(a ride close by)") && Logged("nearest ride 1000"));
	s_actions = DriveActions(); s_actions.steer = -.6f;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_actions.brake == 1 && s_actions.handbrake == 0 && s_actions.steer == -.6f);
	//the player's ride counts as well, a parked or unloaded one does not
	Fresh(); s_cur->planarMotion.fvWX = 20; driver.avOwner.confidence = 4;
	s_playerSession.driving = true; s_playerSession.vehRefID = 0x40; s_aiSessions[1].driving = false; other.position = {900, 0, 0};
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.style == RideStop::Style::Brake);
	Fresh(); s_cur->planarMotion.fvWX = 20; driver.avOwner.confidence = 4; s_aiSessions[1].driving = false; other.position = {900, 0, 0};
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.style == RideStop::Style::Slide && Logged("nearest ride -1"));
	Fresh(); s_cur->planarMotion.fvWX = 20; driver.avOwner.confidence = 4; other.position = {900, 0, 0}; other.parentCell = nullptr;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.style == RideStop::Style::Slide);
	other.parentCell = (void*)1;
	Fresh(); s_cur->planarMotion.fvWX = 20; driver.avOwner.confidence = 4; Trailer::trailer = 0x99;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.style == RideStop::Style::Brake && Logged("(towing)"));
	Fresh(); s_cur->planarMotion.fvWX = 20; driver.avOwner.confidence = 4; s_cur->cfg.standing = true;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.style == RideStop::Style::Brake);
	Fresh(); s_cur->planarMotion.fvWX = 20; driver.avOwner.confidence = 4; s_cur->airborne = true;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.style == RideStop::Style::Brake && Logged("(airborne)"));
	//bikes, tracks, hover and hoppers brake, boats coast
	struct { unsigned Config::*flag; RideStop::Kind kind; RideStop::Style style; } kinds[] = {
		{&Config::bicycle, RideStop::Kind::TwoWheeler, RideStop::Style::Brake},
		{&Config::motorcycle, RideStop::Kind::TwoWheeler, RideStop::Style::Brake},
		{&Config::deckPropulsion, RideStop::Kind::TwoWheeler, RideStop::Style::Brake},
		{&Config::tracked, RideStop::Kind::Tracked, RideStop::Style::Brake},
		{&Config::differentialSteering, RideStop::Kind::Tracked, RideStop::Style::Brake},
		{&Config::hoverBike, RideStop::Kind::Hover, RideStop::Style::Brake},
		{&Config::hopper, RideStop::Kind::Hopper, RideStop::Style::Brake},
		{&Config::boat, RideStop::Kind::Boat, RideStop::Style::Coast},
	};
	for (auto& k : kinds) {
		Fresh(); s_cur->planarMotion.fvWX = 20; driver.avOwner.confidence = 4; s_cur->cfg.*k.flag = 1;
		assert(RideStopRuntime::Begin(RideStop::Reason::Urgent));
		assert(s_cur->aiStop.kind == k.kind && s_cur->aiStop.style == k.style);
	}
	//a non havok ride reads its measured speed
	Fresh(); s_cur->cfg.havokDrive = 0; s_cur->trueHorizMS = 15; driver.avOwner.confidence = 4;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.style == RideStop::Style::Slide);

	//an aircraft or an overturned car cannot pull up, the caller ends the ride
	for (int air = 0; air < 3; ++air) {
		Fresh(); s_cur->planarMotion.fvWX = 30;
		if (air == 0) s_cur->cfg.vtol = true; else if (air == 1) s_cur->cfg.fixedWing = 1; else s_cur->hkRollover.active = true;
		assert(!RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiDismountStage == 0);
		assert(Logged(air < 2 ? "(an aircraft cannot pull up)" : "(rolled over)"));
	}

	//a calm stop coasts on a light brake, the dry tank's case
	Fresh(); s_cur->planarMotion.fvWX = 12;
	assert(RideStopRuntime::Begin(RideStop::Reason::Calm) && s_cur->aiStop.style == RideStop::Style::Coast && Logged("(calm)"));
	s_actions = DriveActions(); s_actions.steer = .2f;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_actions.brake == RideStop::kCoastBrake && s_actions.throttle == 0 && s_actions.steer == .2f);
	unsigned frames = Run(2, 6000);
	assert(s_cur->aiDismountStage == RideStop::kDone && frames < 60 * RideStop::kCoastTimeout);

	//a ride that never slows ends on its deadline and says so
	Fresh(); s_cur->planarMotion.fvWX = 8;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent));
	frames = Run(0, 6000);
	assert(s_cur->aiDismountStage == RideStop::kDone && Logged("timed out"));
	assert(frames >= 60 * RideStop::kBrakeTimeout && frames <= 60 * RideStop::kBrakeTimeout + 2);

	//an overcooked slide that rolls the car is cut short, no clip
	Fresh(); s_cur->planarMotion.fvWX = 20;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent));
	Run(0, 30);
	s_cur->rolloverPose.rollover = true;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiDismountStage == RideStop::kDone && Logged("overturned") && HorseMount::begun == 0);

	//a horse reins in straight, plays its clip from its climb side and stands through it
	Fresh(true); s_cur->planarMotion.speed = 700; s_cur->aiMountRight = true;
	s_cur->rolloverPose.rollover = true;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent) && s_cur->aiStop.kind == RideStop::Kind::Mount);
	assert(s_cur->aiStop.style == RideStop::Style::Brake && s_cur->aiStop.deadline == RideStop::kBrakeTimeout);
	s_actions = DriveActions(); s_actions.steer = .7f;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_actions.brake == 1 && s_actions.steer == 0 && s_cur->aiDismountStage == RideStop::kPullingUp);
	Run(0, 600, []() { return s_cur->aiDismountStage == RideStop::kClip; });
	assert(s_cur->aiDismountStage == RideStop::kClip && HorseMount::begun == 1 && HorseMount::right);
	assert(s_cur->aiStop.clipSeconds == 1.73f && s_cur->aiDismountTimer == 0);
	s_actions = DriveActions(); s_actions.brake = .3f; s_actions.steer = .7f;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_actions.brake == 0 && s_actions.handbrake == 0 && s_actions.steer == 0 && s_actions.analogueSteer);
	HorseMount::playing = false;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiDismountStage == RideStop::kDone && HorseMount::begun == 1);
	//a horse with no clip steps off as soon as it stands
	Fresh(true); HorseMount::clip = 0;
	assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiDismountStage == RideStop::kDone && HorseMount::begun == 1);
	//a horse due its arrival rear stands and asks for it, its rider stays up through the rear and steps down after
	Fresh(true); assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	s_cur->aiStop.flourish = RideStop::kFlourishDue;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiDismountStage == RideStop::kPullingUp && HorseMount::begun == 0 && s_cur->mountTemperament.rear);
	assert(s_actions.throttle == 0 && s_actions.steer == 0 && s_actions.analogueSteer);
	HorseMount::acting = true;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiStop.flourish == RideStop::kFlourishPlaying && !s_cur->mountTemperament.rear && Logged("rears on arrival"));
	for (unsigned i = 0; i < 300; ++i) RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiDismountStage == RideStop::kPullingUp && HorseMount::begun == 0);
	HorseMount::acting = false;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiStop.flourish == RideStop::kFlourishOver && s_cur->aiDismountStage == RideStop::kClip && HorseMount::begun == 1);
	//a rear that never starts holds the rider no longer than its wait
	Fresh(true); assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	s_cur->aiStop.flourish = RideStop::kFlourishDue;
	unsigned held = 0;
	while (s_cur->aiDismountStage == RideStop::kPullingUp && held < 600) { RideStopRuntime::Frame(0, 1.0f / 60); ++held; }
	assert(s_cur->aiDismountStage == RideStop::kClip && HorseMount::begun == 1 && !s_cur->mountTemperament.rear);
	assert(held >= 60 * RideStop::kFlourishWait && held <= 60 * RideStop::kFlourishWait + 3 && Logged("arrival rear never started"));
	//an arrival rolls its rear on the stop just begun, a car's arrival never does
	Fresh(true); assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	unsigned rears = 0;
	for (unsigned i = 0; i < 3000; ++i) {
		s_cur->aiStop.flourish = RideStop::kNoFlourish;
		RideStopRuntime::Arrived();
		rears += s_cur->aiStop.flourish == RideStop::kFlourishDue;
	}
	assert(rears > 850 && rears < 1150);
	Fresh(); assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	for (unsigned i = 0; i < 300; ++i) { RideStopRuntime::Arrived(); assert(s_cur->aiStop.flourish == RideStop::kNoFlourish); }
	//no stage, no work
	Fresh(); s_actions = DriveActions(); s_actions.throttle = 1;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_actions.throttle == 1 && s_cur->aiDismountStage == 0);

	//a calm car with three aboard: they get out in seat order once it is slow, a stagger apart, the driver a stagger
	//after the last once it stands, and its clip plays on the brakes
	Fresh(); s_cur->planarMotion.fvWX = 10; RideExit::aboard = 3; RideExit::clip = 2.4f;
	assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	Run(12, 6000, []() { return s_cur->aiDismountStage == RideStop::kClip; });
	assert(s_cur->aiDismountStage == RideStop::kClip && RideExit::out.size() == 3 && RideExit::aboard == 0);
	for (unsigned i = 0; i < 3; ++i) {
		assert(RideExit::out[i].seat == i + 1 && RideExit::out[i].speed < RideStop::kCrewExitSpeed);
		if (i) assert(RideExit::out[i].at - RideExit::out[i - 1].at >= RideStop::kCrewStagger - 1e-4f);
		if (i) assert(RideExit::out[i].at - RideExit::out[i - 1].at < RideStop::kCrewStagger + 2.0f / 60);
	}
	assert(!Logged("timed out") && RideExit::out[0].speed >= RideStop::kCrewExitSpeed - 12.0f / 60 * RideStop::kCoastBrake - 1e-3f);
	assert(RideExit::clipBegun == 1 && RideExit::clipSpeed < RideStop::kStoppedSpeed && RideExit::clipReason == RideStop::Reason::Calm);
	assert(RideExit::clipAt - RideExit::out[2].at >= RideStop::kCrewStagger - 1e-4f);
	assert(s_cur->aiStop.crewOut == 3 && s_cur->aiStop.stopped && s_cur->aiStop.clipSeconds == 2.4f);
	assert(Logged("after 3 passengers, exit clip 2.40 s"));
	s_actions = DriveActions(); s_actions.throttle = 1; s_actions.steer = .5f;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_actions.brake == 1 && s_actions.handbrake == 1 && s_actions.throttle == 0 && s_actions.steer == 0);
	RideExit::clipPlaying = false;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiDismountStage == RideStop::kDone);

	//an urgent stop at speed lets nobody out while it is still fast, the driver's clip is told the reason
	Fresh(); s_cur->planarMotion.fvWX = 20; driver.avOwner.confidence = 4; RideExit::aboard = 2;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent));
	for (int f = 0; f < 6000 && s_cur->aiDismountStage != RideStop::kDone; ++f) {
		float before = RideExit::Speed();
		size_t released = RideExit::out.size();
		s_actions = DriveActions();
		RideStopRuntime::Frame(0, 1.0f / 60);
		if (RideExit::out.size() > released) assert(before < RideStop::kCrewExitSpeed);
		float v = std::fmax(0.0f, s_cur->planarMotion.fvWX - 8 * std::fmax(s_actions.brake, s_actions.handbrake) / 60);
		s_cur->planarMotion.fvWX = v;
	}
	assert(RideExit::out.size() == 2 && RideExit::clipBegun == 1 && RideExit::clipReason == RideStop::Reason::Urgent);
	//once it stands the stop holds it while the crew is still getting out
	Fresh(); s_cur->planarMotion.fvWX = .1f; RideExit::aboard = 2;
	assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	s_actions = DriveActions(); s_actions.steer = .4f;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiStop.stopped && RideExit::out.size() == 1 && RideExit::clipBegun == 0);
	assert(s_actions.brake == 1 && s_actions.handbrake == 1 && s_actions.steer == 0);

	//no exit clip: the rider steps out as soon as it is due, the stop is over
	Fresh(); s_cur->planarMotion.fvWX = 6; RideExit::aboard = 1;
	assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	Run(4, 6000);
	assert(s_cur->aiDismountStage == RideStop::kDone && RideExit::clipBegun == 1 && RideExit::out.size() == 1);
	assert(Logged("exit clip 0.00 s"));

	//waiting for a passenger's door to swing open does not consume the stagger before the next passenger
	Fresh(); s_cur->planarMotion.fvWX = 0; RideExit::aboard = 2; RideExit::doorWait = 27;
	assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	Run(0, 600);
	assert(RideExit::out.size() == 2 && RideExit::clipBegun == 1);
	assert(RideExit::out[1].at - RideExit::out[0].at >= RideStop::kCrewStagger - 1e-4f);
	assert(RideExit::clipAt - RideExit::out[1].at >= RideStop::kCrewStagger - 1e-4f);

	//a passenger that cannot get out holds the driver only until the pull up runs out of time
	Fresh(); s_cur->planarMotion.fvWX = 0; RideExit::aboard = 1; RideExit::stuck = 1;
	assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	unsigned waited = Run(0, 6000);
	assert(s_cur->aiDismountStage == RideStop::kDone && RideExit::clipBegun == 1 && RideExit::out.empty());
	assert(waited >= 60 * RideStop::kCoastTimeout && waited <= 60 * RideStop::kCoastTimeout + 2);

	//a passenger getting out that ends the ride leaves the stop alone, the next frame finds no ride
	Fresh(); s_cur->planarMotion.fvWX = 0; RideExit::aboard = 2; RideExit::endsRide = true;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent));
	s_actions = DriveActions(); s_actions.throttle = 1;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(RideExit::out.size() == 1 && s_cur->aiStop.crewOut == 0 && RideExit::clipBegun == 0 && s_actions.throttle == 1);

	//an exit clip that never ends is cut at its deadline
	Fresh(); s_cur->planarMotion.fvWX = 0; RideExit::clip = 5.0f;
	assert(RideStopRuntime::Begin(RideStop::Reason::Urgent));
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiDismountStage == RideStop::kClip);
	unsigned clipFrames = Run(0, 6000);
	assert(s_cur->aiDismountStage == RideStop::kDone && clipFrames >= 60 * RideStop::ClipDeadline(5.0f) - 1);
	assert(clipFrames <= 60 * RideStop::ClipDeadline(5.0f) + 2);
	//a vehicle that overturns while its rider climbs out is cut short there
	Fresh(); s_cur->planarMotion.fvWX = 0; RideExit::clip = 2.4f;
	assert(RideStopRuntime::Begin(RideStop::Reason::Calm));
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiDismountStage == RideStop::kClip);
	s_cur->hkRollover.active = true;
	RideStopRuntime::Frame(0, 1.0f / 60);
	assert(s_cur->aiDismountStage == RideStop::kDone && Logged("overturned"));
	puts("ride stop runtime: slide, overcook, crowded, towing, exposed, airborne, kinds, aircraft, coast, timeout, overturn, horse, "
		"crew stagger, slow-only crew, held stop, no clip, stuck passenger, ride ended by a passenger and clip deadline passed");
	return 0;
}
'''

END_FIXTURE = r'''
#include <cassert>
#include <cstdio>
using UInt8 = unsigned char;
using UInt32 = unsigned;
enum { kEnd_Arrived = 0, kEnd_Aborted, kEnd_Stopped, kEnd_DriverLost };
struct Actor { UInt32 refID = 0x30; } rider;
struct Bank { bool driving = true; UInt8 rideEndReason = kEnd_Arrived; UInt8 aiDismountStage = 0; struct { float seconds = 0; bool parks = false; } aiStop; bool aiHandoverRob = false; struct { bool alive = true; UInt32 RefID() { return 0x30; } Actor* Resolve() { return alive ? &rider : nullptr; } } aiNpc; };
using VehicleSessionState = Bank;
Bank theBank;
Bank* s_cur = &theBank;
const char* s_aiEndReason = nullptr;
UInt32 s_aiHandoverMountID = 0, s_vehRefID = 0x20;
#define s_aiNpc (s_cur->aiNpc)
constexpr UInt8 kAiDismountComplete = 3;
Bank s_aiSessions[1];
struct BankScope { BankScope(Bank*) {} };
namespace RideRequests { bool Cancel(UInt32) { return false; } }
Bank* SessionForVehicle(UInt32) { return &theBank; }
bool IsAiBank(Bank*) { return true; }
namespace AiRideEnd { struct Claimant {}; Claimant ReadClaimant(UInt32) { return {}; } bool HandoverFires(Claimant) { return false; } }
void HandRideToPlayer(UInt32, UInt32) { assert(false); }
void Log(const char*, ...) {}
namespace RideStopRuntime { void Frame(UInt32, float) { s_cur->aiDismountStage = kAiDismountComplete; } }
unsigned parkedBeforeStop = 0, made = 0;
namespace RiderBrain { UInt32 parkedRider = 0, parkedRide = 0; void NoteParked(UInt32 npc, UInt32 veh) { parkedRider = npc; parkedRide = veh; parkedBeforeStop = made + 1; } }
struct Call { bool place, fade, defer, retain; UInt8 reason; } calls[4];
void StopDriving(bool place, bool fade = false, bool defer = false, bool retain = false) { calls[made++] = {place, fade, defer, retain, s_cur->rideEndReason}; }
'''

END_TESTS = r'''
int main()
{
	theBank = Bank();
	assert(StopRideByVehicle(0x20, false));
	theBank = Bank(); s_aiEndReason = "stuck";
	assert(EndAiVehicleStop(1.0f / 60));
	assert(made == 2 && !s_aiEndReason);
	assert(!calls[0].place && !calls[0].fade && !calls[0].defer && !calls[0].retain && calls[0].reason == kEnd_Stopped);
	assert(calls[1].place == calls[0].place && calls[1].fade == calls[0].fade && calls[1].defer == calls[0].defer);
	assert(calls[1].retain == calls[0].retain && calls[1].reason == calls[0].reason);
	assert(!RiderBrain::parkedRider);
	//a rider that pulled up for its package is noted parked before its ride ends, so traffic and the brain keep the pair
	theBank = Bank(); theBank.aiStop.parks = true;
	assert(EndAiVehicleStop(1.0f / 60));
	assert(made == 3 && RiderBrain::parkedRider == 0x30 && RiderBrain::parkedRide == 0x20 && parkedBeforeStop == 3);
	assert(calls[2].reason == kEnd_Stopped);
	//a rider that died in the stop is noted nowhere
	RiderBrain::parkedRider = 0; theBank = Bank(); theBank.aiStop.parks = true; theBank.aiNpc.alive = false;
	assert(EndAiVehicleStop(1.0f / 60));
	assert(made == 4 && !RiderBrain::parkedRider);
	puts("ride stop end: a vehicle's finished stop ends the ride as the stop it replaces did, a parked rider noted first");
	return 0;
}
'''


def pure(tmp):
	compile_run(tmp, 'pure', [ROOT / 'tests/RideStopHarness.cpp'])


def runtime(tmp):
	source = (ROOT / 'drivables/RideStopRuntime.cpp').read_text(encoding='utf-8')
	body = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
	path = Path(tmp) / 'runtime.cpp'
	path.write_text(RUNTIME_FIXTURE + body + RUNTIME_TESTS)
	compile_run(tmp, 'runtime', [path])


def ending(tmp):
	core = (ROOT / 'Drivables.cpp').read_text(encoding='utf-8')
	code = END_FIXTURE + block(core, 'static void StopAiRide(bool careen = false)') + '\n'
	code += block(core, 'bool StopRideByVehicle(UInt32 vehRefID, bool retainMotion)') + '\n'
	code += block(core, 'static bool EndAiVehicleStop(float dt)') + END_TESTS
	path = Path(tmp) / 'ending.cpp'
	path.write_text(code)
	compile_run(tmp, 'ending', [path])


def wiring():
	core = (ROOT / 'Drivables.cpp').read_text(encoding='utf-8')
	flat = squash(core)
	request = squash(block(core, 'bool RequestRideDismount(UInt32 vehRefID, RideStop::Reason reason)'))
	assert request.index('if(RideRequests::Cancel(vehRefID))returntrue;') < request.index('if(!AiRideCanStepOff(bank,true))returnStopRideByVehicle(vehRefID,false);') \
		< request.index('if(bank->aiDismountStage)returntrue;') < request.index('BankScopescope(bank);returnRideStopRuntime::Begin(reason)||StopRideByVehicle(vehRefID,false);')
	#every pull up begins in the runtime, nothing sets the stage by hand
	assert 'aiDismountStage=1;' not in flat and 'aiDismountStage=kAiDismountComplete' not in flat
	assert flat.count('RideStopRuntime::Begin(') == 3
	assert 'if(action==AiRideEnd::kStepOff&&RideStopRuntime::Begin(RideStop::Reason::Calm)){' in flat
	assert 'if(result.disposition==RideIntent::PullUp&&RideStopRuntime::Begin(RideStop::Reason::Calm)){' in flat
	assert 'static_assert(kAiDismountComplete==RideStop::kDone);' in flat
	#a pull up under way holds every other end reason back, a broken pair ends at once
	assert flat.count('ConsumeAiEndReason(AiRideCanStepOff(s_cur,s_cur->aiDismountStage!=0))') == 2
	step = squash(block(core, 'static bool AiRideCanStepOff(VehicleSessionState* bank, bool pullingUp)\n\t{'))
	assert 'living?mount&&!mount->GetDead():AiVehicleAlive(ride)' in step and 'pullingUp});' in step
	#the car frame steps the stop after the end reasons and before the controls are read
	consume = flat.index('if(s_aiDriving&&ConsumeAiEndReason(AiRideCanStepOff(s_cur,s_cur->aiDismountStage!=0)))returnfalse;')
	stop = flat.index('if(s_aiDriving&&s_cur->aiDismountStage&&EndAiVehicleStop(dt))returnfalse;')
	assert consume < stop < flat.index('EngineDemand::ApplyDamage(s_cur->engineDemand', stop) < flat.index('floatthrottle=s_actions.throttle-s_actions.reverse;', stop)
	hold = squash(block(core, 'static void AiHorseSeatHold(UInt32 index, Actor* mount, float dt)\n\t{'))
	assert hold.startswith('staticvoidAiHorseSeatHold(UInt32index,Actor*mount,floatdt){RideStopRuntime::Frame(index,dt);')
	assert 'RiderBrain::NoteParked(npc->refID,mount->refID);' in hold
	reset = squash(block(core, 'static void ResetRideFields(VehicleSessionState* bank)'))
	assert 'bank->aiDismountStage=0;bank->aiDismountTimer=0;bank->aiStop=RideStop::Plan();' in reset

	runtime_source = (ROOT / 'drivables/RideStopRuntime.cpp').read_text(encoding='utf-8')
	clip = squash(block(runtime_source, 'static float BeginExitClip(uint32_t index, const RideStop::Plan& plan)'))
	assert 'HorseMount::AiBeginDismountClip(index,s_cur->aiMountRight)' in clip

	assert 'if(result.arrived)RideStopRuntime::Arrived();' in flat, 'a package arrival may rear'
	assert 'if(arrived)RideStopRuntime::Arrived();' in flat, 'a route arrival may rear'
	brain = squash((ROOT / 'drivables/RiderBrain.cpp').read_text(encoding='utf-8'))
	assert brain.count('out.arrived=true;') == 3 and 'out.arrived=arrived;' in brain
	assert 'out.mode=exposedRide?kDismount:kHunt;out.targetRefID=combatTarget->refID;out.why="combat";' in brain, 'a fight is no arrival'
	assert 'return{PullUp,npc->refID,intent.arrived};' in squash((ROOT / 'drivables/RideIntent.cpp').read_text(encoding='utf-8'))
	traffic = squash((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'))
	assert traffic.count('RequestRideDismount(car.vehID,RideStop::Reason::Urgent);') == 2
	assert 'car.fought=car.attacked=false;RequestRideDismount(car.vehID,RideStop::Reason::Calm);' in traffic
	assert 'RequestRideDismount(car.vehID);' not in traffic
	api = squash((ROOT / 'drivables/RideApi.h').read_text(encoding='utf-8'))
	assert 'boolRequestRideDismount(UInt32vehRefID,RideStop::Reasonreason=RideStop::Reason::Calm);' in api
	assert 'RideStop::Planaistop;'.lower() in squash((ROOT / 'drivables/CoreState.h').read_text(encoding='utf-8')).lower()
	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	for name in ('drivables\\RideStopRuntime.cpp', 'drivables\\RideStop.h', 'drivables\\RideStopRuntime.h'):
		assert name in project, name


def main():
	with tempfile.TemporaryDirectory(prefix='ride-stop-') as tmp:
		pure(tmp)
		runtime(tmp)
		ending(tmp)
	wiring()
	print('ride stop: pure rules, runtime pull ups, the vehicle ending and the wiring passed')


if __name__ == '__main__':
	main()
