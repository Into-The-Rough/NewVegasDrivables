#include "RideControls.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameProcess.h"
#include "nvse/GameData.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSound.h"
#include "nvse/PluginAPI.h"
#include "nvse/nvse/SafeWrite.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/CoreState.h"
#include "drivables/AirCombat.h"
#include "drivables/AiAltitude.h"
#include "drivables/AiGunnery.h"
#include "drivables/Log.h"
#include "drivables/OneBody.h"
#include "drivables/RideApi.h"
#include "drivables/Rotorcraft.h"
#include <cmath>

namespace Drivables::AirCombat
{
	enum Phase : UInt8 { kPursue, kBreak, kClimb, kPass };
	constexpr float kBreakSeconds = 4.0f;
	constexpr float kClimbSeconds = 6.0f;
	constexpr float kBreakDistance = 1800.0f;
	constexpr float kClimbDistance = 2500.0f;
	constexpr float kBreakLift = 300.0f;
	constexpr float kClimbLift = 900.0f;
	constexpr float kNoseOnCos = 0.906f;		//25 degrees
	constexpr float kVelocityTau = 0.3f;
	constexpr float kLogPeriod = 1.0f;
	constexpr float kPassMinRange = 2200.0f;		//a head-on run starts from at least this far
	constexpr float kPassBreakRange = 450.0f;		//and breaks off this close
	constexpr float kPassSeconds = 9.0f;
	constexpr float kPassInterval = 18.0f;			//between runs on the same target
	constexpr float kPassOvershoot = 2200.0f;		//the run's aim point sits this far beyond the target
	constexpr float kPassLift = -450.0f;			//the run comes in nearly level with the target
	constexpr float kSpiralDive = -8.0f;			//m/s once the rotors are gone
	constexpr unsigned kSpiralStage = 3;

	struct State
	{
		UInt32 vehID = 0;
		Phase phase = kPursue;
		float timer = 0;
		float clock = 0;
		float logTimer = 0;
		float baseHealth = 0;
		float lastPass = -1.0e9f;
		bool haveLast = false;
		NiVector3 lastTarget = {};
		NiVector3 targetVel = {};
		UInt32 savedTarget = 0;
		UInt8 savedMode = 0;
		//set down by its pilot, it lifts clear of the ground before it flies on
		bool landed = false;
		AiGunnery::State gun;
	};
	static State s_states[kMaxAiSessions];

	void Reset()
	{
		for (State& s : s_states) s = State();
	}

	static const char* Name(Phase phase)
	{
		return phase == kBreak ? "break" : phase == kClimb ? "climb" : phase == kPass ? "pass" : "pursue";
	}

	static void Leave(State& st, float health)
	{
		RideNavigation::State& nav = s_cur->navigation;
		nav.chaseTargetID = st.savedTarget;
		nav.pursuit = AiSteering::PursuitState();
		nav.pursuit.phase = AiSteering::kDriving;
		nav.mode = st.savedMode;
		nav.destinationValid = false;
		nav.holdAtDestination = false;
		nav.wander = WanderSteer::State();
		nav.wander.rng = st.vehID * 2654435761u + 1;
		st.phase = kPursue;
		st.timer = 0;
		st.baseHealth = health;
	}

	//a destination off to one side, the chase resumes when the timer runs out
	static void Enter(State& st, Phase phase, TESObjectREFR* veh, float ax, float ay, float distance,
		float seconds, float health)
	{
		RideNavigation::State& nav = s_cur->navigation;
		//a manoeuvre entered from another manoeuvre keeps the chase it already put aside
		if (nav.chaseTargetID) {
			st.savedTarget = nav.chaseTargetID;
			st.savedMode = nav.mode;
		}
		nav.chaseTargetID = 0;
		nav.pursuit = AiSteering::PursuitState();
		nav.mode = kNav_Destination;
		nav.destinationID = 0;
		nav.destination = { veh->position.x + ax * distance, veh->position.y + ay * distance, veh->position.z };
		nav.destinationValid = true;
		nav.arriveRadius = 600.0f;
		nav.holdAtDestination = false;
		st.phase = phase;
		st.timer = seconds;
		st.baseHealth = health;
		Log("air combat: %08X %s for %.0fs toward %.0f/%.0f", veh->refID, Name(phase), seconds,
			nav.destination.x, nav.destination.y);
	}

	void Update(TESObjectREFR* veh, DriveActions& actions, float dt)
	{
		if (!veh || !s_cfgGlobal.aiAirCombat || !s_aiDriving || !IsAiBank(s_cur)) return;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		unsigned slot = (unsigned)(s_cur - s_aiSessions);
		if (slot >= kMaxAiSessions) return;
		State& st = s_states[slot];
		if (st.vehID != veh->refID) {
			st = State();
			st.vehID = veh->refID;
			st.baseHealth = OneBody::Health(veh->refID);
		}
		st.clock += dt;
		st.logTimer += dt;
		RideNavigation::State& nav = s_cur->navigation;
		UInt32 targetID = st.phase == kPursue ? nav.chaseTargetID : st.savedTarget;
		TESForm* form = targetID ? LookupForm(targetID) : nullptr;
		TESObjectREFR* target = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)form : nullptr;
		if (target && st.haveLast && dt > 0) {
			float k = 1.0f - std::exp(-dt / kVelocityTau);
			st.targetVel.x += ((target->position.x - st.lastTarget.x) / dt - st.targetVel.x) * k;
			st.targetVel.y += ((target->position.y - st.lastTarget.y) / dt - st.targetVel.y) * k;
			st.targetVel.z += ((target->position.z - st.lastTarget.z) / dt - st.targetVel.z) * k;
		}
		if (target) { st.lastTarget = target->position; st.haveLast = true; }
		else st.haveLast = false;

		float health = OneBody::Health(veh->refID);
		float dx = 0, dy = 0, range = 0, bearingCos = 1;
		bool noseOn = false;
		float fx = std::sin(s_heading), fy = std::cos(s_heading);
		if (target) {
			dx = target->position.x - veh->position.x;
			dy = target->position.y - veh->position.y;
			range = std::sqrt(dx * dx + dy * dy);
			if (range > 1.0f) {
				bearingCos = (dx * fx + dy * fy) / range;
				//the target's nose, from its session when it is the player's ride
				float yaw = (targetID == s_playerSession.vehRefID || targetID == 0x14) && s_playerSession.driving
					? s_playerSession.heading : target->rotation.z;
				float tx = std::sin(yaw), ty = std::cos(yaw);
				noseOn = (tx * -dx + ty * -dy) / range >= kNoseOnCos && range <= s_cfgGlobal.aiBreakRange;
			}
		}
		bool hurt = st.baseHealth > 0 && std::isfinite(health)
			&& health < st.baseHealth * (1.0f - s_cfgGlobal.aiRetreatDamage);
		st.timer -= dt;
		//a manoeuvre's destination reached early reads as an arrival to the ride, which
		//would end the chase with a message: the chase resumes instead
		if (st.phase != kPursue && s_aiEndReason
			&& (nav.wander.phase == WanderSteer::kDone || nav.route.phase == AiSteering::kDone)) {
			Log("air combat: %08X %s reached its point early, chase resumes", veh->refID, Name(st.phase));
			s_aiEndReason = nullptr;
			Leave(st, health);
		}
		bool spiral = s_cur->rotorDamageStage >= (int)kSpiralStage;
		float targetToward = 0;	//how squarely the target's nose points at this bird
		if (target && range > 1.0f) {
			float yaw = targetID == s_playerSession.vehRefID && s_playerSession.driving
				? s_playerSession.heading : target->rotation.z;
			targetToward = (std::sin(yaw) * -dx + std::cos(yaw) * -dy) / range;
		}
		if (spiral) {
			if (st.phase != kPursue) Leave(st, health);
		}
		else if (st.phase == kPursue && target && range > 1.0f) {
			if (hurt) Enter(st, kClimb, veh, -fx, -fy, kClimbDistance, kClimbSeconds, health);
			else if (range >= kPassMinRange && targetToward >= 0.75f && st.clock - st.lastPass >= kPassInterval) {
				//the target has turned to face this bird from a distance: meet it head on
				st.lastPass = st.clock;
				Enter(st, kPass, veh, dx / range, dy / range, range + kPassOvershoot, kPassSeconds, health);
			}
			else if (noseOn) {
				//break to whichever side the target's own nose points away from
				float sx = -dy / range, sy = dx / range;
				if (std::fmod(st.clock, 2.0f) >= 1.0f) { sx = -sx; sy = -sy; }
				Enter(st, kBreak, veh, sx, sy, kBreakDistance, kBreakSeconds, health);
			}
		}
		else if (st.phase == kPass && target && range <= kPassBreakRange) {
			float sx = -dy / range, sy = dx / range;
			Enter(st, kBreak, veh, sx, sy, kBreakDistance, kBreakSeconds, health);
		}
		else if (st.phase != kPursue && st.timer <= 0) Leave(st, health);

		float lift = st.phase == kClimb ? kClimbLift : st.phase == kBreak ? kBreakLift : st.phase == kPass ? kPassLift : 0;
		AiAltitude::Input in;
		in.z = veh->position.z;
		in.groundValid = s_cur->flight.supportContactValid && std::isfinite(s_cur->flight.supportGap);
		in.groundZ = veh->position.z - s_cur->flight.supportGap;
		in.targetValid = target != nullptr;
		in.targetZ = target ? target->position.z + s_cfgGlobal.aiFlightHeight + lift : 0;
		in.minGap = s_cfgGlobal.aiFlightMinGap;
		in.cruiseGap = s_cfgGlobal.aiFlightHeight + kBreakLift + nav.orderedLift;
		in.climbRate = s_cfgGlobal.aiFlightClimbRate;
		in.dt = dt;
		//a pilot holding where it arrived, or standing at a route stop, sets its craft down
		in.land = !target && (nav.mode == kNav_Hold || nav.route.standing);
		AiAltitude::Command(s_cur->hoverVertCmd, in);
		bool rotorsIdle = UsesRotorcraftPresentation(s_cfg) && !Rotorcraft::Get(veh->refID).flight;
		bool grounded = AiAltitude::Grounded(st.landed, in.land, rotorsIdle, in.groundValid,
			in.z - in.groundZ, in.minGap);
		if (grounded != st.landed)
			Log("air combat: %08X %s", veh->refID, in.land ? "sets down where it holds" : grounded ? "on its gear, rotors spooling"
																								   : "clear of the ground, flying on");
		st.landed = grounded;
		if (in.land) {
			if (s_cur->flight.landing == FlightPlanner::kLandingRest) s_cur->hoverVertCmd = 0;
		} else if (grounded) {
			actions.throttle = actions.reverse = 0;
			actions.brake = 1.0f;
			nav.route.stuckTime = 0;
			nav.wander.stuckTime = 0;
		}
		if (spiral) {
			//no lift left: a hard turn and a steady sink, the ground finishes it
			s_cur->hoverVertCmd = kSpiralDive;
			actions.steer = 1.0f;
			actions.throttle = 0.6f;
			actions.brake = 0;
		}

		AiGunnery::Target gt;
		if (target) {
			gt.position = target->position;
			gt.velocity = st.targetVel;
			gt.valid = true;
			gt.refID = targetID;
		}
		if (st.logTimer >= kLogPeriod) {
			st.logTimer = 0;
			Log("air combat: %08X %s target %08X range %.0f bearing %.2f toward %.2f noseOn %u z %.0f want %.0f ground %s vcmd %.1f hp %.0f/%.0f stage %d",
				veh->refID, Name(st.phase), targetID, range, bearingCos, targetToward, noseOn ? 1u : 0u,
				in.z, in.targetValid ? in.targetZ : -1.0f, in.groundValid ? "seen" : "none",
				s_cur->hoverVertCmd, health, st.baseHealth, s_cur->rotorDamageStage);
		}
		//the gun call goes last, a projectile event can replace the ride under it
		AiGunnery::Update(st.gun, veh, s_aiNpc.Resolve(), s_cfg, gt,
			!spiral && (st.phase == kPursue || st.phase == kPass), s_heading, dt);
	}
}
