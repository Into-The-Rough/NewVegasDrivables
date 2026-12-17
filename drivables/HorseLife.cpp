#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "HorseLife.h"
#include "HorseLifePolicy.h"
#include "HorseAnimClock.h"
#include "RideContinuation.h"
#include "SceneApi.h"
#include "SessionLimits.h"
#include "Log.h"
#include "src/HorseAnimationPreparation.h"
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace HorseLife
{
	constexpr unsigned kActors = 2, kModes = 4, kNoBank = GaitCount * 2;
	constexpr char kPriority = 97;
	constexpr UInt8 kHorseIdlePriority = 59;
	constexpr float kEase = .18f;
	constexpr float kIdleExitSeconds = .8f;
	static const char* const kGaits[GaitCount] = {
		"Idle", "Walk", "WalkBack", "WalkLeft", "WalkRight", "Trot", "TrotLeft", "TrotRight",
		"Gallop", "GallopLeft", "GallopRight", "Sprint", "SprintLeft", "SprintRight",
		"Canter", "CanterLeft", "CanterRight"
	};
	static const char* const kModesText[kModes] = { "Neutral", "Drive", "Brake", "Recovery" };
	struct Source
	{
		KFModel* model = nullptr;
		NiFixedString name;
		bool attempted = false, requested = false;
	};
	static Source s_sources[kActors][GaitCount][kModes];
	static unsigned s_priorityBank = kNoBank, s_priorityMask = 0, s_pending = 0;
	struct Context
	{
		UInt32 id = 0;
		Actor* actor = nullptr;
		AnimData* animation = nullptr;
		NiNode* root = nullptr;
		NiControllerManager* manager = nullptr;
	};
	struct State
	{
		Context contexts[kActors];
		const NiControllerSequence* base = nullptr;
		HorseLifePolicy::State policy;
		unsigned bank = kNoBank, epoch = 0, mask = 0;
		unsigned failed[kNoBank] = {};
		bool busy = false, cancel = false, active = false, fading = false;
		bool waitingForPivot = false;
		float diagnostic = 0;
	};
	static State s_states[Drivables::kMaxAiSessions + 1];

	static unsigned CurveGait(unsigned bank, unsigned anchor)
	{
		unsigned gait = bank - GaitCount;
		return gait == Walk && anchor ? WalkLeft + anchor - 1 : gait + anchor;
	}
	static unsigned CurveBank(unsigned gait)
	{
		if (gait == Walk || gait == WalkLeft || gait == WalkRight) return GaitCount + Walk;
		if (gait >= Trot && gait <= TrotRight) return GaitCount + Trot;
		if (gait >= Gallop && gait <= GallopRight) return GaitCount + Gallop;
		if (gait >= Sprint && gait <= SprintRight) return GaitCount + Sprint;
		if (gait >= Canter && gait <= CanterRight) return GaitCount + Canter;
		return gait;
	}
	static unsigned Count(unsigned bank)
	{
		return bank == kNoBank ? 0 : bank >= GaitCount ? 9
			: bank == Idle                             ? 4
													   : 3;
	}
	static Source& Asset(unsigned actor, unsigned bank, unsigned anchor)
	{
		return s_sources[actor][bank >= GaitCount ? CurveGait(bank, anchor / 3) : bank]
						[bank >= GaitCount ? anchor % 3 : anchor];
	}
	static unsigned Mask(unsigned bank, bool inertia)
	{
		unsigned mask = 0;
		for (unsigned anchor = 0; anchor < Count(bank); ++anchor) {
			unsigned mode = bank >= GaitCount ? anchor % 3 : anchor;
			if (!inertia || mode == 0 || mode == 3) mask |= 1u << anchor;
		}
		return mask;
	}

	static void RequestBank(unsigned bank, unsigned mask)
	{
		s_priorityBank = bank;
		s_priorityMask = mask;
		for (unsigned actor = 0; actor < kActors; ++actor)
			for (unsigned anchor = 0; anchor < Count(bank); ++anchor)
				if (mask & (1u << anchor)) {
					auto& source = Asset(actor, bank, anchor);
					if (!source.requested && !source.attempted) ++s_pending;
					source.requested = true;
				}
	}

	void RequestSources(bool inertia)
	{
		for (unsigned gait = 0; gait < GaitCount; ++gait)
			for (unsigned actor = 0; actor < kActors; ++actor)
				for (unsigned mode = 0; mode < Count(gait); ++mode)
					if (Mask(gait, inertia) & (1u << mode)) {
						auto& source = s_sources[actor][gait][mode];
						if (!source.requested && !source.attempted) ++s_pending;
						source.requested = true;
					}
	}

	static Context Capture(Actor* actor, AnimData* data)
	{
		if (!actor || !data || data->actor != actor || !data->nSceneRoot || !data->controllerMngr) return {};
		return { actor->refID, actor, data, data->nSceneRoot, data->controllerMngr };
	}
	static bool Current(const Context& context)
	{
		TESForm* form = context.id ? Drivables::LookupForm(context.id) : nullptr;
		if (!form || form != context.actor || !form->IsActor()) return false;
		Actor* actor = (Actor*)form;
		AnimData* data = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		return data && data == context.animation && data->actor == actor
			&& data->nSceneRoot == context.root && data->controllerMngr == context.manager;
	}
	static bool Same(const Context& a, const Context& b)
	{
		return a.id && a.id == b.id && a.actor == b.actor && a.animation == b.animation
			&& a.root == b.root && a.manager == b.manager;
	}
	static NiControllerSequence* Sequence(const Context& context, unsigned actor, unsigned bank, unsigned anchor)
	{
		if (bank >= kNoBank || !Current(context)) return nullptr;
		Source& source = Asset(actor, bank, anchor);
		if (!source.attempted) return nullptr;
		NiControllerSequence* sequence = context.manager->GetSequenceByName(source.name);
		return sequence && sequence->manager == context.manager ? sequence : nullptr;
	}
	static bool BaseCurrent(const Context& context, const Frame& frame)
	{
		if (!Current(context) || !frame.base) return false;
		AnimData* data = context.animation;
		NiControllerSequence* sequence = data->idleAnim ? data->idleAnim->agSequence : nullptr;
		return sequence == frame.base && sequence->manager == context.manager
			&& sequence->state == NiControllerSequence::kState_Animating
			&& sequence->cycleType == NiControllerSequence::kCycle_Loop
			&& sequence->destFrame == -FLT_MAX && std::isfinite(sequence->lastScaledTime)
			&& std::isfinite(sequence->frequency) && sequence->frequency > .001f;
	}
	static bool PivotActive(const Context& context)
	{
		static const NiFixedString names[] = {
			NiFixedString::Intern("Meshes\\Drivables\\HAP_Horse\\actions\\turn_left.kf"),
			NiFixedString::Intern("Meshes\\Drivables\\HAP_Horse\\actions\\turn_right.kf")
		};
		//0x498910 clears the idle slot while 0xa35030 leaves its sequence fading.
		for (const auto& name : names) {
			auto* sequence = context.manager->GetSequenceByName(name);
			if (sequence && sequence->manager == context.manager
				&& sequence->state != NiControllerSequence::kState_Inactive) return true;
		}
		return false;
	}
	static bool ValidSource(const NiControllerSequence* sequence, unsigned actor, bool idle)
	{
		if (!sequence || sequence->manager || sequence->partnerSequence || sequence->unk6C || sequence->word70
			|| sequence->state != NiControllerSequence::kState_Inactive || !sequence->controlledBlocks || !sequence->idTags
			|| sequence->cycleType != NiControllerSequence::kCycle_Loop || sequence->beginKeyTime != 0
			|| !std::isfinite(sequence->endKeyTime) || sequence->endKeyTime <= 0 || sequence->endKeyTime > 30.01f
			|| sequence->frequency != 1 || sequence->numControlledBlocks > 96 || !sequence->numControlledBlocks) return false;
		if (!idle && sequence->numControlledBlocks != (actor ? 2 : 4)) return false;
		static const char* const reins[4] = { "DrvHorseReinGripL", "DrvHorseReinGripR", "DrvHorseReinGuideL", "DrvHorseReinGuideR" };
		unsigned found = 0;
		for (unsigned i = 0; i < sequence->numControlledBlocks; ++i) {
			const char* name = sequence->idTags[i].m_kAVObjectName.Get();
			const char* type = sequence->idTags[i].m_kCtlrType.Get();
			if (!name || !type || std::strcmp(type, "NiTransformController")
				|| !std::strcmp(name, "Bip01") || !std::strcmp(name, "Bip01 NonAccum")) return false;
			if (!idle) {
				if (actor) {
					if (!std::strcmp(name, "Bip01 Spine")) found |= 1;
					if (!std::strcmp(name, "Bip01 Head")) found |= 2;
				}
				else for (unsigned j = 0; j < 4; ++j) if (!std::strcmp(name, reins[j])) found |= 1u << j;
			}
		}
		if (!idle && found != (actor ? 3u : 15u)) return false;
		const auto* keys = sequence->textKeyData;
		if (!keys || !keys->m_pKeys || keys->m_uiNumKeys != 4) return false;
		unsigned markers = 0;
		for (unsigned i = 0; i < 4; ++i) {
			const auto& key = keys->m_pKeys[i];
			const char* text = key.m_kText.Get();
			if (!text) return false;
			if (!std::strcmp(text, "m:stride") && key.m_fTime == 0) markers |= 1;
			else if (!std::strcmp(text, "m:stride_half") && std::fabs(key.m_fTime - sequence->endKeyTime * .5f) < .00001f) markers |= 2;
			else if (std::strcmp(text, "start") && std::strcmp(text, "end")) return false;
		}
		return markers == 3;
	}
	static bool Load(unsigned actor, unsigned bank, unsigned anchor)
	{
		Source& source = Asset(actor, bank, anchor);
		if (source.attempted) return source.model != nullptr;
		ModelLoader* loader = ModelLoader::GetSingleton();
		if (!loader) return false;
		HorseAnimationPreparation::Work work;
		if (!work) return false;
		source.attempted = true;
		if (source.requested) --s_pending;
		unsigned gait = bank >= GaitCount ? CurveGait(bank, anchor / 3) : bank;
		unsigned mode = bank >= GaitCount ? anchor % 3 : anchor;
		char path[160], name[96];
		sprintf_s(name, "DrvHorseLife_%s_%s_%s", actor ? "rider" : "horse", kGaits[gait], kModesText[mode]);
		source.name = NiFixedString::Intern(name);
		//animidle's native load path at 0x496630 supplies the meshes prefix
		sprintf_s(path, "Meshes\\drivables\\hap_horse\\life\\%s_%s_%s.kf", actor ? "rider" : "horse", kGaits[gait], kModesText[mode]);
		KFModel* model;
		{
			HorseAnimationPreparation::Timer timer(HorseAnimationPreparation::Stage::Load);
			model = loader->LoadKFModel(path);
		}
		bool valid;
		{
			HorseAnimationPreparation::Timer timer(HorseAnimationPreparation::Stage::Validate);
			valid = ValidSource(model ? model->controllerSequence : nullptr, actor, gait == Idle);
		}
		if (!valid) {
			Log("horse life: rejected %s model %p sequence %p", path, model, model ? model->controllerSequence : nullptr);
			if (model) HorseAnimationPreparation::ReleaseSource(loader, path);
			return false;
		}
		source.model = model;
		return true;
	}
	bool PrepareSource()
	{
		if (!s_pending) return false;
		for (unsigned actor = 0; actor < kActors; ++actor)
			for (unsigned anchor = 0; anchor < Count(s_priorityBank); ++anchor)
				if ((s_priorityMask & (1u << anchor)) && !Asset(actor, s_priorityBank, anchor).attempted) {
					Load(actor, s_priorityBank, anchor);
					return true;
				}
		for (unsigned gait = 0; gait < GaitCount; ++gait)
			for (unsigned actor = 0; actor < kActors; ++actor)
				for (unsigned mode = 0; mode < Count(gait); ++mode) {
					const auto& source = s_sources[actor][gait][mode];
					if (!source.requested || source.attempted) continue;
					Load(actor, gait, mode);
					return true;
				}
		return false;
	}

	template<class Valid>
	static bool Bind(State& state, const Context (&contexts)[kActors], unsigned bank, unsigned mask, Valid valid)
	{
		if (state.failed[bank] & mask) return false;
		for (unsigned actor = 0; actor < kActors; ++actor)
			for (unsigned anchor = 0; anchor < Count(bank); ++anchor)
				if ((mask & (1u << anchor)) && !Asset(actor, bank, anchor).model) return false;
		for (unsigned actor = 0; actor < kActors; ++actor)
			for (unsigned anchor = 0; anchor < Count(bank); ++anchor) {
				if (!(mask & (1u << anchor)) || Sequence(contexts[actor], actor, bank, anchor)) continue;
				HorseAnimationPreparation::Work work;
				if (!work) return false;
				auto failed = [&]() {
					if (valid()) {
						state.failed[bank] |= 1u << anchor;
						Log("horse life: bind failed actor %u bank %u anchor %u", actor, bank, anchor);
					}
					return false;
				};
				if (!valid()) return false;
				auto* source = Asset(actor, bank, anchor).model->controllerSequence;
				if (!ValidSource(source, actor, bank == Idle)) return failed();
				TempNiRefObject root(contexts[actor].root), manager(contexts[actor].manager);
				NiControllerSequence* clone;
				{
					HorseAnimationPreparation::Timer timer(HorseAnimationPreparation::Stage::Clone);
					clone = static_cast<NiControllerSequence*>(source->Clone());
				}
				if (!clone) return failed();
				TempNiRefObject lease(clone);
				if (!valid()) return false;
				if (!ValidSource(clone, actor, bank == Idle)) return failed();
				if (!actor && bank == Idle)
					for (unsigned block = 0; block < clone->numControlledBlocks; ++block)
						clone->controlledBlocks[block].priority = kHorseIdlePriority;
				bool added;
				{
					HorseAnimationPreparation::Timer timer(HorseAnimationPreparation::Stage::Bind);
					added = contexts[actor].manager->AddSequence(clone, Asset(actor, bank, anchor).name, true);
				}
				if (!valid()) return false;
				if (!added || Sequence(contexts[actor], actor, bank, anchor) != clone) return failed();
			}
		return true;
	}

	static void Stop(State& state, float ease)
	{
		Context contexts[kActors] = { state.contexts[0], state.contexts[1] };
		unsigned bank = state.bank;
		state.active = false;
		state.fading = ease > 0;
		for (unsigned actor = 0; actor < kActors; ++actor)
			for (unsigned anchor = Count(bank); anchor-- > 0; )
				if (NiControllerSequence* sequence = Sequence(contexts[actor], actor, bank, anchor)) {
					TempNiRefObject root(contexts[actor].root), manager(contexts[actor].manager), lease(sequence);
					if (sequence->state != NiControllerSequence::kState_Inactive) {
						float clock = contexts[actor].animation->timePassed;
						float level = 1;
						if (sequence->state == NiControllerSequence::kState_EaseIn)
							level = sequence->lastTime == -FLT_MAX || sequence->startTime == -FLT_MAX
									|| sequence->endTime <= sequence->startTime
								? 0
								: HorseLifePolicy::Clamp((clock - sequence->startTime) / (sequence->endTime - sequence->startTime), 0, 1);
						sequence->Deactivate(ease, false);
						if (ease > 0 && Current(contexts[actor]) && sequence->manager == contexts[actor].manager
							&& sequence->state == NiControllerSequence::kState_EaseOut && std::isfinite(clock)) {
							//knvse deactivateNoReset, retain partial entry instead of releasing from full weight
							float duration = level > .0001f ? ease / level : ease;
							sequence->startTime = clock - duration * (1 - level);
							sequence->endTime = clock + duration * level;
						}
					}
				}
	}
	struct Operation
	{
		State& state;
		Operation(State& value) : state(value) { state.busy = true; }
		~Operation()
		{
			if (state.cancel) {
				state.cancel = false;
				Stop(state, 0);
				state.contexts[0] = state.contexts[1] = {};
				state.base = nullptr;
				state.bank = kNoBank;
				state.policy = {};
				state.mask = 0;
				for (auto& failed : state.failed) failed = 0;
				state.cancel = state.fading = false;
			}
			state.busy = false;
		}
	};
	void Clear(unsigned slot)
	{
		if (slot >= Drivables::kMaxAiSessions + 1) return;
		State& state = s_states[slot];
		state.waitingForPivot = false;
		++state.epoch;
		state.cancel = true;
		if (!state.busy) { Operation operation(state); }
	}
	bool WaitingForPivot(unsigned slot)
	{
		return slot < Drivables::kMaxAiSessions + 1 && s_states[slot].waitingForPivot;
	}
	bool PoseActive(unsigned slot)
	{
		if (slot > Drivables::kMaxAiSessions) return false;
		const State& state = s_states[slot];
		if (state.busy || state.cancel || state.active) return true;
		if (!state.fading || state.bank >= kNoBank) return false;
		for (unsigned actor = 0; actor < kActors; ++actor)
			for (unsigned anchor = 0; anchor < Count(state.bank); ++anchor)
				if (auto* sequence = Sequence(state.contexts[actor], actor, state.bank, anchor))
					if (sequence->state != NiControllerSequence::kState_Inactive) return true;
		return false;
	}
	void Update(unsigned slot, const Frame& frame)
	{
		if (slot >= Drivables::kMaxAiSessions + 1) return;
		State& state = s_states[slot];
		if (state.busy) return;
		Operation operation(state);
		state.waitingForPivot = false;
		if (!frame.enabled) { state.cancel = true; return; }
		unsigned epoch = state.epoch;
		Context contexts[kActors] = { Capture(frame.horse, frame.horseAnimation), Capture(frame.rider, frame.riderAnimation) };
		auto horseToken = Drivables::RideContinuation::Capture(frame.horse, frame.horseAnimation);
		auto riderToken = Drivables::RideContinuation::Capture(frame.rider, frame.riderAnimation);
		auto contextValid = [&]() {
			return state.epoch == epoch && !state.cancel && Current(contexts[0]) && Current(contexts[1])
				&& Drivables::RideContinuation::Current(horseToken) && Drivables::RideContinuation::Current(riderToken);
		};
		auto valid = [&]() {
			return contextValid() && BaseCurrent(contexts[1], frame);
		};
		if (!Same(state.contexts[0], contexts[0]) || !Same(state.contexts[1], contexts[1])) {
			Stop(state, 0);
			if (!contextValid()) {
				state.cancel = true;
				return;
			}
			for (auto& failed : state.failed) failed = 0;
			state.contexts[0] = contexts[0]; state.contexts[1] = contexts[1];
			state.policy = {}; state.base = nullptr; state.bank = kNoBank;
		}
		state.waitingForPivot = frame.eligible && frame.gait == Idle && valid() && PivotActive(contexts[0]);
		if (!contextValid()) {
			state.cancel = true;
			return;
		}
		unsigned bank = frame.gait >= GaitCount ? Idle : frame.continuousCanter ? CurveBank(frame.gait)
																				: frame.gait;
		unsigned mask = Mask(bank, frame.inertia);
		RequestBank(bank, mask);
		bool hadBase = BaseCurrent(contexts[1], frame);
		auto preparationValid = [&]() {
			return contextValid() && (!hadBase || BaseCurrent(contexts[1], frame));
		};
		bool bound = !state.waitingForPivot && Bind(state, contexts, bank, mask, preparationValid);
		if (!preparationValid()) {
			state.cancel = true;
			return;
		}
		bool eligible = bound && frame.eligible && frame.gait < GaitCount && !state.waitingForPivot && valid();
		state.policy.Step(frame.speed, frame.fatigue, frame.dt, eligible);
		if (!eligible) {
			if (state.active) Stop(state, state.bank == Idle ? kIdleExitSeconds : kEase);
			return;
		}
		auto ready = [&]() { return valid() && (frame.gait != Idle || !PivotActive(contexts[0])); };
		if (state.bank != bank || state.mask != mask || (state.active && state.base != frame.base)) {
			bool crossBank = state.active && state.bank != bank && state.bank != kNoBank;
			Stop(state, crossBank ? kEase : 0);
			if (!ready()) { state.cancel = true; return; }
			state.bank = bank;
			state.mask = mask;
			state.fading = false;
		}
		if (state.fading) {
			for (unsigned actor = 0; actor < kActors; ++actor)
				for (unsigned anchor = 0; anchor < Count(bank); ++anchor)
					if (auto* sequence = Sequence(contexts[actor], actor, bank, anchor))
						if (sequence->state != NiControllerSequence::kState_Inactive) return;
			state.fading = false;
		}
		float modes[kModes], weights[9] = {};
		state.policy.Weights(bank == Idle, modes, frame.inertia);
		float total = 0;
		for (unsigned anchor = 0; anchor < Count(bank); ++anchor) {
			float curve = bank >= GaitCount ? frame.curves[anchor / 3] : 1;
			if (!std::isfinite(curve) || curve < 0 || curve > 1) { state.cancel = true; return; }
			weights[anchor] = modes[bank >= GaitCount ? anchor % 3 : anchor] * curve;
			total += weights[anchor];
		}
		if (std::fabs(total - 1) > .001f) { state.cancel = true; return; }
		if (!state.active) {
			Stop(state, 0);
			if (!ready()) { state.cancel = true; return; }
			float phase = frame.base->lastScaledTime;
			if (bank == Idle) phase = std::fmod(phase, 10.0f / 3.0f) + (contexts[0].id % 9) * (10.0f / 3.0f);
			for (unsigned actor = 0; actor < kActors; ++actor)
				for (unsigned anchor = 0; anchor < Count(bank); ++anchor) {
					if (!(mask & (1u << anchor))) continue;
					auto* sequence = Sequence(contexts[actor], actor, bank, anchor);
					auto* leader = Sequence(contexts[actor], actor, bank, 0);
					if (!sequence || !leader || !ready()) { state.cancel = true; return; }
					TempNiRefObject root(contexts[actor].root), manager(contexts[actor].manager), lease(sequence);
					sequence->frequency = anchor || bank == Idle ? 1 : frame.base->frequency;
					bool activated;
					{
						HorseAnimationPreparation::Timer timer(HorseAnimationPreparation::Stage::Activate);
						activated = sequence->Activate(kPriority, true, weights[anchor], kEase, anchor ? leader : nullptr);
					}
					if (!ready()) {
						state.cancel = true;
						return;
					}
					if (!activated) {
						state.failed[bank] |= 1u << anchor;
						Log("horse life: activation failed actor %u bank %u anchor %u", actor, bank, anchor);
						Stop(state, 0);
						return;
					}
					if (!anchor) HorseAnimClock::SeedPhase(sequence, phase, contexts[actor].animation->timePassed);
				}
			state.base = frame.base;
			state.active = true;
			state.diagnostic = 0;
			Log("horse life: slot %u active %s horse %08X rider %08X", slot,
				bank >= GaitCount ? kGaits[bank - GaitCount] : kGaits[bank], contexts[0].id, contexts[1].id);
		}
		for (unsigned actor = 0; actor < kActors; ++actor)
			for (unsigned anchor = 0; anchor < Count(bank); ++anchor) {
				if (!(mask & (1u << anchor))) continue;
				auto* sequence = Sequence(contexts[actor], actor, bank, anchor);
				if (!sequence || sequence->state == NiControllerSequence::kState_Inactive) { state.cancel = true; return; }
				sequence->weight = weights[anchor];
				sequence->frequency = anchor || bank == Idle ? 1 : frame.base->frequency;
			}
		if (std::isfinite(frame.dt) && frame.dt > 0) state.diagnostic -= frame.dt;
		if (state.diagnostic <= 0) {
			state.diagnostic = slot ? 10 : 5;
			Log("horse life: slot %u balance %.3f recovery %.3f speed %.1f", slot,
				state.policy.balance, state.policy.recovery, frame.speed);
		}
	}
}
