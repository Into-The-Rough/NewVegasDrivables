#include "drivables/UnderFire.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>

using namespace Drivables;
using namespace Drivables::UnderFire;

static void Rolling()
{
	//equal thirds, the edges belong to the next third, out of range rolls fall in the nearest
	assert(Roll(0.0) == kFlee && Roll(0.3333) == kFlee && Roll(-1.0) == kFlee);
	assert(Roll(1.0 / 3) == kHunt && Roll(0.5) == kHunt && Roll(0.6666) == kHunt);
	assert(Roll(2.0 / 3) == kStepOut && Roll(0.999) == kStepOut && Roll(1.0) == kStepOut && Roll(7.0) == kStepOut);
	int counts[4] = {};
	for (int i = 0; i < 3000; i++) counts[Roll((i + 0.5) / 3000.0)]++;
	assert(counts[kUnrolled] == 0 && counts[kFlee] == 1000 && counts[kHunt] == 1000 && counts[kStepOut] == 1000);
	assert(!strcmp(Name(kFlee), "flees") && !strcmp(Name(kHunt), "hunts") && !strcmp(Name(kStepOut), "steps out"));
	//a ride that tows never hunts, it halves its roll between fleeing and stepping out
	int towing[4] = {};
	for (int i = 0; i < 3000; i++) towing[Roll((i + 0.5) / 3000.0, true)]++;
	assert(towing[kHunt] == 0 && towing[kUnrolled] == 0 && towing[kFlee] == 1500 && towing[kStepOut] == 1500);
	assert(Roll(-1.0, true) == kFlee && Roll(7.0, true) == kStepOut && Roll(0.5, true) == kStepOut);
	//a timid driver flees whether or not it tows, a bold one that tows never hunts
	assert(Answer(1.0f, 0.9, true) == kFlee && Answer(3.0f, 0.5, true) == kStepOut && Answer(3.0f, 0.5, false) == kHunt);
}

static void Once()
{
	//a passive car rolls the first time it is hit, never again once it has an answer
	assert(Rolls(kUnrolled, true, false, false));
	for (Response r : {kFlee, kHunt, kStepOut}) assert(!Rolls(r, true, false, false));
	//no hit, a hostile ride or an exposed rider never rolls
	assert(!Rolls(kUnrolled, false, false, false));
	assert(!Rolls(kUnrolled, true, true, false));
	assert(!Rolls(kUnrolled, true, false, true));
	//the roll as the update drives it: a second hit keeps the first answer whatever the next roll would say
	for (double first : {0.1, 0.5, 0.9}) {
		Response response = kUnrolled;
		int rolls = 0;
		for (double next : {first, 0.1, 0.5, 0.9, 0.0}) {
			if (Rolls(response, true, false, false)) {
				response = Roll(next);
				rolls++;
			}
		}
		assert(rolls == 1 && response == Roll(first));
	}
}

static void Seat()
{
	//flee and hunt keep the wheel under fire, step out leaves it
	assert(!LeavesSeat(kFlee, true, false, false));
	assert(!LeavesSeat(kHunt, true, false, false));
	assert(LeavesSeat(kStepOut, true, false, false));
	//an exposed passive rider leaves under fire whatever it rolled, it never rolls
	assert(LeavesSeat(kUnrolled, true, false, true));
	//a hostile driver leaves only on its hull share, an unhit ride never leaves for fire
	for (Response r : {kUnrolled, kFlee, kHunt, kStepOut}) {
		assert(!LeavesSeat(r, true, true, false) && !LeavesSeat(r, true, true, true));
		assert(!LeavesSeat(r, false, false, false) && !LeavesSeat(r, false, false, true));
	}
	//only a fleeing driver refuses to turn its fight into a hunt, and only it drives harder
	assert(!HuntsFight(kFlee, true) && HuntsFight(kHunt, true) && HuntsFight(kStepOut, true) && HuntsFight(kUnrolled, true));
	//a passive driver in a fight it was never shot in keeps its trip, only the rolled hunt leaves it
	assert(!HuntsFight(kFlee, false) && HuntsFight(kHunt, false) && !HuntsFight(kStepOut, false) && !HuntsFight(kUnrolled, false));
	assert(Aggression(kFlee) == kFleeAggression && kFleeAggression > 1.0f);
	assert(Aggression(kHunt) == 1.0f && Aggression(kStepOut) == 1.0f && Aggression(kUnrolled) == 1.0f);
}

static void Fleeing()
{
	const float pi = 3.14159265f;
	//heading 0 drives +y: an attacker behind keeps the heading, one ahead turns the ride about
	assert(FleeBearing(0, 0, 0, 0, -500) == 0);
	assert(fabsf(FleeBearing(0, 0, 0, 0, 500) - pi) < 1e-5f);
	//heading pi/2 drives +x
	assert(FleeBearing(pi / 2, 1000, 0, 0, 0) == pi / 2);
	assert(fabsf(FleeBearing(pi / 2, 1000, 0, 2000, 0) - 1.5f * pi) < 1e-5f);
	//the point lies the flee distance out on the bearing, further from the attacker than the ride
	for (float heading : {0.0f, 0.7f, 2.0f, -2.5f}) {
		for (float ax : {-800.0f, 0.0f, 900.0f}) {
			float ay = 600.0f, x = 100, y = 200;
			RideDestinations::Destination d = FleePoint(0x14, x, y, 50, FleeBearing(heading, x, y, ax, ay));
			assert(d.refID == 0x14 && d.z == 50 && d.radius == kFleeArrival);
			float run = sqrtf((d.x - x) * (d.x - x) + (d.y - y) * (d.y - y));
			assert(fabsf(run - kFleeDistance) < 1.0f);
			float before = (x - ax) * (x - ax) + (y - ay) * (y - ay);
			float after = (d.x - ax) * (d.x - ax) + (d.y - ay) * (d.y - ay);
			assert(after > before);
			//bound, not yet reached, reached at its radius
			assert(!RideDestinations::Arrived(d, x, y) && RideDestinations::Arrived(d, d.x, d.y + kFleeArrival * 0.99f));
		}
	}
}

int main()
{
	for (float confidence : {0.0f, 1.0f}) {
		for (bool exposed : {false, true})
			for (bool hostile : {false, true}) {
				assert(Answers(kUnrolled, true, hostile, exposed, confidence));
				assert(!Answers(kFlee, true, hostile, exposed, confidence));
				assert(!Answers(kUnrolled, false, hostile, exposed, confidence));
				for (double roll : {0.0, .5, 1.0}) assert(Answer(confidence, roll) == kFlee);
				assert(!LeavesSeat(kFlee, true, hostile, exposed));
			}
	}
	for (float confidence : {2.0f, 3.0f, 4.0f, -1.0f, std::numeric_limits<float>::quiet_NaN()}) {
		assert(!Answers(kUnrolled, true, false, true, confidence));
		assert(!Answers(kUnrolled, true, true, false, confidence));
		assert(Answer(confidence, .5) == kHunt);
	}
	assert(Pace(12, 35, 0, false) == 24);
	assert(Pace(12, 18, 0, false) == 18);
	assert(Pace(4, 12, 9, true) == 9);
	assert(Pace(4, 7, 9, true) == 7);
	assert(Pace(4, 12, 0, true) == 8);
	Rolling();
	Once();
	Seat();
	Fleeing();
	puts("under fire: equal thirds rolled once, seat kept for flee and hunt, flee point away from the attacker");
	return 0;
}
