#include "Config.h"
#include "CycleRiderPresentation.h"
#include "CycleAnim.h"
#include "DeckAnim.h"
#include <cmath>

namespace Drivables::CycleRiderPresentation
{
	static bool s_jumpPending = false;

	void NotifyJump() { s_jumpPending = true; }

	void UpdateDeck(PlayerCharacter* player, const Config& config, const DeckMotion& motion,
		float dt, bool (*held)(RideControls::Action))
	{
		DeckAnim::Signals sig;
		sig.speedMS = fabsf(motion.speed);
		//throttle intent stays steady while the model's drive window follows kick cadence
		sig.kicking = held(RideControls::Action::MoveForward);
		sig.kickPhase = motion.kickPhase;
		sig.steer = (held(RideControls::Action::MoveRight) ? 1.0f : 0.0f)
			- (held(RideControls::Action::MoveLeft) ? 1.0f : 0.0f);
		sig.brake = held(RideControls::Action::MoveBack) && !motion.reversing;
		//the rider coils down while the ollie winds up
		sig.crouch = held(RideControls::Action::Crouch) || motion.winding;
		sig.airborne = motion.airborne || motion.jumpGrace > 0.05f;
		sig.flipping = motion.flipTime > 0;
		sig.grinding = motion.grinding;
		sig.railAcross = motion.railAcross;
		sig.pushRate = config.deckPushRate;
		sig.switched = motion.switched;
		sig.balanceStrain = config.riderBalanceHoldTime > 0
			? motion.balanceOverload / config.riderBalanceHoldTime : 0;
		DeckAnim::Update(player, sig, dt);
	}

	bool UpdateCycle(PlayerCharacter* player, const Config& config, const CycleMotion& motion,
		float dt, bool (*held)(RideControls::Action))
	{
		CycleAnim::Signals sig;
		sig.speedMS = fabsf(motion.forwardSpeed);
		sig.cadenceRPM = motion.cadenceRPM;
		sig.pedalling = motion.pedalling;
		sig.topSpeedMS = config.topSpeed / 70.0f;
		sig.steer = (held(RideControls::Action::MoveRight) ? 1.0f : 0.0f)
			- (held(RideControls::Action::MoveLeft) ? 1.0f : 0.0f);
		sig.brake = held(RideControls::Action::MoveBack);
		sig.sprint = motion.boost;
		sig.standing = config.bicycleStandRise > 0;
		sig.wheelie = held(RideControls::Action::Jump) && sig.speedMS > 1.5f
			&& !held(RideControls::Action::Boost);
		sig.jump = s_jumpPending;
		s_jumpPending = false;
		sig.airborne = motion.airborne;
		CycleAnim::Update(player, sig, dt);
		return sig.wheelie;
	}

	void AdvanceWheelie(State& state, bool held, bool airborne, float dt)
	{
		if (held && !airborne) state.wheelieTime += dt;
		else state.wheelieTime -= dt * 2.0f;
		if (state.wheelieTime < 0) state.wheelieTime = 0;
		else if (state.wheelieTime > 3.0f) state.wheelieTime = 3.0f;
	}

	void UpdateUnpacked(State& state, const Config& config, float forwardSpeed,
		bool aiDriving, bool airborne, float dt, bool (*held)(RideControls::Action))
	{
		if (config.actionWheelie && !config.motorcycle && !CycleAnim::Active()) {
			bool wheelieKey = !aiDriving && held(RideControls::Action::Jump)
				&& fabsf(forwardSpeed) > 1.0f && !held(RideControls::Action::Boost);
			AdvanceWheelie(state, wheelieKey, airborne, dt);
		}
		else if (!CycleAnim::Active()) state.wheelieTime = 0;
	}
}
