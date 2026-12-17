#include "../dynamics/LandingDamage.h"
#include "../drivables/Config.h"
#include "../dynamics/JumpAssistCore.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <map>

using namespace DrivingDynamics;
using namespace Drivables;

struct TESObjectREFR { unsigned refID = 1; };
namespace HoodDamage {
	struct State { float flutterPhase = 0, tearTimer = 0; };
	static unsigned crashes;
	static void Crash(State&, TESObjectREFR*, UInt32, float, float, float) { ++crashes; }
}
struct Session {
	LandingDamage::State landingDamage;
	bool flightAuthority = false;
	HoodDamage::State hoodDamage;
	struct { float fvWX = 0, fvWY = 0; } planarMotion;
};
struct VehicleStepLanding {
	bool landedThisFrame;
	float carrierForward, carrierLeft;
	bool continuation = true;
};
static Session session;
static Session& s_playerSession = session;
static Session* s_cur = &session;
static Config s_cfg, s_cfgGlobal;
static float baseHealth = 1600;
static unsigned damageCalls, engineCuts, logs, wreckEvents;
static float applied, s_fCollTimer, s_fCollVel, s_fCollEnergyKJ;
static bool s_fCollTumble;
static TumbleDamageState s_tumbleDamage;
static constexpr float kTumbleDamageBudgetFraction = 0.45f;
static unsigned s_vehRefID = 1;
static struct { float upDot = 1; } s_hkFrame;
static void Log(const char*, ...) { ++logs; }
static float VehicleBaseHealth(TESObjectREFR*) { return baseHealth; }
static void EngineCut(const char*) { ++engineCuts; }
static void TryPopTyre(float) {}
static void ShatterGlass(TESObjectREFR*, const char*) {}
static void CrashLamps(TESObjectREFR*, float, bool, bool) {}
namespace Records {
	static void Crash(float, float) {}
}
#include <BlowoutChanceImplementation.inc>
static void QueueVehicleEvent(unsigned, unsigned, unsigned event)
{
	assert(event == 2);
	++wreckEvents;
}
static float PrepareHullFireDamage(unsigned, unsigned, float, float)
{
	assert(false);
	return 0;
}
namespace KitFits {
	static float DamageScale(UInt32) { return 1.0f; }
}
namespace OneBody
{
	constexpr float kMaxHealth = 1600;
	struct Hull { float hp = kMaxHealth; bool destroyPending = false; unsigned profileForm = 0; };
	static std::map<unsigned, Hull> s_hulls;
	static unsigned s_destroyPending;
	static bool s_destroyPoll;
	static float Health(unsigned ref) { return s_hulls.at(ref).hp; }
	static const Config* ProfileForForm(unsigned) { return nullptr; }
#include <LandingHullDamageImplementation.inc>
}
static bool DamageVehicle(TESObjectREFR* veh, float amount)
{
	assert(std::isfinite(amount) && amount > 0);
	++damageCalls;
	applied += amount;
	//this fixture measures impact damage; vehicle damage fx covers the fire delay
	OneBody::Damage(veh->refID, amount, false);
	return true;
}
#include <TrackLandingDamageImplementation.inc>
static VehicleStepLanding Consequences(TESObjectREFR* veh, LandingDamage::Result landingDamage)
{
#include <LandingCollisionDamageImplementation.inc>
	return {false, 0, 0};
}

static bool Near(float a, float b) { return std::fabs(a - b) < 0.002f; }
static void Reset()
{
	session = {};
	s_cfg = Config(); s_cfg.oneBody = 1;
	s_cfg.crashDamageMult = LandingDamage::kReferenceCrashMultiplier;
	s_cfgGlobal = Config();
	s_cfgGlobal.glassShatter = s_cfgGlobal.hoodDamage = false;
	s_cfgGlobal.jumpAssist = JumpAssistCore::kRealistic;
	baseHealth = 1600;
	damageCalls = engineCuts = logs = wreckEvents = 0;
	applied = s_fCollTimer = s_fCollVel = s_fCollEnergyKJ = 0;
	s_fCollTumble = false;
	s_tumbleDamage = {};
	OneBody::s_hulls.clear();
	OneBody::s_hulls[1] = {};
	OneBody::s_destroyPending = 0; OneBody::s_destroyPoll = false;
}

static LandingDamage::Result Track(LandingContactEvent event, float speed,
	bool supported = false, float step = 1.0f / 60)
{
	TESObjectREFR veh;
	return TrackLandingDamage(&veh, event, speed, step, supported);
}

static LandingDamage::Result Tick(LandingContactEvent event, float speed,
	bool supported = false, float step = 1.0f / 60)
{
	TESObjectREFR veh;
	auto result = Track(event, speed, supported, step);
	Consequences(&veh, result);
	return result;
}

static LandingDamage::Result Strike(float speed, bool rebound = false)
{
	Track(kLandingContactTakeoff, -2);
	for (unsigned i = 0; i < 250; ++i) {
		auto result = Track(kLandingContactNone, -speed);
		assert(result.amount == 0);
	}
	auto candidate = Track(kLandingContactCandidate, -speed, true);
	assert(candidate.amount == 0);
	return Track(rebound ? kLandingContactAbort : kLandingContactNone,
		rebound ? 5.7f : -0.3f, !rebound);
}

static void Settle()
{
	Tick(kLandingContactCandidate, -0.3f, true);
	Tick(kLandingContactCommit, -0.3f, true);
}

int main()
{
	TESObjectREFR veh;
	for (float speed : { 0.0f, 2.0f, 5.9f, 8.0f, 9.99f, 10.0f }) {
		Reset();
		for (unsigned jump = 0; jump < 20; ++jump) {
			Consequences(&veh, Strike(speed, true));
			Settle();
		}
		assert(damageCalls == 0 && engineCuts == 0 && wreckEvents == 0);
	}
	assert(LandingDamage::Fraction(10.001f) > 0);
	float last = 0;
	for (unsigned i = 0; i <= 5000; ++i) {
		float fraction = LandingDamage::Fraction(i * 0.01f);
		assert(fraction >= last && fraction >= 0 && fraction <= 1);
		last = fraction;
	}
	assert(Near(LandingDamage::Fraction(12), 44.0f / 684));
	assert(Near(LandingDamage::Fraction(20), 300.0f / 684));
	assert(LandingDamage::Fraction(28) == 1);
	for (float invalid : { -1.0f, std::numeric_limits<float>::quiet_NaN(),
		std::numeric_limits<float>::infinity() }) {
		assert(LandingDamage::Fraction(invalid) == 0);
		assert(LandingDamage::Amount(20, invalid, 0.03f) == 0);
		assert(LandingDamage::Amount(20, 1600, invalid) == 0);
	}
	assert(LandingDamage::Amount(40, 1600, 0) == 0);
	assert(Near(LandingDamage::Amount(20, 800, 0.03f) * 2,
		LandingDamage::Amount(20, 1600, 0.03f)));
	assert(Near(LandingDamage::Amount(20, 1600, 0.015f) * 2,
		LandingDamage::Amount(20, 1600, 0.03f)));

	Reset();
	auto cliff = Strike(43.34f, true);
	assert(Near(cliff.speed, 43.34f) && cliff.amount == 1600);
	assert(logs == 1 && damageCalls == 0);
	assert(session.landingDamage.active && !session.landingDamage.contact);
	s_fCollTimer = 1.5f;
	s_tumbleDamage.peakEnergyKJ = 2000;
	s_tumbleDamage.peakRequested = s_tumbleDamage.spent = 720;
	s_tumbleDamage.active = true;
	s_fCollVel = 40; s_fCollTumble = true; s_fCollEnergyKJ = 500;
	Consequences(&veh, cliff);
	assert(damageCalls == 1 && applied == 1600 && engineCuts == 1);
	assert(OneBody::Health(1) == 0 && OneBody::s_hulls.at(1).destroyPending);
	assert(wreckEvents == 1 && OneBody::s_destroyPending == 1 && OneBody::s_destroyPoll);
	for (unsigned i = 0; i < 180; ++i)
		Tick(kLandingContactNone, -0.3f);
	Settle();
	for (unsigned i = 0; i < 200; ++i)
		Tick(kLandingContactCommit, -0.3f, true);
	assert(damageCalls == 1 && wreckEvents == 1);

	Reset();
	auto moderate = Strike(16);
	Consequences(&veh, moderate);
	assert(damageCalls == 1 && Near(applied, 1600.0f * 156 / 684));
	assert(OneBody::Health(1) > 0 && wreckEvents == 0);
	Settle();
	assert(damageCalls == 1);
	Reset();
	s_fCollVel = 40;
	Consequences(&veh, Strike(12));
	assert(damageCalls == 1 && Near(applied, 40 * 6 * 0.03f * 33.3f));
	Reset();
	s_fCollVel = 20;
	Consequences(&veh, Strike(20));
	assert(damageCalls == 1 && Near(applied, LandingDamage::Amount(20, 1600, 0.03f)));

	Reset();
	Track(kLandingContactTakeoff, -2);
	Track(kLandingContactNone, -40);
	assert(Tick(kLandingContactCandidate, 0, true).amount == 1600);
	assert(Tick(kLandingContactCommit, 0, true).amount == 0);
	assert(damageCalls == 1 && wreckEvents == 1);
	Reset();
	Track(kLandingContactTakeoff, -2);
	Track(kLandingContactNone, -40);
	Track(kLandingContactNone, -3);
	Track(kLandingContactCandidate, -3, true);
	assert(Tick(kLandingContactCommit, -3, true).amount == 0);
	Reset();
	Track(kLandingContactTakeoff, -2);
	Track(kLandingContactCandidate, -5, true);
	Track(kLandingContactNone, -20, true);
	assert(Near(Tick(kLandingContactNone, -1, true).amount,
		LandingDamage::Amount(20, 1600, 0.03f)));
	assert(Tick(kLandingContactCommit, 0, true).amount == 0);

	//a predictive contact without a velocity loss is not yet an impact
	Reset();
	Track(kLandingContactTakeoff, -40);
	assert(Tick(kLandingContactCandidate, -40, true).amount == 0);
	assert(Tick(kLandingContactAbort, -40).amount == 0);
	for (unsigned i = 0; i < 20; ++i)
		assert(Tick(kLandingContactNone, -40).amount == 0);
	assert(Tick(kLandingContactNone, 0).amount == 0);
	assert(damageCalls == 0);
	//the existing settled-contact fallback still retains the earlier strike
	assert(Tick(kLandingContactCandidate, -0.3f, true).amount == 0);
	assert(Tick(kLandingContactCommit, -0.3f, true).amount == 1600);
	assert(damageCalls == 1 && wreckEvents == 1);

	//same-flight strikes add only the increase in the landing bill
	Reset();
	Consequences(&veh, Strike(16, true));
	Track(kLandingContactNone, -12);
	Tick(kLandingContactCandidate, -12, true);
	assert(Tick(kLandingContactAbort, 2).amount == 0);
	Track(kLandingContactNone, -20);
	Tick(kLandingContactCandidate, -20, true);
	assert(Near(Tick(kLandingContactAbort, 2).amount,
		LandingDamage::Amount(20, 1600, 0.03f) - LandingDamage::Amount(16, 1600, 0.03f)));
	Settle();
	assert(damageCalls == 2 && Near(applied, LandingDamage::Amount(20, 1600, 0.03f)));

	for (float step : { 1.0f / 30, 1.0f / 60, 1.0f / 120 }) {
		Reset();
		LandingContactGate gate;
		for (float time = 0; time < 4.02f; time += step)
			Tick(AdvanceLandingContact(gate, false, false, 0, step), -43.34f, false, step);
		Tick(AdvanceLandingContact(gate, true, false, 0, step), -43.34f, true, step);
		assert(gate.flight && damageCalls == 0);
		auto impact = Tick(AdvanceLandingContact(gate, false, false, 0, step), 5.7f, false, step);
		assert(gate.flight && impact.amount == 1600 && damageCalls == 1);
		for (float time = 0; time < 3; time += step)
			Tick(AdvanceLandingContact(gate, false, false, 0, step), -0.3f, false, step);
		for (float time = 0; time < 1; time += step)
			Tick(AdvanceLandingContact(gate, true, true, 1.18f, step), -0.3f, true, step);
		assert(damageCalls == 1 && applied == 1600 && wreckEvents == 1);

		//a short supported bounce must not rearm a second full charge
		Reset();
		Consequences(&veh, Strike(16));
		Settle();
		for (float time = 0; time < 0.2f; time += step)
			Tick(kLandingContactNone, 0, true, step);
		assert(Strike(12, true).amount == 0);
		Settle();
		Consequences(&veh, Strike(20, true));
		Settle();
		assert(damageCalls == 2 && Near(applied, LandingDamage::Amount(20, 1600, 0.03f)));
		for (float time = 0; time < 1; time += step)
			Tick(kLandingContactNone, 0, false, step);
		assert(Strike(20).amount == 0);
		Settle();
		for (float time = 0; time < 0.4f; time += step)
			Tick(kLandingContactNone, 0, true, step);
		Tick(kLandingContactNone, 0, false, step);
		for (float time = 0; time < 0.4f; time += step)
			Tick(kLandingContactNone, 0, true, step);
		assert(Strike(20).amount == 0);
		Settle();
		for (float time = 0; time < 0.8f; time += step)
			Tick(kLandingContactNone, 0, true, step);
		Consequences(&veh, Strike(20));
		assert(damageCalls == 3 && Near(applied, 2 * LandingDamage::Amount(20, 1600, 0.03f)));
	}

	for (unsigned profile = 0; profile < 7; ++profile) {
		Reset();
		if (profile == 0) s_cfg.oneBody = 0;
		if (profile == 1) s_cfg.bicycle = 1;
		if (profile == 2) s_cfg.hopper = 1;
		if (profile == 3) s_cfg.hoverBike = 1;
		if (profile == 4) s_cfg.livingMount = 1;
		if (profile == 5) s_cfg.humanPowered = 1;
		if (profile == 6) session.flightAuthority = true;
		auto excluded = Strike(40, true);
		assert(!excluded.scaled && excluded.amount == 0 && !session.landingDamage.active);
	}
	for (float invalid : { 0.0f, -1.0f, 0.3f,
		std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() }) {
		Reset();
		Track(kLandingContactTakeoff, -40);
		Track(kLandingContactCandidate, -40, true);
		assert(Tick(kLandingContactAbort, 0, false, invalid).amount == 0);
		assert(Tick(kLandingContactCommit, 0, true).amount == 0);
	}
	for (float invalid : { std::numeric_limits<float>::quiet_NaN(),
		std::numeric_limits<float>::infinity() }) {
		Reset();
		Track(kLandingContactTakeoff, -40);
		Track(kLandingContactCandidate, -40, true);
		assert(Tick(kLandingContactAbort, invalid).amount == 0);
		assert(Tick(kLandingContactNone, 0).amount == 0);
		assert(LandingDamage::Authorize(session.landingDamage, invalid) == 0);
	}
	Reset();
	Track(kLandingContactTakeoff, -40);
	Track(kLandingContactCandidate, -40, true);
	session.landingDamage = {};
	assert(Tick(kLandingContactCommit, 0, true).amount == 0);
	assert(Strike(5).amount == 0);
	std::puts("scaled landing damage passed");
}
