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
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::HorseReactionAnimation
{
	constexpr unsigned kSlots = 32;
	constexpr char kPriority = 98;
	static const char* const kNames[Count] = { "CareStill", "CareRide", "Greeting",
		"AlarmStill", "AlarmRide", "RecoveryStill", "RecoveryRide", "Tail",
		"CalmIdle", "CalmWalk", "CalmWalkBack", "CalmWalkLeft", "CalmWalkRight", "CalmTrot", "CalmTrotLeft", "CalmTrotRight",
		"CalmGallop", "CalmGallopLeft", "CalmGallopRight", "CalmSprint", "CalmSprintLeft", "CalmSprintRight",
		"CalmCanter", "CalmCanterLeft", "CalmCanterRight" };
	struct Source { KFModel* model = nullptr; NiFixedString name; bool tried = false; };
	struct Context {
		unsigned id = 0;
		Actor* actor = nullptr;
		AnimData* data = nullptr;
		NiNode* root = nullptr;
		NiControllerManager* manager = nullptr;
	};
	struct State { Context context; Clip clip = Count; bool fading = false, stopRequested = false; float stopEase = .65f, startedAt = 0; const NiControllerSequence* base = nullptr; };
	static Source s_sources[Count];
	static State s_states[kSlots];
	static unsigned s_epoch = 0;
	static bool s_busy = false, s_reset = false;

	static Lane Channel(Clip clip) { return clip == Tail ? Dropping : clip >= CalmRider ? Gesture : Head; }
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
	static bool Allowed(const char* name, Clip clip)
	{
		if (!name) return false;
		if (clip == Tail) return !std::strcmp(name, "Bip01 Tail01") || !std::strcmp(name, "Bip01 Tail02")
			|| !std::strcmp(name, "Bip01 Tail03") || !std::strcmp(name, "Bip01 Tail04") || !std::strcmp(name, "Bip01 Tail05");
		if (clip >= CalmRider) return !std::strcmp(name, "Bip01 R Hand");
		if (!std::strcmp(name, "Bip01 Ear L") || !std::strcmp(name, "Bip01 Ear R")) return true;
		return clip != CareRide && clip != AlarmRide && clip != RecoveryRide
			&& (!std::strcmp(name, "Bip01 Head") || !std::strcmp(name, "Bip01 Neck2"));
	}
	static bool Load(Clip clip)
	{
		auto& source = s_sources[clip];
		if (source.tried) return source.model != nullptr;
		source.tried = true;
		char path[160], name[96];
		sprintf_s(path, "Meshes\\drivables\\hap_horse\\reactions\\%s.kf", kNames[clip]);
		sprintf_s(name, "DrvHorseReaction_%s", kNames[clip]);
		source.name = NiFixedString::Intern(name);
		auto* loader = ModelLoader::GetSingleton();
		auto* model = loader ? loader->LoadKFModel(path) : nullptr;
		auto* seq = model ? model->controllerSequence : nullptr;
		unsigned count = clip >= CalmRider ? 1 : clip == Tail ? 5 : clip == CareRide || clip == AlarmRide || clip == RecoveryRide ? 2 : 4;
		bool valid = seq && !seq->manager && !seq->partnerSequence && !seq->unk6C && !seq->word70
			&& seq->state == NiControllerSequence::kState_Inactive && seq->numControlledBlocks == count
			&& seq->controlledBlocks && seq->idTags && seq->cycleType == (clip >= CalmRider ? NiControllerSequence::kCycle_Loop : NiControllerSequence::kCycle_Clamp)
			&& seq->beginKeyTime == 0 && (clip >= CalmRider ? (seq->endKeyTime > 0 && seq->endKeyTime <= 3.4f) : seq->endKeyTime == (clip == Tail ? 4.f : 3.f)) && seq->frequency == 1
			&& (!seq->textKeyData || !seq->textKeyData->m_uiNumKeys);
		if (valid) for (unsigned i = 0; i < count; ++i) {
			const auto& tag = seq->idTags[i];
			const char* type = tag.m_kCtlrType.Get();
			if (!Allowed(tag.m_kAVObjectName.Get(), clip) || !type || std::strcmp(type, "NiTransformController")
				|| seq->controlledBlocks[i].priority != kPriority) { valid = false; break; }
		}
		if (valid) source.model = model;
		else Log("horse reaction: rejected source %s", path);
		return valid;
	}
	bool Start(unsigned id, Clip clip)
	{
		if (s_busy || s_reset || !id || clip >= Count) return false;
		Operation operation;
		unsigned epoch = s_epoch;
		State* slot = nullptr;
		for (auto& state : s_states) {
			if (state.context.id == id && Channel(state.clip) == Channel(clip)) return false;
			if (!state.context.id && !slot) slot = &state;
		}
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
		float phase = 0;
		if (clip >= CalmRider) {
			auto* base = context.data->idleAnim ? context.data->idleAnim->agSequence : nullptr;
			if (!base || base->manager != context.manager || base->state != NiControllerSequence::kState_Animating
				|| !std::isfinite(base->lastScaledTime) || !std::isfinite(base->frequency) || base->frequency <= 0
				|| std::fabs(base->endKeyTime - seq->endKeyTime) > .001f) { Release(*slot, 0); return false; }
			slot->base = base; slot->startedAt = context.data->timePassed;
			phase = base->lastScaledTime; seq->frequency = base->frequency;
		}
		TempNiRefObject lease(seq);
		if (seq->state != NiControllerSequence::kState_Inactive) seq->Deactivate(0, false);
		if (!valid() || !seq->Activate(kPriority, true, 1, .45f) || !valid()) {
			Release(*slot, 0); return false;
		}
		//private sequence: no animidle owner or automatic group/end-key dispatch
		HorseAnimClock::SeedPhase(seq, phase, context.data->timePassed);
		Log("horse reaction: %08X started %s", id, kNames[clip]);
		return true;
	}
	float Progress(unsigned id, Lane lane)
	{
		for (const auto& state : s_states) if (state.context.id == id && Channel(state.clip) == lane) {
			auto* seq = Sequence(state);
			if (seq && seq->state != NiControllerSequence::kState_Inactive && std::isfinite(seq->lastScaledTime))
				return state.clip >= CalmRider ? state.context.data->timePassed-state.startedAt : seq->lastScaledTime;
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
		for (auto& state : s_states) if (state.context.id == id && Channel(state.clip) == lane && !state.fading) {
			Release(state, ease); return;
		}
	}
	void Update()
	{
		if (s_busy) return;
		Operation operation;
		unsigned epoch = s_epoch;
		for (auto& state : s_states) {
			if (!state.context.id) continue;
			auto* seq = Sequence(state);
			if (!seq || seq->state == NiControllerSequence::kState_Inactive) { state = {}; continue; }
			if (state.context.actor->IsDeleted() || state.context.actor->GetDisabled() || state.context.actor->GetDead()) Release(state, 0);
			else if (state.clip >= CalmRider && !state.fading) {
				auto* base = state.context.data->idleAnim ? state.context.data->idleAnim->agSequence : nullptr;
				if (!base || base != state.base || base->manager != state.context.manager
					|| base->state != NiControllerSequence::kState_Animating || !std::isfinite(base->frequency)
					|| base->frequency <= 0 || !std::isfinite(base->lastScaledTime)) Release(state, .2f);
				else {
					seq->frequency = base->frequency;
					HorseAnimClock::SeedPhase(seq, base->lastScaledTime, state.context.data->timePassed);
					if (state.context.data->timePassed-state.startedAt >= 2.35f) Release(state, .65f);
				}
			}
			else if (!state.fading && seq->lastScaledTime >= seq->endKeyTime - .65f) Release(state, .65f);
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
