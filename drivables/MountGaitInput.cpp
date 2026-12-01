#include "nvse/GameAPI.h"
#include "MountGaitInput.h"
#include "Config.h"
#include "DriveActions.h"
#include "HorseGaitPolicy.h"
#include "Log.h"
namespace Drivables::MountGaitInput
{
	LivingMount::Input Read(State& state, DriveActions& actions, const Config& config,
		bool enabled, bool mounting, bool patting, bool rearChord, float speed, float steer, float dt,
		bool swimming)
	{
		//the gait ladder: a tap of the sprint key steps the latched gait up, a tap of back
		//steps it down, a hold sprints and releases back to the latch. both are decided on
		//release, a back press while moving is the rein only once it outlasts the tap window
		constexpr float kGaitTap = 0.25f;
		static const char* const kGaitNames[4] = { "walk", "trot", "canter", "gallop" };
		if (swimming || state.swimming) {
			state.swimming = swimming;
			state.livingMountBoostDown = actions.boost;
			state.livingMountBoostHeld = actions.boost ? kGaitTap : 0;
			state.livingMountBackDown = actions.brake > 0.5f || actions.reverse > 0.5f;
			state.livingMountBackHeld = state.livingMountBackDown ? kGaitTap : 0;
			state.livingMountBackStep = false;
			if (swimming)
				return { actions.throttle, actions.reverse,
					actions.brake > actions.handbrake ? actions.brake : actions.handbrake,
					steer, config.mountSwimSprint && actions.boost && !mounting && !patting, false };
		}
		float gaitCaps[HorseGaitPolicy::kRungs];
		HorseGaitPolicy::Caps(config, gaitCaps);
		bool ladder = HorseGaitPolicy::Enabled(config, enabled) && !mounting && !patting;
		bool sprintHold = actions.boost;
		if (ladder) {
			//above walking pace a pad's back trigger arrives as brake, not reverse
			bool rein = actions.throttle <= 0.05f;
			float slow = rein && actions.brake > actions.reverse ? actions.brake : actions.reverse;
			bool boost = actions.boost, back = slow > 0.5f;
			if (boost && !state.livingMountBoostDown) state.livingMountBoostHeld = 0;
			if (boost) state.livingMountBoostHeld += dt;
			if (rearChord) state.livingMountBoostHeld = 10;
			if (!boost && state.livingMountBoostDown && state.livingMountBoostHeld < kGaitTap && state.livingMountGait < 3)
				Log("mount: gait %s", kGaitNames[++state.livingMountGait]);
			bool moving = speed > gaitCaps[0] * 0.5f;
			if (back && !state.livingMountBackDown) {
				state.livingMountBackHeld = 0;
				state.livingMountBackStep = moving && state.livingMountGait > 0;
			}
			if (back) state.livingMountBackHeld += dt;
			if (rearChord) state.livingMountBackStep = false;
			if (!back && state.livingMountBackDown && state.livingMountBackStep
				&& state.livingMountBackHeld < kGaitTap && state.livingMountGait > 0)
				Log("mount: gait %s", kGaitNames[--state.livingMountGait]);
			if (!back) state.livingMountBackStep = false;
			if (back && moving && state.livingMountBackHeld < kGaitTap) {
				actions.reverse = 0;
				if (rein) actions.brake = 0;
			}
			state.livingMountBoostDown = boost;
			state.livingMountBackDown = back;
			sprintHold = boost && state.livingMountBoostHeld >= kGaitTap;
		}
		LivingMount::Input command = {
			actions.throttle, actions.reverse,
			actions.brake > actions.handbrake ? actions.brake : actions.handbrake,
			steer, sprintHold, false
		};
		command.cap = ladder && !sprintHold ? gaitCaps[state.livingMountGait] : 0;
		return command;
	}
}
