#include "drivables/EncounterRefusals.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace Drivables::EncounterRefusals;

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

static void BackOff()
{
	Hold hold;
	Where here{100, 200, 7};
	const float expected[] = {kBackOffFirst, 20, 40, kBackOffCap, kBackOffCap, kBackOffCap};
	for (float wait : expected) {
		Note(hold, {kTransient, "in view"}, here);
		assert(hold.kind == kTransient && Near(hold.wait, wait));
		const char* why = nullptr;
		assert(Held(hold, here, &why) && !strcmp(why, "in view"));
		Tick(hold, wait - 0.5f);
		assert(Held(hold, here, nullptr));
		Tick(hold, 1);
		assert(!Held(hold, here, nullptr) && hold.wait == 0);
	}
	Succeeded(hold);
	Note(hold, {kTransient, "fight"}, here);
	assert(Near(hold.wait, kBackOffFirst));
	//a transient hold is never cleared by moving, only by its own clock
	assert(Held(hold, {here.x + 5000, here.y, 8}, nullptr));
}

static void PlaceAndSession()
{
	Hold hold;
	Where here{0, 0, 7};
	Note(hold, {kPlace, "no marker"}, here);
	assert(Held(hold, here, nullptr));
	assert(Held(hold, {kPlaceMove - 1, 0, 7}, nullptr));
	assert(Held(hold, {1000, 1000, 7}, nullptr));
	assert(!Held(hold, {kPlaceMove + 1, 0, 7}, nullptr) && hold.kind == kNone);
	Note(hold, {kPlace, "no marker"}, here);
	assert(!Held(hold, {0, 0, 8}, nullptr));
	//a place hold keeps no clock, time alone never releases it
	Note(hold, {kPlace, "no marker"}, here);
	Tick(hold, 3600);
	assert(Held(hold, here, nullptr));

	Hold session;
	Note(session, {kSession, "no pool"}, here);
	Tick(session, 3600);
	assert(Held(session, {50000, 0, 9}, nullptr));
	session = Hold();
	assert(!Held(session, here, nullptr));

	Hold full;
	Note(full, {kCapacity, "riders full"}, here);
	assert(full.kind == kNone && !Held(full, here, nullptr));
	Note(full, {kNone, nullptr}, here);
	assert(!Held(full, here, nullptr));
	//a place refusal after a transient one keeps the back-off for the next transient
	Hold mixed;
	Note(mixed, {kTransient, "in view"}, here);
	Note(mixed, {kPlace, "no road"}, here);
	assert(!Held(mixed, {0, 0, 8}, nullptr));
	Note(mixed, {kTransient, "in view"}, here);
	assert(Near(mixed.wait, 20));
}

static void Clock()
{
	Hold rolled;
	assert(Near(NextAttempt(40, false, 12, nullptr), 12));
	assert(Near(NextAttempt(40, false, 90, nullptr), 40));
	assert(Near(NextAttempt(40, true, 12, nullptr), 40));
	Note(rolled, {kTransient, "in view"}, {});
	assert(Near(NextAttempt(40, true, 12, &rolled), kBackOffFirst));
	Note(rolled, {kTransient, "in view"}, {});
	Note(rolled, {kTransient, "in view"}, {});
	assert(Near(NextAttempt(30, true, 12, &rolled), 30));
	Hold place;
	Note(place, {kPlace, "no road"}, {});
	assert(Near(NextAttempt(40, true, 12, &place), 40));
	Hold capacity;
	Note(capacity, {kCapacity, "full"}, {});
	assert(Near(NextAttempt(40, true, 12, &capacity), 40));
}

static float Uniform(float lo, float hi) { return lo + (hi - lo) * (float)rand() / (float)RAND_MAX; }

//the 639 minute dev log: the ambient rider skipped for full riders on nearly every attempt while both journey quests
//reached the spawner and were refused for a full traffic limit. the old director waited 10 s after any refusal
struct Cadence {
	unsigned attempts = 0, fired = 0;
	double waited = 0;
};

static Cadence Simulate(bool oldRule, bool journeysReachFire, unsigned seed)
{
	srand(seed);
	constexpr float kTick = 1.0f, kSeconds = 639 * 60.0f;
	Hold journeys[2], ambient;
	Cadence cadence;
	float timer = 0;
	for (float t = 0; t < kSeconds; t += kTick) {
		for (Hold& h : journeys) Tick(h, kTick);
		Tick(ambient, kTick);
		timer -= kTick;
		if (timer > 0) continue;
		cadence.attempts++;
		float next = Uniform(20, 60);
		float populationWait = next;
		for (Hold& h : journeys) {
			if (Held(h, {}, nullptr)) continue;
			if (!journeysReachFire) continue;
			Note(h, {kCapacity, "The traffic limit is already full."}, {});
			populationWait = 10;
		}
		bool anyEligible = rand() % 50 == 0;
		Hold* refused = nullptr;
		if (anyEligible) {
			if (rand() % 2) {
				Note(ambient, {kTransient, "in view"}, {});
				refused = &ambient;
			} else {
				Succeeded(ambient);
				cadence.fired++;
			}
		}
		float wait = oldRule ? (refused ? 10.0f : (std::min)(populationWait, next)) : NextAttempt(next, anyEligible, next + kTick, refused);
		cadence.waited += wait;
		timer = wait;
	}
	return cadence;
}

static void CadenceSimulation()
{
	Cadence before = Simulate(true, true, 7);
	Cadence after = Simulate(false, false, 7);
	//a journey refused at the spawner no longer moves the clock either, even if one slipped past eligibility
	Cadence slipped = Simulate(false, true, 7);
	double mean = after.waited / after.attempts;
	printf("cadence over 639 minutes: before %u attempts at %.1f s, after %u at %.1f s, slipped journeys %u\n", before.attempts,
		before.waited / before.attempts, after.attempts, mean, slipped.attempts);
	assert(before.attempts > 3500 && before.attempts < 3900);
	assert(after.attempts > 880 && after.attempts < 1050);
	assert(mean > 36 && mean < 44);
	assert(slipped.attempts > 880 && slipped.attempts < 1050);
}

int main()
{
	BackOff();
	PlaceAndSession();
	Clock();
	CadenceSimulation();
	return 0;
}
