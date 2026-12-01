#ifndef HORSE_REACTION_ANIMATION_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "HorseAnimClock.h"
#include "SceneApi.h"
#include "Log.h"
#endif
#include "HorseReactionAnimation.h"
#include "HorseReactionClips.h"
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::HorseReactionAnimation
{
	namespace Clips = HorseReactionClips;
	constexpr unsigned kSlots = 32;
	struct Source { KFModel* model = nullptr; NiFixedString name; bool tried = false; };
	struct Context {
		unsigned id = 0;
		Actor* actor = nullptr;
		AnimData* data = nullptr;
		NiNode* root = nullptr;
		NiControllerManager* manager = nullptr;
	};
	struct State { Context context; Clip clip = Count; bool fading = false, stopRequested = false; float stopEase = .65f, startedAt = 0; const NiControllerSequence* base = nullptr; float pairedClock = 0; };
	static Source s_sources[Count];
	static State s_states[kSlots];
	static unsigned s_epoch = 0;
	static bool s_busy = false, s_reset = false;

	static Lane Channel(Clip clip)
	{
		const auto* descriptor = Clips::Get(clip);
		return descriptor ? descriptor->lane : Gesture;
	}
	static Context Capture(unsigned id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor()) return {};
		auto* actor = (Actor*)form;
		auto* data = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		if (!data || data->actor != actor || !data->nSceneRoot || !data->controllerMngr) return {};
		return { id, actor, data, data->nSceneRoot, data->controllerMngr };
	}
	static bool Current(const Context& c)
	{
		auto now = Capture(c.id);
		return now.id && now.actor == c.actor && now.data == c.data
			&& now.root == c.root && now.manager == c.manager;
	}
	static NiControllerSequence* Sequence(const State& state)
	{
		if (state.clip >= Count || !Current(state.context)) return nullptr;
		auto* seq = state.context.manager->GetSequenceByName(s_sources[state.clip].name);
		return seq && seq->manager == state.context.manager ? seq : nullptr;
	}
	static void Release(State& state, float ease)
	{
		auto copy = state;
		if (ease <= 0) state = {};
		else { state.fading = true; state.stopRequested = false; }
		if (auto* seq = Sequence(copy)) {
			TempNiRefObject root(copy.context.root), manager(copy.context.manager), lease(seq);
			if (seq->state != NiControllerSequence::kState_Inactive) seq->Deactivate(ease, false);
		}
	}
	struct Operation {
		Operation() { s_busy = true; }
		~Operation() {
			for (auto& state : s_states) if (state.stopRequested) Release(state, state.stopEase);
			if (s_reset) {
				for (auto& state : s_states) Release(state, 0);
				s_reset = false;
			}
			s_busy = false;
		}
	};
	static bool Load(Clip clip)
	{
		const auto& descriptor = *Clips::Get(clip);
		auto& source = s_sources[clip];
		if (source.tried) return source.model != nullptr;
		source.tried = true;
		char path[160], name[96];
		sprintf_s(path, "Meshes\\drivables\\hap_horse\\%s\\%s.kf", descriptor.directory, descriptor.name);
		sprintf_s(name, "DrvHorseReaction_%s", descriptor.name);
		source.name = NiFixedString::Intern(name);
		auto* loader = ModelLoader::GetSingleton();
		auto* model = loader ? loader->LoadKFModel(path) : nullptr;
		auto* seq = model ? model->controllerSequence : nullptr;
		unsigned count = descriptor.count;
		auto cycle = descriptor.cycle == Clips::Cycle::Loop ? NiControllerSequence::kCycle_Loop : NiControllerSequence::kCycle_Clamp;
		bool valid = seq && !seq->manager && !seq->partnerSequence && !seq->unk6C && !seq->word70
			&& seq->state == NiControllerSequence::kState_Inactive && seq->numControlledBlocks == count
			&& seq->controlledBlocks && seq->idTags && seq->cycleType == cycle
			&& seq->beginKeyTime == 0 && Clips::ValidDuration(descriptor, seq->endKeyTime) && seq->frequency == 1
			&& (!seq->textKeyData || !seq->textKeyData->m_uiNumKeys);
		if (valid) for (unsigned i = 0; i < count; ++i) {
			const auto& tag = seq->idTags[i];
			const char* type = tag.m_kCtlrType.Get();
			if (!Clips::Allows(descriptor, tag.m_kAVObjectName.Get()) || !type || std::strcmp(type, "NiTransformController")
				|| seq->controlledBlocks[i].priority != descriptor.priority) { valid = false; break; }
			if (descriptor.clock == Clips::Clock::Paired) for (unsigned j = 0; j < i; ++j)
				if (!std::strcmp(tag.m_kAVObjectName.Get(), seq->idTags[j].m_kAVObjectName.Get())) valid = false;
		}
		if (valid) source.model = model;
		else Log("horse reaction: rejected source %s", path);
		return valid;
	}
	static bool StartSequence(unsigned id, Clip clip, float pairedPhase, float pairedFrequency)
	{
		if (s_busy || s_reset || !id || clip >= Count) return false;
		const auto& descriptor = *Clips::Get(clip);
		if (descriptor.clock == Clips::Clock::Paired && (!std::isfinite(pairedPhase)
			|| pairedPhase < 0 || pairedPhase > .25f || !std::isfinite(pairedFrequency)
			|| pairedFrequency <= .001f || pairedFrequency > 4)) return false;
		Operation operation;
		unsigned epoch = s_epoch;
		State* slot = nullptr;
		for (auto& state : s_states) {
			if (state.context.id == id && Channel(state.clip) == Channel(clip)) return false;
			if (!state.context.id && !slot) slot = &state;
		}
		for (const auto& state : s_states)
			if (state.context.id == id && !state.fading && !descriptor.interrupts
				&& Clips::Overlaps(*Clips::Get(state.clip), descriptor)) return false;
		Context context = Capture(id);
		if (!slot || !context.id || context.actor->IsDeleted() || context.actor->GetDisabled() || context.actor->GetDead() || !Load(clip) || epoch != s_epoch || !Current(context) || context.actor->GetDead() || context.actor->GetDisabled() || context.actor->IsDeleted()) return false;
		TempNiRefObject root(context.root), manager(context.manager);
		*slot = { context, clip, false };
		auto valid = [&]() { return epoch == s_epoch && !s_reset && Current(context) && !context.actor->GetDead()
			&& !context.actor->GetDisabled() && !context.actor->IsDeleted(); };
		auto* seq = Sequence(*slot);
		if (!seq) {
			auto* clone = static_cast<NiControllerSequence*>(s_sources[clip].model->controllerSequence->Clone());
			TempNiRefObject lease(clone);
			if (!clone || !valid() || !context.manager->AddSequence(clone, s_sources[clip].name, true)
				|| !valid() || Sequence(*slot) != clone) { Release(*slot, 0); return false; }
			seq = clone;
		}
		if (descriptor.clock == Clips::Clock::Paired) {
			bool bound = seq->controlledBlocks && seq->numControlledBlocks == descriptor.count;
			if (bound) for (unsigned i = 0; i < seq->numControlledBlocks; ++i)
				if (!seq->controlledBlocks[i].controller || !seq->controlledBlocks[i].blendInterpolator) bound = false;
			if (!bound) { Release(*slot, 0); return false; }
		}
		float phase = descriptor.clock == Clips::Clock::Own ? pairedPhase : 0;
		if (descriptor.clock == Clips::Clock::Paired) {
			if (!std::isfinite(context.data->timePassed) || std::fabs(context.data->timePassed) == FLT_MAX) {
				Release(*slot, 0); return false;
			}
			phase = pairedPhase; seq->frequency = pairedFrequency;
			slot->pairedClock = context.data->timePassed;
		}
		if (descriptor.clock == Clips::Clock::RiderIdle) {
			auto* base = context.data->idleAnim ? context.data->idleAnim->agSequence : nullptr;
			if (!base || base->manager != context.manager || base->state != NiControllerSequence::kState_Animating
				|| !std::isfinite(base->lastScaledTime) || !std::isfinite(base->frequency) || base->frequency <= 0
				|| std::fabs(base->endKeyTime - seq->endKeyTime) > descriptor.baseDurationTolerance) { Release(*slot, 0); return false; }
			slot->base = base; slot->startedAt = context.data->timePassed;
			phase = base->lastScaledTime; seq->frequency = base->frequency;
		}
		TempNiRefObject lease(seq);
		for (auto& other : s_states)
			if (&other != slot && other.context.id == id && !other.fading
				&& Clips::Overlaps(*Clips::Get(other.clip), descriptor)) Release(other, Clips::Get(other.clip)->interruptedEase);
		if (seq->state != NiControllerSequence::kState_Inactive) seq->Deactivate(0, false);
		if (!valid() || !seq->Activate(descriptor.priority, true, 1, descriptor.enterEase) || !valid()) {
			Release(*slot, 0); return false;
		}
		//private sequence: no animidle owner or automatic group/end-key dispatch
		HorseAnimClock::SeedPhase(seq, phase, context.data->timePassed);
		Log("horse reaction: %08X started %s", id, descriptor.name);
		return true;
	}
	bool Start(unsigned id, Clip clip)
	{
		const auto* descriptor = Clips::Get(clip);
		return descriptor && descriptor->clock != Clips::Clock::Paired && StartSequence(id, clip, 0, 1);
	}
	bool StartAt(unsigned id, Clip clip, float phase)
	{
		const auto* descriptor = Clips::Get(clip);
		return descriptor && descriptor->clock == Clips::Clock::Own && std::isfinite(phase)
			&& phase >= 0 && phase < descriptor->nominalDuration && StartSequence(id, clip, phase, 1);
	}
	bool StartPaired(unsigned id, Clip clip, float phase, float frequency)
	{
		const auto* descriptor = Clips::Get(clip);
		return descriptor && descriptor->clock == Clips::Clock::Paired && StartSequence(id, clip, phase, frequency);
	}
	bool FollowPaired(unsigned id, Clip clip, float phase, float frequency)
	{
		const auto* descriptor = Clips::Get(clip);
		if (s_busy || !descriptor || descriptor->clock != Clips::Clock::Paired || !std::isfinite(phase)
			|| phase < 0 || phase > descriptor->nominalDuration || !std::isfinite(frequency)
			|| frequency <= .001f || frequency > 4) return false;
		for (auto& state : s_states) if (state.context.id == id && state.clip == clip && !state.fading) {
			auto* seq = Sequence(state);
			if (!seq || (seq->state != NiControllerSequence::kState_Animating && seq->state != NiControllerSequence::kState_EaseIn)
				|| !std::isfinite(seq->lastScaledTime) || std::fabs(seq->lastScaledTime - phase) > .08f
				|| !std::isfinite(state.context.data->timePassed)
				|| state.context.data->timePassed < state.pairedClock
				|| state.context.data->timePassed - state.pairedClock > .25f) return false;
			seq->frequency = frequency;
			HorseAnimClock::SeedPhase(seq, phase, state.context.data->timePassed);
			state.pairedClock = state.context.data->timePassed;
			return true;
		}
		return false;
	}
	float Progress(unsigned id, Lane lane)
	{
		for (const auto& state : s_states) if (state.context.id == id && Channel(state.clip) == lane) {
			auto* seq = Sequence(state);
			if (seq && seq->state != NiControllerSequence::kState_Inactive && std::isfinite(seq->lastScaledTime))
				return Clips::Get(state.clip)->clock == Clips::Clock::RiderIdle ? state.context.data->timePassed-state.startedAt : seq->lastScaledTime;
		}
		return -1;
	}
	void Stop(unsigned id, Lane lane, float ease)
	{
		if (s_busy) {
			++s_epoch;
			for (auto& state : s_states) if (state.context.id == id && Channel(state.clip) == lane) {
				state.stopRequested = true; state.stopEase = ease;
			}
			return;
		}
		Operation operation;
		for (auto& state : s_states) if (state.context.id == id && Channel(state.clip) == lane
			&& (!state.fading || (ease <= 0 && Clips::Get(state.clip)->clock == Clips::Clock::Paired))) {
			Release(state, ease); return;
		}
	}
	bool Playing(unsigned id, Clip clip)
	{
		for (const auto& state : s_states) if (state.context.id == id && state.clip == clip) {
			auto* sequence = Sequence(state);
			return sequence && sequence->state != NiControllerSequence::kState_Inactive;
		}
		return false;
	}
	void StopClip(unsigned id, Clip clip, float ease)
	{
		const auto* descriptor = Clips::Get(clip);
		if (descriptor && descriptor->clock == Clips::Clock::Paired) {
			for (const auto& state : s_states) if (state.context.id == id && state.clip == clip) {
				Stop(id, Channel(clip), ease); return;
			}
			return;
		}
		if (Playing(id, clip)) Stop(id, Channel(clip), ease);
	}
	void Update()
	{
		if (s_busy) return;
		Operation operation;
		unsigned epoch = s_epoch;
		for (auto& state : s_states) {
			if (!state.context.id) continue;
			auto* seq = Sequence(state);
			const auto& descriptor = *Clips::Get(state.clip);
			if (!seq) { state = {}; continue; }
			if (seq->state == NiControllerSequence::kState_Inactive) {
				//paired ownership outlives its fade until the player's withdrawal releases the lane.
				if (descriptor.clock != Clips::Clock::Paired) state = {};
				continue;
			}
			if (state.context.actor->IsDeleted() || state.context.actor->GetDisabled() || state.context.actor->GetDead()) Release(state, 0);
			else if (descriptor.clock == Clips::Clock::RiderIdle && !state.fading) {
				auto* base = state.context.data->idleAnim ? state.context.data->idleAnim->agSequence : nullptr;
				if (!base || base != state.base || base->manager != state.context.manager
					|| base->state != NiControllerSequence::kState_Animating || !std::isfinite(base->frequency)
					|| base->frequency <= 0 || !std::isfinite(base->lastScaledTime)) Release(state, descriptor.interruptedEase);
				else {
					seq->frequency = base->frequency;
					HorseAnimClock::SeedPhase(seq, base->lastScaledTime, state.context.data->timePassed);
					if (state.context.data->timePassed-state.startedAt >= descriptor.activeSeconds) Release(state, descriptor.releaseEase);
				}
			}
			else if (descriptor.clock == Clips::Clock::Paired && !state.fading) {
				float elapsed = state.context.data->timePassed - state.pairedClock;
				if (!std::isfinite(elapsed) || elapsed < 0 || elapsed > .25f) Release(state, descriptor.interruptedEase);
			}
			else if (!state.fading && seq->lastScaledTime >= seq->endKeyTime - descriptor.releaseEase) Release(state, descriptor.releaseEase);
			if (epoch != s_epoch) return;
		}
	}
	void Reset()
	{
		++s_epoch;
		s_reset = true;
		if (!s_busy) { Operation operation; }
	}
}
