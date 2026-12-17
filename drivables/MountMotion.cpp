#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "MountMotion.h"
#include "MountAnimation.h"
#include "MountSwimPolicy.h"
#include "HorseOwnership.h"
#include "SceneApi.h"
#include "HorseAnimTrace.h"
#include "Log.h"
#include <cfloat>
#include <cmath>

namespace Drivables::MountMotion
{
	LivingMount::State Read(const State& state, float speed, float heading)
	{
		return { speed, heading, state.running, state.sprinting, state.cantering,
			state.yawRate, state.steerSide, state.galloping };
	}

	Plan Prepare(const State& state, float speed, float heading, const Config& config,
		bool hold, SpeedSource source)
	{
		Plan plan;
		plan.motion = Read(state, speed, heading);
		if (hold) {
			plan.motion.speed = 0;
			plan.motion.running = false;
			plan.motion.sprinting = false;
			plan.motion.cantering = false;
			plan.motion.galloping = false;
		}
		plan.params = {
			config.topSpeed, config.reverseMax, config.mountAccel, config.mountTurnRate,
			config.mountRunAnimSpeed, config.mountRunThreshold,
			config.mountSprintAnimSpeed, config.mountSprintThreshold,
			config.mountCanterAnimSpeed, config.mountCanterThreshold,
			config.mountPivotRate, config.mountTurnAttack, config.mountTurnRelease,
			config.mountGallopTurnScale, config.mountGallopAnimSpeed, config.mountGallopThreshold,
			config.mountTurnClipEnter, config.mountTurnClipExit
		};
		float horseSpeed = HorseExperiencePolicy::Speed(HorseOwnership::Experience(source.horseID));
		if (source.companion) horseSpeed *= 1.12f;
		plan.params.topSpeed *= horseSpeed;
		plan.params.acceleration *= horseSpeed;
		if (source.companion && source.cruise > 0.5f) {
			float cruiseTop = source.cruise * 70.0f;
			if (plan.params.topSpeed < cruiseTop) plan.params.topSpeed = cruiseTop;
		}
		return plan;
	}

	void CapWalkStart(LivingMount::Input& command, bool starting, float timer, const Config& config)
	{
		if (starting && timer > 0 && config.mountRunAnimSpeed > 0 && config.animSpeedBase > 0) {
			float walkShare = config.animSpeedBase / config.mountRunAnimSpeed;
			if (command.forward > walkShare) command.forward = walkShare;
			command.sprint = false;
			if (command.cap > config.mountRunAnimSpeed) command.cap = config.mountRunAnimSpeed;
		}
	}

	LivingMount::Output Advance(State& state, Plan& plan, const LivingMount::Input& command,
		Outputs out, Actor* mount, const Config& config, bool swimming, float dt, bool footwork)
	{
		if (auto* frame = mount ? HorseAnimTrace::Current(mount->refID) : nullptr) {
			auto& trace = frame->steering;
			trace.captured = 1;
			trace.headingBefore = plan.motion.heading;
			trace.steer = command.steer;
			trace.forward = command.forward;
			trace.reverse = command.reverse;
			trace.brake = command.brake;
			trace.sweepYaw = command.sweepYaw;
			trace.attack = plan.params.turnAttackSeconds;
			trace.release = plan.params.turnReleaseSeconds;
		}
		LivingMount::Output motion = swimming
			? MountSwimPolicy::Step(plan.motion, plan.params, command, config.mountSwimSpeed,
				config.mountSwimSprint ? config.mountSwimSprintMult : 1, dt)
			: LivingMount::Step(plan.motion, plan.params, command, config.animSpeedBase, dt);
		if (footwork) {
			motion.animationGroup = LivingMount::kForwardGroup;
			motion.animationFrequency = 1;
			motion.pivot = 0;
		}
		out.speed = plan.motion.speed;
		out.heading = plan.motion.heading;
		state.running = plan.motion.running;
		state.sprinting = plan.motion.sprinting;
		state.cantering = plan.motion.cantering;
		state.galloping = plan.motion.galloping;
		state.yawRate = plan.motion.yawRate;
		state.steerSide = plan.motion.steerSide;
		out.worldX = motion.worldX;
		out.worldY = motion.worldY;
		if (auto* frame = mount ? HorseAnimTrace::Current(mount->refID) : nullptr) {
			frame->steering.headingAfter = plan.motion.heading;
			frame->steering.turnCapacity = motion.turnCapacity;
			frame->steering.pivot = motion.pivot;
		}
		SetAngleZ(mount, 0, 0, out.heading);
		if (SetLivingMountMoveMode(mount, motion.animationGroup))
			state.locomotionGroup = (UInt8)motion.animationGroup;
		return motion;
	}

	void RepairAiRotation(Actor* mount, float heading)
	{
		//mobileobject::move rejects the whole rotation if any axis is nonfinite or FLT_MAX
		auto valid = [](float angle) { return std::isfinite(angle) && angle != FLT_MAX; };
		const auto& rotation = mount->rotation;
		if (valid(rotation.x) && valid(rotation.y) && valid(rotation.z)) return;

		float yaw = valid(rotation.z) ? rotation.z : (valid(heading) ? heading : 0);
		static unsigned reports = 0;
		if (reports < 8) {
			++reports;
			Log("ai: mount %08X repaired rotation %.3g/%.3g/%.3g heading %.3g", mount->refID,
				rotation.x, rotation.y, rotation.z, heading);
		}
		SetAngleZ(mount, valid(rotation.x) ? rotation.x : 0, valid(rotation.y) ? rotation.y : 0, yaw);
	}

	void ResetGaits(State& state, UInt8 group)
	{
		state.locomotionGroup = group;
		state.running = false;
		state.sprinting = false;
		state.cantering = false;
		state.galloping = false;
	}

	void ResetTurn(State& state)
	{
		state.yawRate = 0;
		state.steerSide = 0;
		state.viewForwardBlend = 0;
		state.hardStop = {};
	}

	void Stop(State& state)
	{
		state.running = state.cantering = state.galloping = false;
		state.sprinting = false;
		ResetTurn(state);
	}
}
