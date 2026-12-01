#include "drivables/RideStop.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace Drivables::RideStop;

static Situation Car(Reason reason, float speed, float confidence)
{
	Situation s;
	s.kind = Kind::Car;
	s.reason = reason;
	s.speed = speed;
	s.confidence = confidence;
	return s;
}

static void Kinds()
{
	assert(Classify({}) == Kind::Car);
	Flags f;
	f.tracked = true;
	assert(Classify(f) == Kind::Tracked);
	f.twoWheeler = true;
	assert(Classify(f) == Kind::TwoWheeler);
	f.hopper = true;
	assert(Classify(f) == Kind::Hopper);
	f.hover = true;
	assert(Classify(f) == Kind::Hover);
	f.boat = true;
	assert(Classify(f) == Kind::Boat);
	//a vtol, rotorcraft or balloon is a hover shell, it flies first
	f.aircraft = true;
	assert(Classify(f) == Kind::Aircraft);
	f.livingMount = true;
	assert(Classify(f) == Kind::Mount);
	for (Kind k : {Kind::Car, Kind::Tracked, Kind::TwoWheeler, Kind::Mount, Kind::Hover, Kind::Hopper, Kind::Boat, Kind::Aircraft})
		assert(Name(k)[0]);
}

static void Styles()
{
	//calm stops coast, whatever the speed or nerve
	for (float v : {0.0f, 5.0f, 30.0f})
		for (float c : {0.0f, 2.0f, 4.0f}) assert(Choose(Car(Reason::Calm, v, c)).style == Style::Coast);
	//urgent and slow brakes, the boundary itself slides
	assert(Choose(Car(Reason::Urgent, kSlideSpeed - .01f, 4)).style == Style::Brake);
	assert(!strcmp(Choose(Car(Reason::Urgent, 2, 4)).why, "slow"));
	assert(Choose(Car(Reason::Urgent, kSlideSpeed, 4)).style == Style::Slide);
	assert(Choose(Car(Reason::Urgent, NAN, 4)).style == Style::Brake);
	//nerve: Brave and Foolhardy slide clean, Average and below overcook
	assert(Choose(Car(Reason::Urgent, 20, 3)).style == Style::Slide);
	assert(Choose(Car(Reason::Urgent, 20, 4)).style == Style::Slide);
	assert(Choose(Car(Reason::Urgent, 20, 2)).style == Style::Overcooked);
	assert(Choose(Car(Reason::Urgent, 20, 1)).style == Style::Overcooked);
	assert(Choose(Car(Reason::Urgent, 20, 0)).style == Style::Overcooked);
	assert(Choose(Car(Reason::Urgent, 20, NAN)).style == Style::Overcooked);

	//what must not slide brakes and says why
	struct Case {
		void (*set)(Situation&);
		const char* why;
	};

	Case blocked[] = {
		{[](Situation& s) { s.tows = true; }, "towing"},
		{[](Situation& s) { s.room = kSlideRoom - 1; }, "a ride close by"},
		{[](Situation& s) { s.exposed = true; }, "an exposed rider"},
		{[](Situation& s) { s.grounded = false; }, "airborne"},
		{[](Situation& s) { s.kind = Kind::TwoWheeler; }, "two wheels"},
		{[](Situation& s) { s.kind = Kind::Tracked; }, "skid steered"},
		{[](Situation& s) { s.kind = Kind::Hover; }, "off its tyres"},
		{[](Situation& s) { s.kind = Kind::Hopper; }, "off its tyres"},
	};
	for (const Case& c : blocked) {
		Situation s = Car(Reason::Urgent, 25, 4);
		c.set(s);
		Choice choice = Choose(s);
		assert(choice.style == Style::Brake && !strcmp(choice.why, c.why));
	}
	Situation roomy = Car(Reason::Urgent, 25, 4);
	roomy.room = kSlideRoom;
	assert(Choose(roomy).style == Style::Slide);
	//a mount reins in for every reason, never coasting, sliding or ending where it is
	for (Reason r : {Reason::Calm, Reason::Urgent}) {
		Situation horse = Car(r, 15, 4);
		horse.kind = Kind::Mount;
		horse.upright = horse.grounded = false;
		assert(Choose(horse).style == Style::Brake);
	}
	//an aircraft or an overturned vehicle cannot pull up
	for (Reason r : {Reason::Calm, Reason::Urgent}) {
		Situation air = Car(r, 40, 4);
		air.kind = Kind::Aircraft;
		assert(Choose(air).style == Style::Immediate);
		Situation rolled = Car(r, 5, 4);
		rolled.upright = false;
		assert(Choose(rolled).style == Style::Immediate && !strcmp(Choose(rolled).why, "rolled over"));
	}
	//a boat has no brakes, it throttles off and drifts
	Situation boat = Car(Reason::Urgent, 20, 4);
	boat.kind = Kind::Boat;
	assert(Choose(boat).style == Style::Coast);
	//two wheels and the rest coast when calm
	Situation bike = Car(Reason::Calm, 20, 4);
	bike.kind = Kind::TwoWheeler;
	assert(Choose(bike).style == Style::Coast);
	for (Style s : {Style::Immediate, Style::Brake, Style::Coast, Style::Slide, Style::Overcooked}) assert(Name(s)[0]);
	assert(!strcmp(Name(Reason::Urgent), "urgent") && !strcmp(Name(Reason::Calm), "calm"));
}

static void Deadlines()
{
	//a mount's pull up keeps its four seconds up to a sprint
	assert(Deadline(Style::Brake, 0) == kBrakeTimeout && Deadline(Style::Brake, 15) == kBrakeTimeout);
	//a fast ride gets the time its least deceleration needs
	assert(std::fabs(Deadline(Style::Brake, 30) - 30 / kBrakeLeast) < 1e-4f);
	assert(Deadline(Style::Coast, 5) == kCoastTimeout && Deadline(Style::Coast, 30) > kCoastTimeout);
	assert(Deadline(Style::Slide, 10) == kSlideTimeout && Deadline(Style::Overcooked, 30) > kSlideTimeout);
	assert(Deadline(Style::Brake, NAN) == kBrakeTimeout && Deadline(Style::Coast, -3) == kCoastTimeout);
	Plan plan = Begin({Style::Brake, ""}, Kind::Car, Reason::Urgent, 30);
	assert(plan.style == Style::Brake && plan.kind == Kind::Car && plan.reason == Reason::Urgent);
	assert(plan.deadline == Deadline(Style::Brake, 30) && plan.seconds == 0 && plan.clipSeconds == 0);
	//stopped below the speed, or out of time
	assert(PulledUp(plan, kStoppedSpeed - .01f, 0) && !PulledUp(plan, kStoppedSpeed, 0));
	assert(!PulledUp(plan, NAN, 1) && PulledUp(plan, NAN, plan.deadline + .01f));
	assert(!TimedOut(plan, plan.deadline) && TimedOut(plan, plan.deadline + .01f));
	//a clip ends when it stops playing or overruns, never sooner than the floor
	plan.clipSeconds = 1.73f;
	assert(ClipDeadline(1.73f) == kClipTimeout && ClipDeadline(4) == 4 + kClipGrace && ClipDeadline(NAN) == kClipTimeout);
	assert(ClipOver(plan, false, 0) && !ClipOver(plan, true, 2.9f) && ClipOver(plan, true, 3.01f));
	//the default plan is a mount reined in, as a stage set without one has always pulled up
	Plan legacy;
	assert(legacy.kind == Kind::Mount && legacy.style == Style::Brake && legacy.deadline == kBrakeTimeout);
}

static void Inputs()
{
	Plan horse;
	auto c = Drive(horse, 1, .8f);
	assert(c.brake == 1 && c.throttle == 0 && c.handbrake == 0 && c.steer == 0);
	auto h = Hold(horse);
	assert(h.brake == 0 && h.handbrake == 0 && h.steer == 0 && h.throttle == 0);

	Plan brake = Begin({Style::Brake, ""}, Kind::Car, Reason::Urgent, 8);
	c = Drive(brake, .5f, .4f);
	assert(c.brake == 1 && c.handbrake == 0 && c.throttle == 0 && c.steer == .4f);
	assert(Drive(brake, 0, 5).steer == 1 && Drive(brake, 0, NAN).steer == 0);
	h = Hold(brake);
	assert(h.brake == 1 && h.handbrake == 1 && h.throttle == 0 && h.steer == 0);

	Plan coast = Begin({Style::Coast, ""}, Kind::Car, Reason::Calm, 8);
	c = Drive(coast, 3, -.2f);
	assert(c.throttle == 0 && c.brake == kCoastBrake && c.brake < .5f && c.handbrake == 0 && c.steer == -.2f);

	//a clean slide: brake in, then the handbrake with a little steer to the kerb, then straight and locked
	Plan slide = Begin({Style::Slide, ""}, Kind::Car, Reason::Urgent, 20);
	c = Drive(slide, 0, 0);
	assert(c.brake == kSlideEntryBrake && c.handbrake == 0 && c.steer == 0);
	c = Drive(slide, kSlideEntry * .5f, -1);
	assert(c.handbrake == 0 && std::fabs(c.steer - kKerbSide * kSlideSteer * .5f) < 1e-5f);
	c = Drive(slide, kSlideEntry + .01f, -1);
	assert(c.handbrake == 1 && c.brake == 0 && c.steer == kKerbSide * kSlideSteer && c.throttle == 0);
	c = Drive(slide, kSlideEntry + kSlideHold + .01f, -1);
	assert(c.handbrake == 1 && c.brake == 1 && c.steer == 0);
	//overcooked: steers harder and holds longer, and still turns while it skids to a stop
	Plan over = Begin({Style::Overcooked, ""}, Kind::Car, Reason::Urgent, 20);
	c = Drive(over, kSlideEntry + kSlideHold + .01f, 0);
	assert(c.handbrake == 1 && c.brake == 0 && std::fabs(c.steer) > kSlideSteer);
	c = Drive(over, kSlideEntry + kOvercookedHold + .01f, 0);
	assert(c.handbrake == 1 && c.brake == 1 && c.steer == kKerbSide * kOvercookedSteer * kOvercookedTrail);
	assert(kOvercookedHold > kSlideHold && kOvercookedSteer > kSlideSteer);
	//every input stays in range
	for (Style s : {Style::Brake, Style::Coast, Style::Slide, Style::Overcooked})
		for (float t = 0; t < 8; t += .05f) {
			Controls k = Drive(Begin({s, ""}, Kind::Car, Reason::Urgent, 20), t, 2);
			assert(k.throttle == 0 && k.brake >= 0 && k.brake <= 1 && k.handbrake >= 0 && k.handbrake <= 1);
			assert(k.steer >= -1 && k.steer <= 1);
		}
}

static void Overturning()
{
	Plan car = Begin({Style::Overcooked, ""}, Kind::Car, Reason::Urgent, 20);
	assert(CutShort(car, true) && !CutShort(car, false));
	Plan horse;
	assert(!CutShort(horse, true));
}

//the stage machine as the runtime steps it: a speed that falls as the controls brake, a clip of a given length
static float Replay(Plan plan, float speed, float decel, float clip, float clipRuns, bool& timedOut, unsigned& stage)
{
	stage = kPullingUp;
	float timer = 0, dt = 1.0f / 60;
	timedOut = false;
	for (int f = 0; f < 6000 && stage != kDone; ++f) {
		timer += dt;
		plan.seconds += dt;
		if (stage == kPullingUp && PulledUp(plan, speed, timer)) {
			timedOut = TimedOut(plan, timer);
			stage = clip > 0 ? kClip : kDone;
			timer = 0;
			plan.clipSeconds = clip;
		} else if (stage == kClip && ClipOver(plan, timer < clipRuns, timer))
			stage = kDone;
		if (stage == kPullingUp) speed = std::fmax(0.0f, speed - decel * Drive(plan, timer, 0).brake * dt);
	}
	return plan.seconds;
}

static void Stages()
{
	bool timedOut = false;
	unsigned stage = 0;
	//a car braking hard from the slide boundary stops well inside its time and ends with no clip
	float t = Replay(Begin({Style::Brake, ""}, Kind::Car, Reason::Urgent, 10), 10, 7, 0, 0, timedOut, stage);
	assert(stage == kDone && !timedOut && t < 2);
	//a ride that cannot slow still ends, on its deadline
	t = Replay(Begin({Style::Brake, ""}, Kind::Car, Reason::Urgent, 10), 10, 0, 0, 0, timedOut, stage);
	assert(stage == kDone && timedOut && t > kBrakeTimeout && t < kBrakeTimeout + .1f);
	//a mount's clip plays to its end, a stuck clip ends on the clip deadline
	t = Replay(Plan(), 0, 0, 1.73f, 1.73f, timedOut, stage);
	assert(stage == kDone && t > 1.73f && t < 1.8f);
	t = Replay(Plan(), 0, 0, 1.73f, 100, timedOut, stage);
	assert(stage == kDone && t > kClipTimeout && t < kClipTimeout + .1f);
}

static void Exits()
{
	//an urgent exit hurries the clip, a calm one plays it as authored
	assert(ClipRate(Reason::Urgent) == kUrgentClipRate && ClipRate(Reason::Calm) == kCalmClipRate);
	assert(kUrgentClipRate > kCalmClipRate && kCalmClipRate == 1.0f);
	//the crew opens once the ride is slow or has pulled up, never while it rolls at speed
	assert(!CrewOpens(kCrewExitSpeed, false) && CrewOpens(kCrewExitSpeed - .01f, false));
	assert(CrewOpens(20, true) && !CrewOpens(NAN, false) && CrewOpens(NAN, true));
	assert(kCrewExitSpeed > kStoppedSpeed);
	//passengers a stagger apart
	Plan plan;
	assert(!PassengerDue(plan));
	plan.crewOpen = true;
	assert(PassengerDue(plan));
	plan.crewOut = 1;
	assert(!PassengerDue(plan));
	plan.crewClock = kCrewStagger;
	assert(PassengerDue(plan));
	plan.crewOut = 2;
	assert(!PassengerDue(plan));
	//the driver goes last: stopped, the crew out, a stagger after the last of it
	Plan driver;
	assert(!DriverDue(driver, 0, false));
	driver.stopped = true;
	assert(DriverDue(driver, 0, false) && !DriverDue(driver, 1, false) && DriverDue(driver, 1, true));
	driver.crewOpen = true;
	driver.crewOut = 2;
	driver.crewClock = kCrewStagger;
	assert(!DriverDue(driver, 0, false));
	driver.crewClock = 2 * kCrewStagger;
	assert(DriverDue(driver, 0, false));
	driver.stopped = false;
	assert(!DriverDue(driver, 0, true));
}

static void Flourish()
{
	Plan mount = Begin({Style::Brake, ""}, Kind::Mount, Reason::Calm, 2);
	Arrive(mount, kArrivalRearChance);
	assert(mount.flourish == kNoFlourish);
	Arrive(mount, -1);
	assert(mount.flourish == kNoFlourish);
	Arrive(mount, kArrivalRearChance - .001f);
	assert(mount.flourish == kFlourishDue);
	Plan urgent = Begin({Style::Brake, ""}, Kind::Mount, Reason::Urgent, 2);
	Arrive(urgent, 0);
	Plan car = Begin({Style::Coast, ""}, Kind::Car, Reason::Calm, 2);
	Arrive(car, 0);
	assert(urgent.flourish == kNoFlourish && car.flourish == kNoFlourish);
	bool ask = true;
	assert(!Flourishing(car, true, .1f, ask) && !ask && car.flourish == kNoFlourish);
	assert(Flourishing(mount, false, .1f, ask) && ask && mount.flourish == kFlourishDue);
	assert(Flourishing(mount, false, .1f, ask) && !ask);
	assert(Flourishing(mount, false, .1f, ask) && !ask);
	assert(Flourishing(mount, false, .1f, ask) && ask);
	assert(Flourishing(mount, true, .5f, ask) && !ask && mount.flourish == kFlourishPlaying);
	assert(Flourishing(mount, true, 9, ask) && !ask);
	assert(!Flourishing(mount, false, .1f, ask) && !ask && mount.flourish == kFlourishOver);
	assert(!Flourishing(mount, true, .1f, ask) && mount.flourish == kFlourishOver);
	Plan waits = Begin({Style::Brake, ""}, Kind::Mount, Reason::Calm, 2);
	Arrive(waits, 0);
	assert(Flourishing(waits, false, kFlourishWait - .1f, ask) && ask);
	assert(Flourishing(waits, false, .2f, ask));
	assert(!Flourishing(waits, false, .2f, ask) && !ask && waits.flourish == kFlourishOver);
	unsigned asks = 0;
	Plan pulses = Begin({Style::Brake, ""}, Kind::Mount, Reason::Calm, 2);
	Arrive(pulses, 0);
	while (Flourishing(pulses, false, 1.0f / 60, ask)) asks += ask;
	assert(asks == 5);
}

int main()
{
	Kinds();
	Styles();
	Deadlines();
	Inputs();
	Overturning();
	Stages();
	Exits();
	Flourish();
	puts("ride stop: kinds, styles and why, deadlines, controls, overturning, stages, clip rates and the crew stagger passed");
	return 0;
}
