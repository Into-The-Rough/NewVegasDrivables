#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/RideStopRuntime.h"
#include "drivables/RideExit.h"
#include "drivables/HorseMount.h"
#include "drivables/Trailer.h"
#include "drivables/VehicleRefApi.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstdlib>

namespace Drivables::RideStopRuntime {
	//m/s: a mount's gait, a vehicle's body as its navigation measures it
	static float Speed()
	{
		if (s_cfg.livingMount) return std::fabs(s_cur->planarMotion.speed) / 70.0f;
		return s_cfg.havokDrive ? std::hypot(s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY) : s_trueHorizMS;
	}

	static RideStop::Kind KindOf(const Config& c)
	{
		return RideStop::Classify({c.livingMount != 0, IsVtolAircraft(c) || c.fixedWing, c.boat != 0, c.hoverBike != 0,
			c.hopper != 0, c.bicycle || c.motorcycle || c.deckPropulsion, c.tracked || c.differentialSteering});
	}

	static float Room(TESObjectREFR* veh)
	{
		float nearest = INFINITY;
		auto measure = [&](const VehicleSessionState& bank) {
			if (!bank.driving || bank.vehRefID == veh->refID) return;
			TESObjectREFR* other = ResolveVehicleRef(bank.vehRefID);
			if (!other || !other->parentCell) return;
			nearest = std::fmin(nearest, std::hypot(other->position.x - veh->position.x, other->position.y - veh->position.y));
		};
		measure(s_playerSession);
		for (const VehicleSessionState& bank : s_aiSessions) measure(bank);
		return nearest;
	}

	bool Begin(RideStop::Reason reason)
	{
		TESObjectREFR* veh = ResolveVehicleRef(s_vehRefID);
		Actor* driver = s_aiNpc.Resolve();
		RideStop::Situation s;
		s.kind = KindOf(s_cfg);
		s.reason = reason;
		s.speed = Speed();
		s.confidence = driver ? driver->avOwner.GetActorValue(kAVCode_Confidence) : 2.0f;
		s.tows = Trailer::TrailerOf(s_vehRefID) != 0;
		s.exposed = HasExposedRider(s_cfg);
		s.room = veh ? Room(veh) : INFINITY;
		s.grounded = !s_airborne;
		s.upright = !s_rollover && !s_hkRollover.active;
		RideStop::Choice choice = RideStop::Choose(s);
		Log("stop: %08X %s %s, %s at %.1f m/s, confidence %.1f, nearest ride %.0f (%s)", s_vehRefID,
			RideStop::Name(s.kind), RideStop::Name(reason), RideStop::Name(choice.style), s.speed, s.confidence,
			std::isfinite(s.room) ? s.room : -1.0f, choice.why);
		if (choice.style == RideStop::Style::Immediate) return false;
		s_cur->aiStop = RideStop::Begin(choice, s.kind, reason, s.speed);
		s_cur->aiDismountStage = RideStop::kPullingUp;
		s_cur->aiDismountTimer = 0;
		return true;
	}

	void Arrived()
	{
		RideStop::Arrive(s_cur->aiStop, (float)((double)rand() / ((double)RAND_MAX + 1.0)));
	}

	//each kind's exit clip starts here, the seconds it runs, 0 when the kind has none and the ride ends at once
	static float BeginExitClip(uint32_t index, const RideStop::Plan& plan)
	{
		if (s_cfg.livingMount) return HorseMount::AiBeginDismountClip(index, s_cur->aiMountRight);
		return RideExit::BeginDriverClip(plan);
	}

	static bool ExitClipPlaying(uint32_t index, const RideStop::Plan& plan)
	{
		return s_cfg.livingMount ? HorseMount::AiDismountClipActive(index) : RideExit::DriverClipPlaying();
	}

	//passengers get out in turn once the ride is slow, false when one getting out ended the ride
	static bool CrewFrame(RideStop::Plan& plan, float speed, float dt)
	{
		if (!plan.crewOpen && RideStop::CrewOpens(speed, plan.stopped) && RideExit::Aboard())
			plan.crewOpen = true;
		if (!plan.crewOpen) return true;
		if (!RideStop::PassengerDue(plan)) {
			plan.crewClock += dt;
			if (!RideStop::PassengerDue(plan)) return true;
		}
		const UInt32 ride = s_vehRefID;
		bool out = RideExit::PassengerOut(plan, speed);
		if (!s_cur->driving || s_vehRefID != ride || s_cur->aiDismountStage != RideStop::kPullingUp) return false;
		if (out) {
			++plan.crewOut;
			plan.crewClock = (plan.crewOut - 1) * RideStop::kCrewStagger;
		}
		return true;
	}

	void Frame(uint32_t index, float dt)
	{
		UInt8& stage = s_cur->aiDismountStage;
		if (stage != RideStop::kPullingUp && stage != RideStop::kClip) return;
		RideStop::Plan& plan = s_cur->aiStop;
		float& timer = s_cur->aiDismountTimer;
		float speed = Speed();
		timer += dt;
		plan.seconds += dt;
		if (RideStop::CutShort(plan, s_rollover || s_hkRollover.active)) {
			stage = RideStop::kDone;
			Log("stop: %08X overturned %.2f s in, its rider gets out where it lies", s_vehRefID, plan.seconds);
			return;
		}
		if (stage == RideStop::kPullingUp) {
			if (!plan.stopped && RideStop::PulledUp(plan, speed, timer)) {
				plan.stopped = true;
				Log("stop: %08X pulled up in %.2f s at %.1f m/s%s", s_vehRefID, timer, speed,
					RideStop::TimedOut(plan, timer) ? ", timed out" : "");
			}
			if (!CrewFrame(plan, speed, dt)) return;
			bool due = RideStop::DriverDue(plan, RideExit::Aboard(), RideStop::TimedOut(plan, timer));
			if (due && plan.flourish != RideStop::kNoFlourish && plan.flourish != RideStop::kFlourishOver) {
				const UInt8 was = plan.flourish;
				bool ask = false;
				due = !RideStop::Flourishing(plan, HorseMount::AiActionActive(index), dt, ask);
				//the mount's own frame takes the request once it stands still on the ground
				s_cur->mountTemperament.rear = ask;
				if (was == RideStop::kFlourishDue && plan.flourish != was)
					Log("stop: %08X %s %.2f s into the stop", s_vehRefID,
						plan.flourish == RideStop::kFlourishPlaying ? "rears on arrival" : "arrival rear never started", plan.seconds);
			}
			if (due) {
				const UInt32 ride = s_vehRefID;
				float seconds = BeginExitClip(index, plan);
				if (!s_cur->driving || s_vehRefID != ride || stage != RideStop::kPullingUp) return;
				Log("stop: %08X rider out %.2f s into the stop after %u passengers, exit clip %.2f s", s_vehRefID,
					plan.seconds, plan.crewOut, seconds);
				stage = seconds > 0 ? RideStop::kClip : RideStop::kDone;
				timer = 0;
				plan.clipSeconds = seconds;
			}
		} else if (RideStop::ClipOver(plan, ExitClipPlaying(index, plan), timer))
			stage = RideStop::kDone;
		if (stage == RideStop::kDone) return;
		RideStop::Controls c = stage == RideStop::kPullingUp && !plan.stopped ? RideStop::Drive(plan, timer, s_actions.steer)
																			  : RideStop::Hold(plan);
		s_actions = DriveActions();
		s_actions.analogueSteer = true;
		s_actions.throttle = c.throttle;
		s_actions.brake = c.brake;
		s_actions.handbrake = c.handbrake;
		s_actions.steer = c.steer;
	}
}
