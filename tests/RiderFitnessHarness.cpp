#include "../dynamics/RiderFitnessPolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace RiderFitness;

static bool Near(float a, float b, float tolerance = 0.005f) { return std::fabs(a - b) <= tolerance; }

static Profile Bicycle()
{
	Profile p;
	p.loadFree = 50; p.maxLoad = 1000; p.speedLoss = 0.7f; p.handlingLoss = 0.6f;
	p.driveLegs = 1; p.steerArms = 0.6f; p.massKg = 30; p.wheeled = true;
	return p;
}

static Factors Load(const Profile& p, float load, const Settings& s = Settings())
{
	Body body;
	body.load = load;
	return Evaluate(s, p, body, nullptr);
}

int main()
{
	Profile bike = Bicycle();
	Factors free = Load(bike, 50);
	assert(free.topSpeed == 1 && free.accel == 1 && free.steer == 1 && free.refusal == kNone);
	assert(Near(Load(bike, 250).topSpeed, 0.853f) && Near(Load(bike, 250).accel, 0.874f));
	assert(Near(Load(bike, 500).topSpeed, 0.668f) && Near(Load(bike, 500).accel, 0.716f));
	Factors edge = Load(bike, 999.9f);
	assert(edge.refusal == kNone && Near(edge.topSpeed, 0.30f) && Near(edge.accel, 0.40f));
	assert(Load(bike, 1000).refusal == kLoad && Load(bike, 1500).refusal == kLoad);
	{
		Profile draught = bike;
		draught.cartFree = 400; draught.cartStall = 3000;
		Body cart;
		cart.drawn = 400;
		assert(Near(Evaluate(Settings(), draught, cart, nullptr).topSpeed, 1));
		cart.drawn = 1700;
		Factors half = Evaluate(Settings(), draught, cart, nullptr);
		assert(Near(half.topSpeed, 0.5f) && Near(half.cartTop, 0.5f) && !half.cartStalled && half.refusal == kNone);
		cart.drawn = 8000;
		Factors stalled = Evaluate(Settings(), draught, cart, nullptr);
		assert(stalled.topSpeed == 0 && stalled.cartStalled && stalled.refusal == kNone && Near(stalled.staminaDrain, 2));
		assert(Evaluate(Settings(), bike, cart, nullptr).topSpeed == 1);
	}
	assert(Near(Load(bike, 1000).staminaDrain, 2.0f) && Load(bike, 50).staminaDrain == 1);

	Profile motorbike;
	motorbike.loadFree = 150; motorbike.speedLoss = 0.3f; motorbike.handlingLoss = 0.3f; motorbike.wheeled = true;
	Factors heavy = Load(motorbike, 5000);
	assert(heavy.refusal == kNone && Near(heavy.topSpeed, 0.70f) && Near(heavy.accel, 0.70f));

	Profile golf, sedan, truck;
	golf.massKg = 350; sedan.massKg = 1500; truck.massKg = 6000;
	golf.wheeled = sedan.wheeled = truck.wheeled = true;
	assert(Near(Load(golf, 1000).topSpeed, 0.806f) && Near(Load(sedan, 1000).topSpeed, 0.955f));
	assert(Near(Load(truck, 1000).topSpeed, 0.989f) && Load(golf, 1000).accel == 1);
	assert(Near(Load(golf, 5000).topSpeed, 0.75f) && Load(golf, 5000).refusal == kNone);
	Profile plane;
	plane.massKg = 1800;
	assert(Load(plane, 1000).topSpeed == 1);

	Settings off;
	off.load = false;
	Factors ignored = Load(bike, 5000, off);
	assert(ignored.topSpeed == 1 && ignored.refusal == kNone);

	Profile chair;
	chair.driveArms = 1; chair.steerArms = 1;
	Body oneLeg;
	oneLeg.leftLeg = 0;
	Factors limp = Evaluate(Settings(), bike, oneLeg, nullptr);
	assert(Near(limp.drive, 0.5f) && Near(limp.accel, 0.5f) && Near(limp.topSpeed, 0.707f));
	assert(limp.refusal == kNone && limp.riderHurt && limp.legHurt && !limp.armHurt);
	Body scratched;
	scratched.leftLeg = 0.9f;
	assert(!Evaluate(Settings(), bike, scratched, nullptr).riderHurt);
	assert(!Evaluate(Settings(), chair, oneLeg, nullptr).riderHurt);
	assert(Near(Load(bike, 250).loadTop, 0.853f) && Load(bike, 50).loadTop == 1);
	Body noLegs = oneLeg;
	noLegs.rightLeg = 0;
	assert(Evaluate(Settings(), bike, noLegs, nullptr).refusal == kLegs);
	Settings noLimbs;
	noLimbs.limbs = false;
	assert(Evaluate(noLimbs, bike, noLegs, nullptr).drive == 1);

	Body noArms;
	noArms.leftArm = noArms.rightArm = 0;
	Factors wobbly = Evaluate(Settings(), bike, noArms, nullptr);
	assert(wobbly.refusal == kNone && Near(wobbly.steer, 0.4f) && Near(wobbly.wobble, 0.6f));
	assert(wobbly.armHurt && !wobbly.legHurt);
	assert(Evaluate(Settings(), chair, noArms, nullptr).refusal == kArms);
	assert(Evaluate(Settings(), chair, noLegs, nullptr).refusal == kNone);

	Profile horse;
	horse.loadFree = 150; horse.maxLoad = 1000; horse.speedLoss = 0.5f; horse.handlingLoss = 0.4f;
	horse.steerArms = 0.5f; horse.mountLegs = 1;
	Mount lame;
	lame.present = true;
	lame.legs[0] = 0;
	Factors lameRide = Evaluate(Settings(), horse, Body(), &lame);
	assert(Near(lameRide.drive, 0.75f) && lameRide.refusal == kNone);
	lame.legs[1] = 0;
	assert(Near(Evaluate(Settings(), horse, Body(), &lame).drive, 0.5f));
	lame.legs[2] = lame.legs[3] = 0;
	assert(Evaluate(Settings(), horse, Body(), &lame).refusal == kMountLegs);
	assert(Evaluate(Settings(), horse, noLegs, nullptr).refusal == kNone);

	Body bad;
	bad.load = NAN; bad.leftLeg = NAN;
	Factors safe = Evaluate(Settings(), bike, bad, nullptr);
	assert(std::isfinite(safe.topSpeed) && std::isfinite(safe.accel) && safe.refusal == kNone);

	float phase = 0, peak = 0;
	for (int i = 0; i < 600; ++i) {
		float w = Wobble(phase, 1, 6, 1.0f / 60);
		if (std::fabs(w) > peak) peak = std::fabs(w);
	}
	assert(peak > 0.2f && peak <= 0.35f);
	phase = 0;
	assert(Wobble(phase, 1, 0, 1.0f / 60) == 0 && Wobble(phase, 0, 6, 1.0f / 60) == 0);
	std::puts("RiderFitnessHarness ok");
	return 0;
}
