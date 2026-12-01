#include "../drivables/AiRideEnd.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace Drivables::AiRideEnd;

static Pending Ride(bool reason, bool canStepOff)
{
	Pending ride;
	ride.reason = reason;
	ride.canStepOff = canStepOff;
	return ride;
}

static void EndReasons()
{
	assert(Decide(Ride(false, true)) == kContinue);
	//wedged or arrived with an able rider runs the dismount, then waits for it
	assert(Decide(Ride(true, true)) == kStepOff);
	Pending stepping = Ride(true, true);
	stepping.dismounting = true;
	assert(Decide(stepping) == kContinue);
	//driver lost, dead mount or swim depth leave nobody to step off
	assert(Decide(Ride(true, false)) == kStop);
	stepping.canStepOff = false;
	assert(Decide(stepping) == kStop);
	Pending hold = Ride(true, true);
	hold.holdAtDestination = hold.intentEnabled = hold.arrival = true;
	assert(Decide(hold) == kHold);
	hold.canStepOff = false;
	assert(Decide(hold) == kHold);
	hold.driverLost = true;
	assert(Decide(hold) == kStop);
	hold.driverLost = false;
	hold.arrival = false;
	assert(Decide(hold) == kStop);
	//a hard reason at a held destination ends the ride, only an arrival holds
	Pending wedged = Ride(true, true);
	wedged.holdAtDestination = wedged.intentEnabled = true;
	assert(Decide(wedged) == kStepOff);
	wedged.canStepOff = false;
	assert(Decide(wedged) == kStop);
	Pending hotkey = Ride(true, true);
	hotkey.arrival = true;
	assert(Decide(hotkey) == kStepOff);
	assert(kArrivedReason[0] == 'a' && kArrivedReason == &kArrivedReason[0]);

	constexpr unsigned char kArrived = 0, kAborted = 1, kStopped = 2, kDriverLost = 3, kWrecked = 4;
	assert(ResolveReason(kStopped, true) == kArrived);
	assert(ResolveReason(kStopped, false) == kAborted);
	assert(ResolveReason(kDriverLost, true) == kDriverLost);
	assert(ResolveReason(kWrecked, false) == kWrecked);
	assert(Careens(kDriverLost) && !Careens(kAborted) && !Careens(kArrived));
}

static void Capability()
{
	Pair horse;
	horse.livingMount = horse.riderSeated = horse.riderAlive = horse.mountAlive = true;
	assert(CanStepOff(horse));
	Pair bicycle = horse;
	bicycle.livingMount = false;
	assert(!CanStepOff(bicycle));
	Pair climbing = horse;
	climbing.climbing = true;
	assert(!CanStepOff(climbing));
	Pair riderDead = horse;
	riderDead.riderAlive = false;
	assert(!CanStepOff(riderDead));
	Pair mountDead = horse;
	mountDead.mountAlive = false;
	assert(!CanStepOff(mountDead));
	Pair swimming = horse;
	swimming.submerged = true;
	assert(!CanStepOff(swimming));
	Pair unseated = horse;
	unseated.riderSeated = false;
	assert(!CanStepOff(unseated));
	//a vehicle's rider gets out at the end of a pull up, never on an end reason alone
	Pair car = bicycle;
	car.pullingUp = true;
	assert(CanStepOff(car));
	Pair wrecked = car;
	wrecked.mountAlive = false;
	assert(!CanStepOff(wrecked));
	Pair driverless = car;
	driverless.riderAlive = false;
	assert(!CanStepOff(driverless));
	Pair stepping = horse;
	stepping.pullingUp = true;
	assert(CanStepOff(stepping));
}

static void Handover()
{
	assert(HandsOver({ true, true, false }));
	assert(!HandsOver({ true, true, true }));
	assert(!HandsOver({ true, false, false }));
	assert(!HandsOver({ false, true, false }));
	assert(!HandsOver({ true, true, false, true }));
	//restrained by an npc's ride is takeable, restrained by anything else is not
	assert(Takeable(false, true, true));
	assert(!Takeable(false, true, false));
	assert(!Takeable(false, false, true));
	assert(Takeable(true, false, false));
	assert(ClaimsEnd(true, false) && !ClaimsEnd(true, true) && !ClaimsEnd(false, false));
	//the handover mounts only a living player on foot near the ride, never one already riding or mounting
	Claimant player{ true, true, false, false, true, 150.0f };
	assert(HandoverFires(player));
	Claimant c = player; c.riding = true; assert(!HandoverFires(c));
	c = player; c.mounting = true; assert(!HandoverFires(c));
	c = player; c.alive = false; assert(!HandoverFires(c));
	c = player; c.sameSpace = false; assert(!HandoverFires(c));
	c = player; c.present = false; assert(!HandoverFires(c));
	c = player; c.distance = kHandoverReach; assert(HandoverFires(c));
	c = player; c.distance = 2000.0f; assert(!HandoverFires(c));
	//the player takes the nearer side, the ini can force the right, a handing over rider takes the other
	assert(PlayerMountsRight(false, 400, 100) && !PlayerMountsRight(false, 100, 400) && PlayerMountsRight(true, 100, 400));
	assert(StepOffRight(false, true, false) && !StepOffRight(true, true, true));
	assert(StepOffRight(true, false, true) && !StepOffRight(false, false, false));
}

static void Placement()
{
	const float heading = 0.7f;
	Point ride = { 1000, 2000, 300 };
	Point stand = { 1040, 2010, 296 };
	Exit stood = Choose(true, stand, 1.2f, ride, heading, 130);
	assert(stood.stood && stood.yaw == 1.2f);
	assert(stood.at.x == stand.x && stood.at.y == stand.y && stood.at.z == stand.z + kStandLift);
	//an immediate stop of a living mount stands on the same point a clip would leave
	Exit side = Choose(false, stand, 1.2f, ride, heading, 130);
	assert(!side.stood);
	float dx = side.at.x - ride.x, dy = side.at.y - ride.y;
	assert(std::fabs(std::sqrt(dx * dx + dy * dy) - (130 + kSideClearance)) < 0.01f);
	assert(std::fabs(dx * std::sin(heading) + dy * std::cos(heading)) < 0.01f);
	assert(side.at.z == ride.z + kSideLift);
	//a rider parked at saddle height or 380 above a car never decides the release height
	Exit gone = Choose(false, stand, 0, ride, heading, 130);
	assert(gone.at.z > ride.z);

	assert(Settle(301, false, 0, false, 0) == 301);
	for (float ground = -400; ground <= 400; ground += 7.5f) {
		float z = Settle(stood.at.z, true, ground, false, 0);
		assert(z >= ground && std::fabs(z - (ground + kStandLift)) < 0.001f);
		float wet = Settle(stood.at.z, true, ground, true, ground + 60);
		assert(wet >= ground + 60);
		float dry = Settle(stood.at.z, true, ground, true, ground - 60);
		assert(std::fabs(dry - (ground + kStandLift)) < 0.001f);
	}
	assert(Settle(10, false, 0, true, 50) == 50 + kStandLift);
	assert(Settle(10, true, NAN, false, 0) == 10);
}

int main()
{
	EndReasons();
	Capability();
	Handover();
	Placement();
	std::puts("ai ride end: end reasons, step-off capability and release placement passed");
	return 0;
}
