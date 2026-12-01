#include "nvse/GameAPI.h"
#include "nvse/GameProcess.h"
#include "CycleClock.h"
#include "HorseAnimClock.h"
#include "ActorAnimationApi.h"
#include "../dynamics/CycleCadence.h"
#include <cfloat>
#include <cmath>

namespace CycleClock {
	static bool ValidClock(float clock)
	{
		return std::isfinite(clock) && clock != -FLT_MAX && clock != FLT_MAX;
	}

	static BSAnimGroupSequence* Sequence(AnimData* data, TESIdleForm* form)
	{
		if (!data || !data->nSceneRoot || !data->controllerMngr || !form
			|| !data->idleAnim || data->idleAnim->idleForm != form) return nullptr;
		auto* sequence = data->animSequence[AnimData::kSequence_SpecialIdle];
		if (!sequence || sequence != data->idleAnim->agSequence
			|| sequence->manager != data->controllerMngr || sequence->partnerSequence
			|| sequence->cycleType != NiControllerSequence::kCycle_Loop
			|| (sequence->state != NiControllerSequence::kState_Animating
				&& sequence->state != NiControllerSequence::kState_EaseIn
				&& sequence->state != NiControllerSequence::kState_TransDest)) return nullptr;
		float duration = sequence->endKeyTime - sequence->beginKeyTime;
		return std::isfinite(duration) && duration > 0.01f ? sequence : nullptr;
	}

	float Phase(const State& state, AnimData* data, TESIdleForm* form)
	{
		if (!state.pedal && state.coastRate > 0) {
			float clock = data && ValidClock(data->timePassed) && data->timePassed >= state.clock ? data->timePassed : state.clock;
			return CycleCadence::Phase(state.phase + CycleCadence::CoastTravel(state.coastRate, clock - state.coastClock));
		}
		auto* sequence = state.pedal ? Sequence(data, form) : nullptr;
		if (!sequence || reinterpret_cast<std::uintptr_t>(sequence) != state.sequence
			|| reinterpret_cast<std::uintptr_t>(data->nSceneRoot) != state.root
			|| reinterpret_cast<std::uintptr_t>(data->controllerMngr) != state.manager
			|| !std::isfinite(sequence->lastScaledTime)
			|| sequence->lastScaledTime < sequence->beginKeyTime
			|| sequence->lastScaledTime > sequence->endKeyTime) return state.phase;
		return CycleCadence::Phase((sequence->lastScaledTime - sequence->beginKeyTime)
			/ (sequence->endKeyTime - sequence->beginKeyTime));
	}

	void Request(State& state, AnimData* data, bool pedal)
	{
		state.clockValid = data && ValidClock(data->timePassed);
		if (!pedal && state.pedal && state.clockValid) {
			state.coastRate = state.rpm / 60.0f;
			state.coastClock = data->timePassed;
		} else state.coastRate = 0;
		state.pedal = pedal;
		state.carry = pedal;
		if (state.clockValid) state.clock = data->timePassed;
	}

	void Update(State& state, AnimData* data, TESIdleForm* form, float rpm, bool sprint, float dt, bool freewheel)
	{
		state.rpm = freewheel && state.pedal ? CycleCadence::Coast(state.rpm, dt) : CycleCadence::Advance(state.rpm, rpm, sprint, dt);
		if (!HorseAnimClock::RiderLoopReady()) state.rpm = 60;
		if (!data) return;
		if (!state.pedal && state.coastRate > 0
			&& (!ValidClock(data->timePassed) || (state.clockValid && data->timePassed < state.clock))) {
			state.phase = Phase(state, data, form);
			state.coastRate = 0;
		}
		if (state.carry && state.clockValid && std::isfinite(data->timePassed)) {
			float elapsed = data->timePassed - state.clock;
			if (elapsed >= 0 && elapsed <= 0.25f)
				state.phase = CycleCadence::Phase(state.phase + elapsed * state.rpm / 60.0f);
		}
		state.clockValid = ValidClock(data->timePassed);
		if (state.clockValid) state.clock = data->timePassed;
		auto* sequence = Sequence(data, form);
		if (!sequence) return;
		std::uintptr_t root = reinterpret_cast<std::uintptr_t>(data->nSceneRoot);
		std::uintptr_t manager = reinterpret_cast<std::uintptr_t>(data->controllerMngr);
		std::uintptr_t identity = reinterpret_cast<std::uintptr_t>(sequence);
		if (state.root != root || state.manager != manager || state.sequence != identity) {
			state.root = root;
			state.manager = manager;
			state.sequence = identity;
			state.carry = state.pedal;
		}
		if (!state.pedal) {
			Drivables::SetSequenceFrequency(sequence, 1.0f);
			return;
		}
		float duration = sequence->endKeyTime - sequence->beginKeyTime;
		Drivables::SetSequenceFrequency(sequence, HorseAnimClock::RiderLoopReady() ? state.rpm * duration / 60.0f : 1.0f);
		if (state.carry) {
			float target = sequence->beginKeyTime + state.phase * duration;
			if (HorseAnimClock::BlendPhase(sequence, target)) return;
			if (sequence->state == NiControllerSequence::kState_EaseIn
				&& sequence->destFrame == -FLT_MAX && state.clockValid
				&& (sequence->lastTime == -FLT_MAX || (std::isfinite(sequence->lastTime) && std::isfinite(sequence->offset) && std::isfinite(sequence->weightedLastTime) && std::isfinite(sequence->lastScaledTime))))
				HorseAnimClock::SeedPhase(sequence, target, data->timePassed);
			else if (!HorseAnimClock::CarryPhase(sequence, target)) return;
			state.carry = false;
		}
		state.phase = Phase(state, data, form);
	}
}
