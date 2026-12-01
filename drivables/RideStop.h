#pragma once
#include <cmath>
#include <cstdint>

//an ai ride its rider leaves pulls up first, in a style its reason, its speed, its rider's nerve and what it is choose,
//its passengers get out in turn as it slows, then the rider's exit clip plays and the ride ends. the rules are pure over
//what the caller reads

namespace Drivables::RideStop {
	//m/s a ride counts as stopped below
	constexpr float kStoppedSpeed = .3f;
	//m/s from which an urgent stop slides rather than brakes
	constexpr float kSlideSpeed = 10.0f;
	//confidence from which a slide is clean: Brave and Foolhardy
	constexpr float kCleanConfidence = 3.0f;
	//units another driven ride must be beyond for a slide
	constexpr float kSlideRoom = 1500.0f;
	//service brake a coasting ride rolls down on
	constexpr float kCoastBrake = .25f;
	//s of service brake that settles the nose before the handbrake goes on, and that brake
	constexpr float kSlideEntry = .2f;
	constexpr float kSlideEntryBrake = .5f;
	//s the handbrake and steer are held, and that steer, clean and overcooked
	constexpr float kSlideHold = .7f, kSlideSteer = .35f;
	constexpr float kOvercookedHold = 1.2f, kOvercookedSteer = .55f;
	//share of its steer an overcooked slide still holds while it skids to a stop
	constexpr float kOvercookedTrail = .3f;
	//+1 steers right: a slide turns its nose to the kerb of a keep-right road
	constexpr float kKerbSide = 1.0f;
	//s a pull up gives up after at least, and m/s^2 it counts on at worst, so a fast ride gets longer
	constexpr float kBrakeTimeout = 4.0f, kBrakeLeast = 4.0f;
	constexpr float kCoastTimeout = 8.0f, kCoastLeast = 1.5f;
	constexpr float kSlideTimeout = 5.0f, kSlideLeast = 3.5f;
	//s an exit clip runs before the ride ends anyway, at least, and past the clip's own length
	constexpr float kClipTimeout = 3.0f, kClipGrace = 1.0f;
	//m/s below which a stopping ride's passengers start getting out, the ride still rolling to its stop
	constexpr float kCrewExitSpeed = 1.5f;
	//s between one passenger getting out and the next, and between the last of them and the driver
	constexpr float kCrewStagger = .4f;
	//s at the calm pace a passenger's door takes to swing open before they get out, stands open after, and takes to shut
	constexpr float kCrewDoorOpening = .45f, kCrewDoorHeld = .4f, kCrewDoorClosing = .55f;
	//door sides as DoorAnimation's door bits counted from 0
	constexpr unsigned kDoorSides = 4;
	//playback rate of the rider's exit clip, an urgent exit hurries it
	constexpr float kUrgentClipRate = 1.5f, kCalmClipRate = 1.0f;
	//share of calm arrivals whose mount rears before its rider steps down, the s the rider waits for the rear to start
	//and the s between one request for it and the next
	constexpr float kArrivalRearChance = 1.0f / 3.0f, kFlourishWait = 1.5f, kFlourishRetry = .3f;
	//as the plan's flourish
	constexpr uint8_t kNoFlourish = 0, kFlourishDue = 1, kFlourishPlaying = 2, kFlourishOver = 3;

	//as the bank's aiDismountStage
	constexpr uint8_t kRiding = 0, kPullingUp = 1, kClip = 2, kDone = 3;

	enum class Reason : uint8_t {
		Calm, //ran dry, gave up, a package or a companion stepping down
		Urgent //under fire, in combat, bailing out of a failing hull
	};

	enum class Style : uint8_t {
		Immediate, //cannot pull up, the ride ends where it is
		Brake,
		Coast,
		Slide,
		Overcooked
	};

	enum class Kind : uint8_t {
		Car, //four wheels on tyres, a handbrake on the rear axle
		Tracked, //skid steered running gear
		TwoWheeler,
		Mount,
		Hover,
		Hopper,
		Boat,
		Aircraft
	};

	struct Flags {
		bool livingMount = false, aircraft = false, boat = false, hover = false, hopper = false, twoWheeler = false,
			 tracked = false;
	};

	inline Kind Classify(const Flags& f)
	{
		if (f.livingMount) return Kind::Mount;
		if (f.aircraft) return Kind::Aircraft;
		if (f.boat) return Kind::Boat;
		if (f.hover) return Kind::Hover;
		if (f.hopper) return Kind::Hopper;
		if (f.twoWheeler) return Kind::TwoWheeler;
		return f.tracked ? Kind::Tracked : Kind::Car;
	}

	struct Situation {
		Kind kind = Kind::Car;
		Reason reason = Reason::Calm;
		float speed = 0; //m/s
		float confidence = 2;
		bool tows = false;
		bool exposed = false; //a rider sits or stands in the open
		float room = INFINITY; //units to the nearest other driven ride
		bool grounded = true;
		bool upright = true;
	};

	struct Choice {
		Style style = Style::Brake;
		const char* why = "";
	};

	inline Choice Choose(const Situation& s)
	{
		//a mount is reined in whatever the reason, it has no rolling to coast on
		if (s.kind == Kind::Mount) return {Style::Brake, "a living mount reins in"};
		if (s.kind == Kind::Aircraft) return {Style::Immediate, "an aircraft cannot pull up"};
		if (!s.upright) return {Style::Immediate, "rolled over"};
		if (s.kind == Kind::Boat) return {Style::Coast, "a hull has no brakes"};
		if (s.reason == Reason::Calm) return {Style::Coast, "calm"};
		switch (s.kind) {
			case Kind::TwoWheeler: return {Style::Brake, "two wheels"};
			case Kind::Tracked: return {Style::Brake, "skid steered"};
			case Kind::Hover:
			case Kind::Hopper: return {Style::Brake, "off its tyres"};
			default: break;
		}
		if (!(s.speed >= kSlideSpeed)) return {Style::Brake, "slow"};
		if (s.tows) return {Style::Brake, "towing"};
		if (s.room < kSlideRoom) return {Style::Brake, "a ride close by"};
		if (s.exposed) return {Style::Brake, "an exposed rider"};
		if (!s.grounded) return {Style::Brake, "airborne"};
		if (s.confidence >= kCleanConfidence) return {Style::Slide, "confident"};
		return {Style::Overcooked, "unsure"};
	}

	inline float Deadline(Style style, float speed)
	{
		float v = std::isfinite(speed) && speed > 0 ? speed : 0;
		switch (style) {
			case Style::Coast: return std::fmax(kCoastTimeout, v / kCoastLeast);
			case Style::Slide:
			case Style::Overcooked: return std::fmax(kSlideTimeout, v / kSlideLeast);
			default: return std::fmax(kBrakeTimeout, v / kBrakeLeast);
		}
	}

	struct Plan {
		Reason reason = Reason::Calm;
		Style style = Style::Brake;
		Kind kind = Kind::Mount;
		float deadline = kBrakeTimeout; //s the pull up may take
		float clipSeconds = 0;
		float seconds = 0; //since the stop began
		bool stopped = false; //pulled up or out of time, it sits on its brakes from then
		bool crewOpen = false; //its passengers have started getting out
		uint8_t crewOut = 0;
		float crewClock = 0; //s since the first passenger got out
		bool parks = false; //its rider parks it for a package and may ride it again
		float doorOpen = 0; //the driver's door as the exit clip last posed it
		float crewDoorAt[kDoorSides] = {-1, -1, -1, -1}; //seconds when each passenger door began to open, negative shut
		uint8_t flourish = kNoFlourish; //a mount's rear at the end of its journey
		float flourishClock = 0; //s the rear has been due without starting
		float flourishNext = 0; //on that clock, when the rear is requested again
	};

	inline Plan Begin(const Choice& choice, Kind kind, Reason reason, float speed)
	{
		Plan plan;
		plan.reason = reason;
		plan.style = choice.style;
		plan.kind = kind;
		plan.deadline = Deadline(choice.style, speed);
		return plan;
	}

	struct Controls {
		float throttle = 0, brake = 0, handbrake = 0, steer = 0;
	};

	//t is seconds into the pull up, steer what the ride's navigation asks for this frame
	inline Controls Drive(const Plan& plan, float t, float steer)
	{
		Controls c;
		//a reined in mount stands straight, steer would pivot it on the spot
		float follow = plan.kind == Kind::Mount || !std::isfinite(steer) ? 0 : std::fmax(-1.0f, std::fmin(1.0f, steer));
		switch (plan.style) {
			case Style::Coast:
				c.brake = kCoastBrake;
				c.steer = follow;
				break;
			case Style::Slide:
			case Style::Overcooked: {
				bool clean = plan.style == Style::Slide;
				float hold = clean ? kSlideHold : kOvercookedHold;
				float turn = kKerbSide * (clean ? kSlideSteer : kOvercookedSteer);
				if (t < kSlideEntry) {
					c.brake = kSlideEntryBrake;
					c.steer = turn * std::fmax(0.0f, t) / kSlideEntry;
				} else if (t < kSlideEntry + hold) {
					c.handbrake = 1;
					c.steer = turn;
				} else {
					c.brake = c.handbrake = 1;
					c.steer = clean ? 0 : turn * kOvercookedTrail;
				}
				break;
			}
			default:
				c.brake = 1;
				c.steer = follow;
		}
		return c;
	}

	//while the rider's exit clip plays a vehicle sits on its brakes, a mount stands on its own legs
	inline Controls Hold(const Plan& plan)
	{
		Controls c;
		if (plan.kind != Kind::Mount) c.brake = c.handbrake = 1;
		return c;
	}

	inline bool TimedOut(const Plan& plan, float t) { return t > plan.deadline; }

	inline bool PulledUp(const Plan& plan, float speed, float t)
	{
		return (std::isfinite(speed) && speed < kStoppedSpeed) || TimedOut(plan, t);
	}

	inline float ClipDeadline(float clipSeconds)
	{
		return std::fmax(kClipTimeout, (std::isfinite(clipSeconds) ? clipSeconds : 0) + kClipGrace);
	}

	inline bool ClipOver(const Plan& plan, bool playing, float t) { return !playing || t > ClipDeadline(plan.clipSeconds); }

	inline float ClipRate(Reason reason) { return reason == Reason::Urgent ? kUrgentClipRate : kCalmClipRate; }

	//the crew starts getting out once the ride is slow, never from one still rolling at speed
	inline bool CrewOpens(float speed, bool stopped) { return stopped || (std::isfinite(speed) && speed < kCrewExitSpeed); }

	//passengers get out in turn, a stagger apart
	inline bool PassengerDue(const Plan& plan) { return plan.crewOpen && plan.crewClock >= plan.crewOut * kCrewStagger; }

	//seconds into a passenger door's swing at the stop's pace, infinite for one standing shut
	inline float CrewDoorTime(const Plan& plan, unsigned side)
	{
		if (side >= kDoorSides || !(plan.crewDoorAt[side] >= 0)) return INFINITY;
		return (plan.seconds - plan.crewDoorAt[side]) * ClipRate(plan.reason);
	}

	inline bool CrewDoorSwinging(const Plan& plan, unsigned side)
	{
		return CrewDoorTime(plan, side) < kCrewDoorOpening + kCrewDoorHeld + kCrewDoorClosing;
	}

	inline bool CrewDoorsSwinging(const Plan& plan)
	{
		for (unsigned side = 0; side < kDoorSides; ++side)
			if (plan.crewDoorAt[side] >= 0) return true;
		return false;
	}

	//how far open a passenger's door stands, eased in and out
	inline float CrewDoorOpen(const Plan& plan, unsigned side)
	{
		float t = CrewDoorTime(plan, side);
		if (!(t >= 0)) t = 0;
		float u = t < kCrewDoorOpening             ? t / kCrewDoorOpening
			: t < kCrewDoorOpening + kCrewDoorHeld ? 1
			: t < kCrewDoorOpening + kCrewDoorHeld + kCrewDoorClosing
			? 1 - (t - kCrewDoorOpening - kCrewDoorHeld) / kCrewDoorClosing
			: 0;
		return u * u * (3 - 2 * u);
	}

	//true once every door of mask stands open for the passenger due out. a shut door starts to open, a shutting one
	//turns back from where it stands
	inline bool CrewDoorsOpen(Plan& plan, unsigned mask)
	{
		const float rate = ClipRate(plan.reason);
		bool open = true;
		for (unsigned side = 0; side < kDoorSides; ++side) {
			if (!(mask & (1u << side))) continue;
			float t = CrewDoorTime(plan, side);
			if (t < kCrewDoorOpening) open = false;
			else if (t < kCrewDoorOpening + kCrewDoorHeld) continue;
			else if (t < kCrewDoorOpening + kCrewDoorHeld + kCrewDoorClosing) {
				float back = (t - kCrewDoorOpening - kCrewDoorHeld) / kCrewDoorClosing;
				plan.crewDoorAt[side] = plan.seconds - (1 - back) * kCrewDoorOpening / rate;
				open = false;
			} else {
				plan.crewDoorAt[side] = plan.seconds;
				open = false;
			}
		}
		return open;
	}

	//the driver goes last: stopped, nobody aboard unless the stop ran out of time, a stagger after the last passenger
	inline bool DriverDue(const Plan& plan, unsigned aboard, bool timedOut)
	{
		return plan.stopped && (!aboard || timedOut) && plan.crewClock >= plan.crewOut * kCrewStagger;
	}

	//a rider that reached where it was going, roll is uniform in [0, 1)
	inline void Arrive(Plan& plan, float roll)
	{
		if (plan.kind == Kind::Mount && plan.reason == Reason::Calm && roll >= 0 && roll < kArrivalRearChance)
			plan.flourish = kFlourishDue;
	}

	//true while the rider waits on its mount's rear, ask on the frames that request it. the request is a pulse the
	//mount takes on its edge, so one it could not take is made again
	inline bool Flourishing(Plan& plan, bool acting, float dt, bool& ask)
	{
		ask = false;
		if (plan.flourish == kFlourishDue) {
			if (acting) {
				plan.flourish = kFlourishPlaying;
				return true;
			}
			if (plan.flourishClock >= kFlourishWait) {
				plan.flourish = kFlourishOver;
				return false;
			}
			if (plan.flourishClock >= plan.flourishNext) {
				ask = true;
				plan.flourishNext += kFlourishRetry;
			}
			plan.flourishClock += dt;
			return true;
		}
		if (plan.flourish != kFlourishPlaying) return false;
		if (acting) return true;
		plan.flourish = kFlourishOver;
		return false;
	}

	//only a vehicle overturns, a mount's bank does not run the rollover state
	inline bool CutShort(const Plan& plan, bool overturned) { return overturned && plan.kind != Kind::Mount; }

	inline const char* Name(Reason reason) { return reason == Reason::Urgent ? "urgent" : "calm"; }

	inline const char* Name(Style style)
	{
		switch (style) {
			case Style::Immediate: return "ends where it is";
			case Style::Brake: return "brakes";
			case Style::Coast: return "coasts";
			case Style::Slide: return "slides";
			default: return "overcooks a slide";
		}
	}

	inline const char* Name(Kind kind)
	{
		switch (kind) {
			case Kind::Car: return "car";
			case Kind::Tracked: return "tracked";
			case Kind::TwoWheeler: return "two-wheeler";
			case Kind::Mount: return "mount";
			case Kind::Hover: return "hover";
			case Kind::Hopper: return "hopper";
			case Kind::Boat: return "boat";
			default: return "aircraft";
		}
	}
}
