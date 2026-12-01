#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "HorseMotion.h"
#include "HorseMotionPolicy.h"
#include "HorseAnimClock.h"
#include "RideContinuation.h"
#include "SceneApi.h"
#include "SessionLimits.h"
#include "Log.h"
#include "src/HorseAnimationPreparation.h"
#include <cfloat>
#include <cmath>
#include <cstring>

namespace HorseMotion
{
	constexpr unsigned kActors = 2;
	constexpr unsigned kAnchors = 3;
	//0xa37260 blends only two tiers, share horse actions at 60 above movement at 30
	constexpr char kPriority[kActors] = {60, 95};
	constexpr float kEase = 0.12f;
	constexpr float kMaxHandoffSeconds = 10.0f;
	static const char* const kPaths[GaitCount][kActors][kAnchors] = {
		{{"Meshes\\drivables\\horse_motion\\horse\\mtdodgeforward.kf", "Meshes\\drivables\\horse_motion\\horse\\mtjumploopleft.kf", "Meshes\\drivables\\horse_motion\\horse\\mtjumploopright.kf"},
			{"Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_Canter.kf", "Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_CanterLeft.kf", "Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_CanterRight.kf"}},
		{{"Meshes\\drivables\\horse_motion\\horse\\mtforward.kf", "Meshes\\drivables\\horse_motion\\horse\\mtleft.kf", "Meshes\\drivables\\horse_motion\\horse\\mtright.kf"},
			{"Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_Walk.kf", "Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_WalkLeft.kf", "Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_WalkRight.kf"}},
		{{"Meshes\\drivables\\horse_motion\\horse\\mtfastforward.kf", "Meshes\\drivables\\horse_motion\\horse\\mtfastleft.kf", "Meshes\\drivables\\horse_motion\\horse\\mtfastright.kf"},
			{"Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_Trot.kf", "Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_TrotLeft.kf", "Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_TrotRight.kf"}},
		{{"Meshes\\drivables\\horse_motion\\horse\\mtjumploopforward.kf", "Meshes\\drivables\\horse_motion\\horse\\mtjumploopbackward.kf", "Meshes\\drivables\\horse_motion\\horse\\mtdodgeback.kf"},
			{"Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_Gallop.kf", "Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_GallopLeft.kf", "Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_GallopRight.kf"}},
		{{"Meshes\\drivables\\horse_motion\\horse\\mtfastbackward.kf", "Meshes\\drivables\\horse_motion\\horse\\mtdodgeleft.kf", "Meshes\\drivables\\horse_motion\\horse\\mtdodgeright.kf"},
			{"Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_Sprint.kf", "Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_SprintLeft.kf", "Meshes\\drivables\\horse_motion\\rider\\SpecialIdle_DrvHorse_Rider_SprintRight.kf"}},
		{{"Meshes\\drivables\\horse_motion\\horse\\footwork\\Piaffe.kf", "Meshes\\drivables\\horse_motion\\horse\\footwork\\SidestepLeft.kf", "Meshes\\drivables\\horse_motion\\horse\\footwork\\SidestepRight.kf"},
			{"Meshes\\drivables\\horse_motion\\rider\\footwork\\SpecialIdle_DrvHorse_Rider_Piaffe.kf", "Meshes\\drivables\\horse_motion\\rider\\footwork\\SpecialIdle_DrvHorse_Rider_SidestepLeft.kf", "Meshes\\drivables\\horse_motion\\rider\\footwork\\SpecialIdle_DrvHorse_Rider_SidestepRight.kf"}}};
	static NiFixedString* Names(unsigned gait = Canter)
	{
		static NiFixedString names[GaitCount][kAnchors] = {
			{NiFixedString::Intern("DrvHorseMotion_Canter"), NiFixedString::Intern("DrvHorseMotion_CanterLeft"), NiFixedString::Intern("DrvHorseMotion_CanterRight")},
			{NiFixedString::Intern("DrvHorseMotion_Walk"), NiFixedString::Intern("DrvHorseMotion_WalkLeft"), NiFixedString::Intern("DrvHorseMotion_WalkRight")},
			{NiFixedString::Intern("DrvHorseMotion_Trot"), NiFixedString::Intern("DrvHorseMotion_TrotLeft"), NiFixedString::Intern("DrvHorseMotion_TrotRight")},
			{NiFixedString::Intern("DrvHorseMotion_Gallop"), NiFixedString::Intern("DrvHorseMotion_GallopLeft"), NiFixedString::Intern("DrvHorseMotion_GallopRight")},
			{NiFixedString::Intern("DrvHorseMotion_Sprint"), NiFixedString::Intern("DrvHorseMotion_SprintLeft"), NiFixedString::Intern("DrvHorseMotion_SprintRight")},
			{NiFixedString::Intern("DrvHorseMotion_Piaffe"), NiFixedString::Intern("DrvHorseMotion_SidestepLeft"), NiFixedString::Intern("DrvHorseMotion_SidestepRight")}};
		return names[gait];
	}
	static KFModel* s_models[GaitCount][kActors][kAnchors] = {};
	static bool s_attempted[GaitCount][kActors][kAnchors] = {};
	static bool s_available[GaitCount] = {};
	static unsigned s_requested = 0, s_finished = 0, s_priority = GaitCount;

	struct Context
	{
		UInt32 actorID = 0;
		Actor* actor = nullptr;
		AnimData* animation = nullptr;
		NiNode* root = nullptr;
		NiControllerManager* manager = nullptr;
	};
	struct State
	{
		Context actors[kActors];
		Drivables::RideContinuation::Token tokens[kActors];
		const NiControllerSequence* bases[kActors] = {};
		HorseMotionPolicy::Curve curve;
		unsigned epoch = 0, gait = Canter, outgoing = GaitCount, failed = 0;
		float blend = 0;
		bool holding = false;
		bool busy = false, cancel = false, active = false, fading = false;
		bool waitingForOverlay = false;
	};
	static State s_states[Drivables::kMaxAiSessions + 1];

	static bool Marked(const NiControllerSequence* sequence, unsigned gait)
	{
		const NiTextKeyExtraData* keys = sequence->textKeyData;
		if (!keys || !keys->m_pKeys || keys->m_uiNumKeys > 64) return false;
		constexpr float durations[GaitCount] = {2.0f / 3.0f, 32.0f / 30, 0.8f, 0.6f, 16.0f / 30, 1.2f};
		unsigned found = 0;
		for (unsigned i = 0; i < keys->m_uiNumKeys; ++i) {
			const auto& key = keys->m_pKeys[i];
			const char* text = key.m_kText.Get();
			if (!text) continue;
			if (!std::strcmp(text, "m:stride") && std::fabs(key.m_fTime) < 0.00001f) found |= 1;
			if (!std::strcmp(text, "m:stride_half")
				&& std::fabs(key.m_fTime - sequence->endKeyTime * 0.5f) < 0.00001f) found |= 2;
		}
		return found == 3 && sequence->beginKeyTime == 0
			&& std::fabs(sequence->endKeyTime - durations[gait]) < 0.00002f;
	}
	static bool SourceReady(const NiControllerSequence* sequence, unsigned gait)
	{
		return sequence && !sequence->manager && !sequence->partnerSequence
			&& !sequence->word70 && !sequence->unk6C
			&& sequence->state == NiControllerSequence::kState_Inactive
			&& sequence->controlledBlocks && sequence->idTags && sequence->textKeyData
			&& sequence->cycleType == NiControllerSequence::kCycle_Loop && Marked(sequence, gait);
	}

	static Context Capture(const ActorPose& pose)
	{
		AnimData* data = pose.animation;
		if (!pose.actor || !data || data->actor != pose.actor || !data->nSceneRoot
			|| !data->controllerMngr) return {};
		return { pose.actor->refID, pose.actor, data, data->nSceneRoot, data->controllerMngr };
	}

	static bool Current(const Context& context)
	{
		if (!context.actorID) return false;
		TESForm* form = Drivables::LookupForm(context.actorID);
		if (form != context.actor || !form->IsActor()) return false;
		Actor* actor = (Actor*)form;
		AnimData* data = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		return data && data == context.animation && data->actor == actor
			&& data->nSceneRoot == context.root && data->controllerMngr == context.manager;
	}

	static NiControllerSequence* Sequence(const Context& context, unsigned anchor, unsigned gait = Canter)
	{
		if (!Current(context)) return nullptr;
		NiControllerSequence* sequence = context.manager->GetSequenceByName(Names(gait)[anchor]);
		return sequence && sequence->manager == context.manager ? sequence : nullptr;
	}

	static bool BaseCurrent(const Context& context, const ActorPose& pose, unsigned actor)
	{
		if (!Current(context) || !pose.base) return false;
		AnimData* data = context.animation;
		NiControllerSequence* current = actor
			? (data->idleAnim ? data->idleAnim->agSequence : nullptr)
			: data->animSequence[AnimData::kSequence_Movement];
		return current == pose.base && current->manager == context.manager
			&& current->state == NiControllerSequence::kState_Animating
			&& current->cycleType == NiControllerSequence::kCycle_Loop
			&& std::isfinite(current->frequency) && current->frequency > 0.001f
			&& current->destFrame == -FLT_MAX;
	}

	static bool Same(const Context& one, const Context& two)
	{
		return one.actorID && one.actorID == two.actorID && one.actor == two.actor
			&& one.animation == two.animation && one.root == two.root && one.manager == two.manager;
	}

	static float EaseLevel(const NiControllerSequence* sequence, float clock)
	{
		if (sequence->state == NiControllerSequence::kState_Inactive
			|| sequence->lastTime == -FLT_MAX) return 0;
		if (sequence->state == NiControllerSequence::kState_Animating) return 1;
		if (sequence->startTime == -FLT_MAX || !std::isfinite(clock)
			|| sequence->endTime <= sequence->startTime) return 0;
		//0xa34ba0 evaluates native ease against the owning animation clock
		float elapsed = (clock - sequence->startTime) / (sequence->endTime - sequence->startTime);
		float level = sequence->state == NiControllerSequence::kState_EaseIn ? elapsed : 1 - elapsed;
		return std::fmax(0.0f, std::fmin(1.0f, level));
	}

	static float NativeHandoff(const Context contexts[2])
	{
		float remaining = 0;
		for (unsigned actor = 0; actor < kActors; ++actor) {
			const auto& context = contexts[actor];
			if (!Current(context)) continue;
			const auto* data = context.animation;
			auto consider = [&](const NiControllerSequence* sequence) {
				if (!sequence || sequence->manager != context.manager
					|| sequence->state == NiControllerSequence::kState_Inactive
					|| sequence->state == NiControllerSequence::kState_Animating) return;
				float time = sequence->startTime == -FLT_MAX ? sequence->endTime
															 : sequence->endTime - data->timePassed;
				if (std::isfinite(time) && time > 0 && time < kMaxHandoffSeconds) remaining = std::fmax(remaining, time);
			};
			for (const auto* sequence : data->animSequence) consider(sequence);
			consider(data->animSeq100);
			if (data->idleAnim) consider(data->idleAnim->agSequence);
			if (data->queuedIdleAnim) {
				consider(data->queuedIdleAnim->agSequence);
				remaining = std::fmax(remaining, kEase);
			}
		}
		return remaining > 0 ? remaining + kEase : 0;
	}

	static bool FinishFade(State& state, float remaining)
	{
		bool pending = false;
		for (unsigned gait : {state.gait, state.outgoing})
			if (gait < GaitCount)
				for (const auto& context : state.actors)
					for (unsigned anchor = 0; anchor < kAnchors; ++anchor)
						if (auto* sequence = Sequence(context, anchor, gait)) {
							if (sequence->state == NiControllerSequence::kState_Inactive) continue;
							pending = true;
							if (sequence->state != NiControllerSequence::kState_EaseOut
								|| sequence->startTime == -FLT_MAX) continue;
							//deactivate resets ease to one, retime the native fade without raising its level
							HorseMotionPolicy::ExtendFade(context.animation->timePassed, remaining,
								sequence->startTime, sequence->endTime);
						}
		state.fading = pending;
		if (!pending) state.outgoing = GaitCount;
		return !pending;
	}

	static void StopBank(const Context (&contexts)[kActors], unsigned gait, float ease)
	{
		if (gait >= GaitCount) return;
		for (const Context& context : contexts)
			for (unsigned anchor = kAnchors; anchor-- > 0; )
				if (NiControllerSequence* sequence = Sequence(context, anchor, gait)) {
					TempNiRefObject root(context.root), manager(context.manager), lease(sequence);
					if (sequence->state != NiControllerSequence::kState_Inactive) {
						float clock = context.animation->timePassed;
						float level = EaseLevel(sequence, clock);
						sequence->Deactivate(ease, false);
						if (ease > 0 && Current(context) && sequence->manager == context.manager
							&& sequence->state == NiControllerSequence::kState_EaseOut && std::isfinite(clock)) {
							//knvse deactivateNoReset, preserve a partially entered pose when releasing it
							float duration = level > .0001f ? ease / level : ease;
							sequence->startTime = clock - duration * (1 - level);
							sequence->endTime = clock + duration * level;
						}
					}
				}
	}

	static void Stop(State& state, float ease)
	{
		Context contexts[kActors] = {state.actors[0], state.actors[1]};
		unsigned gait = state.gait, outgoing = state.outgoing;
		state.active = false;
		state.fading = ease > 0;
		state.holding = false;
		StopBank(contexts, gait, ease);
		StopBank(contexts, outgoing, ease);
		if (!ease) state.outgoing = GaitCount;
	}

	static bool Entered(const State& state, unsigned gait)
	{
		for (const auto& context : state.actors)
			for (unsigned anchor = 0; anchor < kAnchors; ++anchor) {
				auto* sequence = Sequence(context, anchor, gait);
				if (!sequence || sequence->state != NiControllerSequence::kState_Animating
					|| sequence->lastTime == -FLT_MAX) return false;
			}
		return true;
	}

	bool FootworkReady(unsigned slot)
	{
		if (slot > Drivables::kMaxAiSessions) return false;
		const auto& state = s_states[slot];
		return state.active && state.gait == Footwork && state.outgoing == GaitCount
			&& !state.busy && !state.cancel && !state.fading && !state.holding
			&& !state.waitingForOverlay && Entered(state, Footwork);
	}

	static bool SetWeights(State& state, unsigned gait, const float values[kAnchors], float scale)
	{
		for (const auto& context : state.actors)
			for (unsigned anchor = 0; anchor < kAnchors; ++anchor) {
				auto* sequence = Sequence(context, anchor, gait);
				if (!sequence || sequence->state == NiControllerSequence::kState_Inactive) return false;
				sequence->weight = values[anchor] * scale;
			}
		return true;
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
				state.actors[0] = state.actors[1] = {};
				state.bases[0] = state.bases[1] = nullptr;
				state.curve = {};
				state.waitingForOverlay = false;
				state.failed = 0;
				state.cancel = false;
			}
			state.busy = false;
		}
	};

	bool Available(unsigned gait)
	{
		if (gait < GaitCount) return s_available[gait];
		for (bool available : s_available)
			if (!available) return false;
		return true;
	}

	bool Ready() { return Available(); }

	static bool Bound(const State& state, unsigned gait)
	{
		if (!Available(gait) || gait >= GaitCount || (state.failed & (1u << gait))) return false;
		for (const auto& context : state.actors)
			for (unsigned anchor = 0; anchor < kAnchors; ++anchor)
				if (!Sequence(context, anchor, gait)) return false;
		return true;
	}

	bool Prepared(Actor* horse, unsigned gait)
	{
		if (!horse || gait >= GaitCount) return false;
		for (const auto& state : s_states)
			if (!state.busy && !state.cancel && state.actors[0].actor == horse
				&& Drivables::RideContinuation::Current(state.tokens[0])
				&& Drivables::RideContinuation::Current(state.tokens[1]) && Bound(state, gait)) return true;
		return false;
	}

	void RequestSources()
	{
		s_requested |= ((1u << GaitCount) - 1) & ~s_finished;
	}

	Status ReadStatus(unsigned slot)
	{
		if (slot > Drivables::kMaxAiSessions) return {};
		const State& state = s_states[slot];
		return {state.active, state.fading, state.busy, state.cancel, state.gait,
			state.curve.value, state.curve.velocity, state.waitingForOverlay};
	}

	bool PrepareSource()
	{
		if (!s_requested) return false;
		const unsigned order[] = {s_priority, Walk, Canter, Trot, Gallop, Sprint, Footwork};
		for (unsigned gait : order) {
			if (gait >= GaitCount || !(s_requested & (1u << gait))) continue;
			for (unsigned actor = 0; actor < kActors; ++actor)
				for (unsigned anchor = 0; anchor < kAnchors; ++anchor) {
					if (s_attempted[gait][actor][anchor]) continue;
					ModelLoader* loader = ModelLoader::GetSingleton();
					if (!loader) return true;
					HorseAnimationPreparation::Work work;
					if (!work) return true;
					s_attempted[gait][actor][anchor] = true;
					KFModel* model;
					{
						HorseAnimationPreparation::Timer timer(HorseAnimationPreparation::Stage::Load);
						model = loader->LoadKFModel(kPaths[gait][actor][anchor]);
					}
					bool valid;
					{
						HorseAnimationPreparation::Timer timer(HorseAnimationPreparation::Stage::Validate);
						valid = SourceReady(model ? model->controllerSequence : nullptr, gait);
					}
					if (!valid) {
						Log("horse motion: unusable source %s", kPaths[gait][actor][anchor]);
						if (model) HorseAnimationPreparation::ReleaseSource(loader, kPaths[gait][actor][anchor]);
					} else {
						s_models[gait][actor][anchor] = model;
						Names();
						bool complete = true;
						for (const auto& models : s_models[gait])
							for (auto* source : models) complete = complete && source;
						s_available[gait] = complete;
					}
					return true;
				}
			s_finished |= 1u << gait;
			s_requested &= ~(1u << gait);
		}
		return false;
	}

	enum class Binding {
		Pending,
		Ready,
		Failed
	};

	template<class Valid>
	static Binding Bind(State& state, unsigned actor, unsigned gait, Valid valid)
	{
		Context context = state.actors[actor];
		for (unsigned anchor = 0; anchor < kAnchors; ++anchor) {
			if (Sequence(context, anchor, gait)) continue;
			HorseAnimationPreparation::Work work;
			if (!work) return Binding::Pending;
			NiControllerSequence* source = s_models[gait][actor][anchor]->controllerSequence;
			NiControllerSequence* clone = nullptr;
			auto failed = [&](const char* stage) {
				Log("horse motion: bind failed actor %u anchor %u ref %08X stage %s source %p owner %p state %u clone %p owner %p",
					actor, anchor, context.actorID, stage, source, source ? source->manager : nullptr,
					source ? source->state : 0xFFFFFFFFu, clone, clone ? clone->manager : nullptr);
				return Binding::Failed;
			};
			if (!valid()) return Binding::Pending;
			//0xa3265f preserves source ownership; only private unbound sources may be cloned
			if (!SourceReady(source, gait)) return failed("source");
			TempNiRefObject root(context.root), manager(context.manager);
			//native clone allocates a base 0x74-byte sequence, not a bs group sequence
			{
				HorseAnimationPreparation::Timer timer(HorseAnimationPreparation::Stage::Clone);
				clone = static_cast<NiControllerSequence*>(source->Clone());
			}
			if (!clone) return failed("clone");
			TempNiRefObject lease(clone);
			if (!valid()) return Binding::Pending;
			if (!SourceReady(clone, gait)) return failed("clone-source");
			for (unsigned i = 0; i < clone->numControlledBlocks; ++i)
				clone->controlledBlocks[i].priority = kPriority[actor];
			bool added;
			{
				HorseAnimationPreparation::Timer timer(HorseAnimationPreparation::Stage::Bind);
				added = context.manager->AddSequence(clone, Names(gait)[anchor], true);
			}
			if (!valid()) return Binding::Pending;
			if (!added) return failed("add");
			if (Sequence(context, anchor, gait) != clone) return failed("lookup");
		}
		return Binding::Ready;
	}

	void Clear(unsigned slot)
	{
		if (slot >= Drivables::kMaxAiSessions + 1) return;
		State& state = s_states[slot];
		++state.epoch;
		state.cancel = true;
		if (state.busy) return;
		Operation operation(state);
	}
	bool CurveWeights(unsigned slot, float out[3])
	{
		if (slot >= Drivables::kMaxAiSessions + 1 || !s_states[slot].active) return false;
		if (s_states[slot].gait == Footwork) return false;
		float curve = s_states[slot].curve.value;
		out[0] = 1 - std::fabs(curve);
		out[1] = curve < 0 ? -curve : 0;
		out[2] = curve > 0 ? curve : 0;
		return true;
	}

	static int PublishedActorPose(unsigned slot, Actor* actor, AnimData* animation, PoseClock& out, unsigned role)
	{
		out = {};
		if (slot > Drivables::kMaxAiSessions) return -1;
		const State& state = s_states[slot];
		if (state.busy || state.cancel || state.holding || state.outgoing < GaitCount) return -1;
		if (!state.active) {
			if (!state.fading) return 0;
			for (unsigned anchor = 0; anchor < kAnchors; ++anchor) {
				auto* sequence = Sequence(state.actors[role], anchor, state.gait);
				if (sequence && sequence->state != NiControllerSequence::kState_Inactive) return -1;
			}
			return 0;
		}
		if (state.actors[role].actor != actor
			|| state.actors[role].animation != animation || !Current(state.actors[role])) return -1;
		for (unsigned anchor = 0; anchor < kAnchors; ++anchor) {
			NiControllerSequence* sequence = Sequence(state.actors[role], anchor, state.gait);
			if (!sequence || sequence->state != NiControllerSequence::kState_Animating
				|| sequence->destFrame != -FLT_MAX || !std::isfinite(sequence->lastScaledTime)
				|| !std::isfinite(sequence->weight) || !std::isfinite(sequence->frequency)) return -1;
			out.time[anchor] = sequence->lastScaledTime;
			out.weights[anchor] = sequence->weight;
			if (!anchor) {
				out.gait = state.gait;
				out.identity = reinterpret_cast<std::uintptr_t>(sequence);
				out.frequency = sequence->frequency;
			}
		}
		return 1;
	}
	int PublishedPose(unsigned slot, Actor* horse, AnimData* animation, PoseClock& out)
	{
		return PublishedActorPose(slot, horse, animation, out, 0);
	}
	int PublishedRiderPose(unsigned slot, Actor* rider, AnimData* animation, PoseClock& out)
	{
		return PublishedActorPose(slot, rider, animation, out, 1);
	}

	bool OverlayReady(unsigned slot)
	{
		if (slot > Drivables::kMaxAiSessions) return false;
		const auto& state = s_states[slot];
		if (state.waitingForOverlay) return false;
		PoseClock pose;
		for (unsigned actor = 0; actor < kActors; ++actor)
			if (PublishedActorPose(slot, state.actors[actor].actor, state.actors[actor].animation, pose, actor) < 0) return false;
		return true;
	}

	void Update(unsigned slot, const Frame& frame)
	{
		if (slot >= Drivables::kMaxAiSessions + 1) return;
		State& state = s_states[slot];
		if (state.busy) return;
		Operation operation(state);
		const unsigned epoch = state.epoch;
		if (!frame.enabled) { state.cancel = true; return; }
		unsigned gait = frame.gait;
		const ActorPose poses[kActors] = { frame.horse, frame.rider };
		Context contexts[kActors] = { Capture(poses[0]), Capture(poses[1]) };
		auto horseToken = Drivables::RideContinuation::Capture(poses[0].actor, poses[0].animation);
		auto riderToken = Drivables::RideContinuation::Capture(poses[1].actor, poses[1].animation);
		auto valid = [&]() {
			return state.epoch == epoch && !state.cancel
				&& Drivables::RideContinuation::Current(horseToken)
				&& Drivables::RideContinuation::Current(riderToken)
				&& BaseCurrent(contexts[0], poses[0], 0) && BaseCurrent(contexts[1], poses[1], 1)
				&& (state.outgoing >= GaitCount || Entered(state, state.outgoing));
		};

		auto contextValid = [&]() {
			return state.epoch == epoch && !state.cancel
				&& Current(contexts[0]) && Current(contexts[1])
				&& Drivables::RideContinuation::Current(horseToken)
				&& Drivables::RideContinuation::Current(riderToken);
		};
		for (unsigned actor = 0; actor < kActors; ++actor)
			if (!Same(contexts[actor], state.actors[actor])) {
				Stop(state, 0);
				if (!contextValid()) {
					state.cancel = true;
					return;
				}
				state.failed = 0;
				state.actors[0] = contexts[0];
				state.actors[1] = contexts[1];
				state.curve = {};
				break;
			}
		if (!contextValid()) {
			state.cancel = true;
			return;
		}
		state.tokens[0] = horseToken;
		state.tokens[1] = riderToken;
		unsigned prepareGait = gait < GaitCount ? gait : Walk;
		s_requested |= (1u << prepareGait) & ~s_finished;
		s_priority = prepareGait;
		bool prepared = Bound(state, prepareGait);
		if (!prepared && Available(prepareGait) && !(state.failed & (1u << prepareGait))) {
			bool hadBase = BaseCurrent(contexts[0], poses[0], 0) && BaseCurrent(contexts[1], poses[1], 1);
			bool hadBindings = state.active && Bound(state, state.gait);
			auto preparationValid = [&]() {
				return contextValid() && (!hadBase || (BaseCurrent(contexts[0], poses[0], 0) && BaseCurrent(contexts[1], poses[1], 1)))
					&& (!hadBindings || Bound(state, state.gait));
			};
			for (unsigned actor = 0; actor < kActors; ++actor) {
				Binding binding = Bind(state, actor, prepareGait, preparationValid);
				if (!preparationValid()) {
					state.cancel = true;
					return;
				}
				if (binding == Binding::Failed) state.failed |= 1u << prepareGait;
				if (binding != Binding::Ready) break;
			}
			prepared = Bound(state, prepareGait);
		}
		bool bankReady = gait < GaitCount && prepared;
		bool eligible = bankReady && frame.eligible && BaseCurrent(contexts[0], poses[0], 0)
			&& BaseCurrent(contexts[1], poses[1], 1);
		bool changed = state.gait != gait || state.bases[0] != poses[0].base || state.bases[1] != poses[1].base;
		//0xa37260 ignores the third priority, finish the overlay before moving its support tier
		bool wait = frame.overlayActive && !state.fading
			&& (state.waitingForOverlay || (state.active ? !eligible || changed : eligible));
		if (wait != state.waitingForOverlay)
			Log("horse motion: slot %u overlay handoff %s", slot, wait ? "waiting" : "released");
		state.waitingForOverlay = wait;
		if (wait) return;
		HorseMotionPolicy::Weights weights = gait < GaitCount
			? state.curve.Step(frame.yawRate, frame.turnCapacity, frame.turnDeadZone, frame.dt)
			: state.curve.Step(0, 1, 0, frame.dt);
		if (gait == Footwork) {
			float side = std::isfinite(frame.footworkSide) ? std::fmax(-1.0f, std::fmin(1.0f, frame.footworkSide)) : 0;
			state.curve.value = side;
			state.curve.velocity = 0;
			weights = {1 - std::fabs(side), side < 0 ? -side : 0, side > 0 ? side : 0};
		}
		float values[kAnchors] = {weights.straight, weights.left, weights.right};
		float handoff = (state.active && !eligible) || state.fading ? NativeHandoff(contexts) : 0;
		if (state.fading && !FinishFade(state, handoff)) return;
		state.holding = state.active && !eligible && frame.moving && bankReady;
		if (!eligible && !state.holding) {
			if (state.active) Stop(state, std::fmax(kEase, handoff));
			return;
		}
		if (state.active && !SetWeights(state, state.gait, values, 1)) {
			state.cancel = true;
			return;
		}
		if (state.outgoing < GaitCount) {
			if (Entered(state, state.gait) && std::isfinite(frame.dt))
				state.blend = std::fmin(1.0f, state.blend + std::fmax(0.0f, frame.dt) / kEase);
			float blend = state.blend * state.blend * (3 - 2 * state.blend);
			if (!SetWeights(state, state.gait, values, blend)
				|| !SetWeights(state, state.outgoing, values, 1 - blend)) {
				state.cancel = true;
				return;
			}
			if (state.blend < 1) return;
			StopBank(contexts, state.outgoing, 0);
			if (state.epoch != epoch || state.cancel || !Current(contexts[0]) || !Current(contexts[1])) {
				state.cancel = true;
				return;
			}
			state.outgoing = GaitCount;
			Log("horse motion: slot %u gait blend complete %s", slot, GaitName(state.gait, 0));
		}
		if (state.holding) return;
		if (!valid()) {
			state.cancel = true;
			return;
		}
		bool switching = state.active && state.gait != gait;
		if (switching && !Entered(state, state.gait)) return;
		if (!state.active || switching) {
			if (switching) {
				state.outgoing = state.gait;
				state.blend = 0;
			}
			state.gait = gait;
			if (!switching) Stop(state, 0);
			if (!valid()) { state.cancel = true; return; }
			for (unsigned actor = 0; actor < kActors; ++actor) {
				float phase = gait == Footwork ? 0 : poses[actor].base->lastScaledTime;
				float rate = gait == Footwork ? 1.0f : poses[actor].base->frequency;
				for (unsigned anchor = 0; anchor < kAnchors; ++anchor) {
					NiControllerSequence* sequence = Sequence(contexts[actor], anchor, gait);
					NiControllerSequence* leader = Sequence(contexts[actor], 0, gait);
					if (!sequence || !leader || !valid()) { state.cancel = true; return; }
					TempNiRefObject root(contexts[actor].root), manager(contexts[actor].manager), lease(sequence);
					//0xa34ba0 divides mapped partner time by frequency before the incremental clock
					sequence->frequency = anchor ? 1.0f : rate;
					//native crossfade lowers tier ease and reveals straight movement, mix weights at full ease
					bool activated;
					{
						HorseAnimationPreparation::Timer timer(HorseAnimationPreparation::Stage::Activate);
						activated = sequence->Activate(kPriority[actor], true, switching ? 0 : values[anchor], switching ? 0 : kEase,
							anchor ? leader : nullptr);
					}
					if (!valid()) { state.cancel = true; return; }
					if (!activated) {
						Log("horse motion: activation failed, returning to native curve clips");
						state.failed |= 1u << gait;
						Stop(state, 0);
						return;
					}
					if (!anchor) HorseAnimClock::SeedPhase(sequence, phase, poses[actor].animation->timePassed);
				}
			}
			state.bases[0] = poses[0].base;
			state.bases[1] = poses[1].base;
			state.active = true;
			Log("horse motion: slot %u %s active horse %08X rider %08X", slot, GaitName(gait, 0),
				contexts[0].actorID, contexts[1].actorID);
		}
		state.bases[0] = poses[0].base;
		state.bases[1] = poses[1].base;
		for (unsigned actor = 0; actor < kActors; ++actor)
			for (unsigned anchor = 0; anchor < kAnchors; ++anchor) {
				NiControllerSequence* sequence = Sequence(contexts[actor], anchor, gait);
				if (!sequence || sequence->state == NiControllerSequence::kState_Inactive) {
					state.cancel = true;
					return;
				}
				sequence->weight = switching ? 0 : values[anchor];
				sequence->frequency = anchor || gait == Footwork ? 1.0f : poses[actor].base->frequency;
			}
	}
}
