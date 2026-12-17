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
		float tapBrake = 0;
		unsigned activeRung = state.livingMountGait;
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
				//never enter reverse during a downshift tap, but apply immediate check-rein braking
				actions.reverse = 0;
				tapBrake = slow * 0.45f;
				if (rein) actions.brake = tapBrake;
			}
			state.livingMountBoostDown = boost;
			state.livingMountBackDown = back;
			//acknowledge a spur press immediately by opening the next rung (or sprint at gallop)
			bool spurLead = boost && !rearChord && state.livingMountBoostHeld < kGaitTap;
			activeRung = spurLead && state.livingMountGait < 3 ? state.livingMountGait + 1 : state.livingMountGait;
			sprintHold = boost && (state.livingMountBoostHeld >= kGaitTap || (spurLead && state.livingMountGait >= 3));
		}
		float brake = actions.brake > actions.handbrake ? actions.brake : actions.handbrake;
		if (tapBrake > brake) brake = tapBrake;
		LivingMount::Input command = {
			actions.throttle, actions.reverse,
			brake,
			steer, sprintHold, false};
		command.cap = ladder && !sprintHold ? gaitCaps[activeRung] : 0;
		return command;
	}
}
