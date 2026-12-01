#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "HorseMovingCare.h"
#include "HorseAnimClock.h"
#include "RideContinuation.h"
#include "SceneApi.h"
#include "Log.h"
#include <cfloat>
#include <cmath>
#include <cstring>

namespace Drivables::HorseMovingCare
{
	constexpr unsigned kHorse = 0, kRider = 1, kActors = 2, kGaits = 2;
	constexpr unsigned kTrot = 5, kCanter = 14;
	constexpr unsigned kWaitNative = 1, kWaitPhase = 2, kWaitOwner = 4, kWaitLayers = 8, kWaitPose = 16;
	constexpr char kPriority = 98;
	constexpr float kReturn = 3.2f, kDuration = 4, kEase = .2f, kAdmissionWait = 4;
	constexpr float kPoseTolerance = .002f, kClockTolerance = .025f, kMaxGap = .2f;
	static const char* const kBones[kActors][25] = {
		{ "DrvHorseReinGripR", "DrvHorseReinGuideR" },
		{ "Bip01 Spine1", "Bip01 Spine2", "Bip01 R Clavicle", "Bip01 R UpperArm",
		  "Bip01 R Forearm", "Bip01 R Hand", "Bip01 R ForeTwist", "Bip01 L UpperArm",
		  "Bip01 L Forearm", "Bip01 L Hand", "Bip01 R Thumb1", "Bip01 R Thumb11",
		  "Bip01 R Thumb12", "Bip01 R Finger1", "Bip01 R Finger11", "Bip01 R Finger12",
		  "Bip01 R Finger2", "Bip01 R Finger21", "Bip01 R Finger22", "Bip01 R Finger3",
		  "Bip01 R Finger31", "Bip01 R Finger32", "Bip01 R Finger4", "Bip01 R Finger41",
		  "Bip01 R Finger42" }
	};
	struct Source { KFModel* model = nullptr; NiFixedString name; bool tried = false; };
	static Source s_sources[kGaits][kActors];
	struct Context {
		unsigned id = 0;
		Actor* actor = nullptr;
		AnimData* data = nullptr;
		NiNode* root = nullptr;
		NiControllerManager* manager = nullptr;
	};
	struct PoseClock {
		std::uintptr_t identity = 0;
		float phase = 0, rate = 0;
		bool published = false;
		float weights[3] = { 1, 0, 0 };
		unsigned state = 0;
		const char* reason = "not read";
	};
	enum class Stage { None, Pending, Playing, Fading };
	struct State {
		unsigned ids[kActors] = {}, gait = kGaits, currentGait = 0, diagnostics = 0;
		Context contexts[kActors];
		PoseClock observed[kActors];
		std::uintptr_t bases[kActors] = {}, poses[kActors] = {}, sequences[kActors] = {};
		float clocks[kActors] = {}, seededTime[kActors] = { -FLT_MAX, -FLT_MAX };
		float elapsed = 0, settled = 0, phase = 0, rate = 0, authored = 0, fading = 0;
		Stage stage = Stage::None;
		Result ending = Result::None;
		bool initialized = false, tracking = false, crossed = false, returned[kActors] = {}, contact[kActors] = {};
	};
	struct Outcome { unsigned horse = 0, rider = 0; Result result = Result::None; };
	static State s_state;
	static Outcome s_outcome;
	static unsigned s_epoch = 0;
	static bool s_busy = false, s_reset = false, s_hardCancel = false, s_softCancel = false;

	bool Supported(unsigned gait) { return gait == kTrot || gait == kCanter; }
	static unsigned Bank(unsigned gait) { return gait == kTrot ? 0 : gait == kCanter ? 1 : kGaits; }
	static float Cycle(unsigned bank) { return bank ? 2.f / 3 : .8f; }
	static bool ClockValue(float value) { return std::isfinite(value) && value != FLT_MAX && value != -FLT_MAX; }
	static bool Rate(float value) { return std::isfinite(value) && value >= .5f && value <= 2; }

	static Context Capture(unsigned id, const HorseMotion::ActorPose* pose = nullptr, bool alive = true)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor() || (pose && form != pose->actor)) return {};
		auto* actor = (Actor*)form;
		if (alive && (actor->IsDeleted() || actor->GetDisabled() || actor->GetDead())) return {};
		auto* data = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		if (!data || data->actor != actor || !data->nSceneRoot || !data->controllerMngr
			|| (pose && data != pose->animation)) return {};
		return { id, actor, data, data->nSceneRoot, data->controllerMngr };
	}
	static bool Current(const Context& context, bool alive = false)
	{
		auto now = Capture(context.id, nullptr, alive);
		return now.id && now.actor == context.actor && now.data == context.data
			&& now.root == context.root && now.manager == context.manager;
	}
	static NiControllerSequence* Sequence(const Context& context, unsigned bank, unsigned actor)
	{
		if (bank >= kGaits || !Current(context) || !s_sources[bank][actor].model) return nullptr;
		auto* sequence = context.manager->GetSequenceByName(s_sources[bank][actor].name);
		return sequence && sequence->manager == context.manager ? sequence : nullptr;
	}
	static void Finish(Result result, const char* reason)
	{
		State old = s_state;
		unsigned epoch = s_epoch;
		s_state = {};
		s_outcome = {};
		s_hardCancel = s_softCancel = false;
		for (unsigned actor = 0; actor < kActors; ++actor)
			if (auto* sequence = Sequence(old.contexts[actor], old.gait, actor)) {
				if (old.sequences[actor] && old.sequences[actor] != reinterpret_cast<std::uintptr_t>(sequence)) continue;
				TempNiRefObject root(old.contexts[actor].root), manager(old.contexts[actor].manager), lease(sequence);
				if (sequence->state != NiControllerSequence::kState_Inactive) sequence->Deactivate(0, false);
			}
		if (epoch == s_epoch && !s_reset && result != Result::None && old.ids[kHorse]) {
			s_outcome = { old.ids[kHorse], old.ids[kRider], result };
			const char* stage = old.stage == Stage::Pending ? "pending" : old.stage == Stage::Playing ? "playing" : "fading";
			Log("horse moving care: %08X finished result %u at %.3f; %s stage %s gait %u elapsed %.3f phase %.6f",
				old.ids[kHorse], unsigned(result), old.authored, reason, stage, old.currentGait, old.elapsed, old.phase);
			if (result != Result::Completed) {
				const auto& h = old.observed[0]; const auto& r = old.observed[1];
				Log("horse moving care: last poses horse %s state %u phase %.6f rate %.3f weights %.4f/%.4f/%.4f; rider %s state %u phase %.6f rate %.3f weights %.4f/%.4f/%.4f",
					h.reason, h.state, h.phase, h.rate, h.weights[0], h.weights[1], h.weights[2],
					r.reason, r.state, r.phase, r.rate, r.weights[0], r.weights[1], r.weights[2]);
			}
		}
	}
	struct Operation {
		Operation() { s_busy = true; }
		~Operation() {
			if (s_reset || s_hardCancel) Finish(s_reset ? Result::None : Result::Cancelled, s_reset ? "reset" : "explicit cancel");
			if (s_reset) s_outcome = {};
			s_reset = s_hardCancel = false;
			if (s_state.stage == Stage::None) s_softCancel = false;
			s_busy = false;
		}
	};
	bool Request(unsigned horseID, unsigned riderID)
	{
		if (s_busy || s_reset || !horseID || !riderID || horseID == riderID || s_state.stage != Stage::None) return false;
		s_state = {};
		s_state.ids[kHorse] = horseID; s_state.ids[kRider] = riderID;
		s_state.stage = Stage::Pending;
		s_outcome = {};
		s_softCancel = s_hardCancel = false;
		return true;
	}
	bool OwnsPose(unsigned horseID, unsigned riderID)
	{
		return s_state.stage != Stage::None && s_state.ids[kHorse] == horseID && s_state.ids[kRider] == riderID;
	}
	bool ContactReached(unsigned horseID, unsigned riderID)
	{
		return OwnsPose(horseID, riderID) && s_state.contact[0] && s_state.contact[1]
			&& (s_state.stage == Stage::Playing || s_state.ending == Result::Completed);
	}
	Result TakeResult(unsigned horseID, unsigned riderID)
	{
		if (s_busy || s_outcome.horse != horseID || s_outcome.rider != riderID) return Result::None;
		Result result = s_outcome.result;
		s_outcome = {};
		return result;
	}
	void Cancel(unsigned horseID, bool immediate)
	{
		if (!horseID || s_state.ids[kHorse] != horseID) return;
		++s_epoch;
		if (s_busy || immediate || s_state.stage == Stage::Pending) {
			s_hardCancel = true;
			if (!s_busy) { Operation operation; }
		} else s_softCancel = true;
	}
	void Reset()
	{
		++s_epoch; s_reset = true;
		if (!s_busy) { Operation operation; }
	}
	static bool Load(unsigned bank, unsigned actor)
	{
		auto& source = s_sources[bank][actor];
		if (source.tried) return source.model != nullptr;
		source.tried = true;
		static const char* const paths[kGaits][kActors] = {
			{ "Meshes\\drivables\\hap_horse\\care\\Reins_Trot.kf", "Meshes\\drivables\\hap_horse\\care\\Rider_Trot.kf" },
			{ "Meshes\\drivables\\hap_horse\\care\\Reins_Canter.kf", "Meshes\\drivables\\hap_horse\\care\\Rider_Canter.kf" }
		};
		static const char* const names[kGaits][kActors] = {
			{ "DrvHorseMovingCare_Reins_Trot", "DrvHorseMovingCare_Rider_Trot" },
			{ "DrvHorseMovingCare_Reins_Canter", "DrvHorseMovingCare_Rider_Canter" }
		};
		source.name = NiFixedString::Intern(names[bank][actor]);
		auto* loader = ModelLoader::GetSingleton();
		auto* model = loader ? loader->LoadKFModel(paths[bank][actor]) : nullptr;
		auto* sequence = model ? model->controllerSequence : nullptr;
		unsigned count = actor == kHorse ? 2 : 25, found = 0;
		bool valid = sequence && !sequence->manager && !sequence->partnerSequence && !sequence->unk6C && !sequence->word70
			&& sequence->state == NiControllerSequence::kState_Inactive && sequence->numControlledBlocks == count
			&& sequence->controlledBlocks && sequence->idTags && sequence->cycleType == NiControllerSequence::kCycle_Clamp
			&& sequence->beginKeyTime == 0 && sequence->endKeyTime == kDuration && sequence->frequency == 1
			&& (!sequence->textKeyData || !sequence->textKeyData->m_uiNumKeys);
		if (valid) for (unsigned block = 0; block < count; ++block) {
			const auto& tag = sequence->idTags[block];
			const char* name = tag.m_kAVObjectName.Get();
			const char* type = tag.m_kCtlrType.Get();
			if (!name || !type || std::strcmp(type, "NiTransformController")
				|| !sequence->controlledBlocks[block].interpolator || sequence->controlledBlocks[block].priority != kPriority) { valid = false; break; }
			unsigned bit = 0;
			for (unsigned bone = 0; bone < count; ++bone) if (!std::strcmp(name, kBones[actor][bone])) bit = 1u << bone;
			if (!bit || (found & bit)) { valid = false; break; }
			found |= bit;
		}
		if (valid && found == (1u << count) - 1) source.model = model;
		else Log("horse moving care: rejected source %s", paths[bank][actor]);
		return source.model != nullptr;
	}
	static bool ReadClock(const HorseMotion::ActorPose& pose, const Context& context, unsigned actor, unsigned bank, PoseClock& out)
	{
		out = {};
		auto fail = [&](const char* reason) { out.reason = reason; return false; };
		if (!Current(context, true)) return fail("owner");
		auto* current = actor == kHorse ? context.data->animSequence[AnimData::kSequence_Movement]
			: context.data->idleAnim ? context.data->idleAnim->agSequence : nullptr;
		if (!current || current != pose.base || current->manager != context.manager) return fail("base owner");
		out = { reinterpret_cast<std::uintptr_t>(current), current->lastScaledTime, current->frequency };
		out.state = current->state;
		if (current->state != NiControllerSequence::kState_Animating) return fail("base state");
		if (current->cycleType != NiControllerSequence::kCycle_Loop
			|| current->partnerSequence || current->destFrame != -FLT_MAX || current->beginKeyTime != 0
			|| !std::isfinite(current->endKeyTime) || std::fabs(current->endKeyTime - Cycle(bank)) > .001f) return fail("base contract");
		{
			HorseMotion::PoseClock published;
			int owner = actor == kHorse ? HorseMotion::PublishedPose(0, context.actor, context.data, published)
				: HorseMotion::PublishedRiderPose(0, context.actor, context.data, published);
			if (owner < 0) return fail("published handoff");
			if (owner > 0) {
				out = { published.identity, published.time[0], published.frequency, true };
				out.state = NiControllerSequence::kState_Animating;
				for (unsigned anchor = 0; anchor < 3; ++anchor) out.weights[anchor] = published.weights[anchor];
				if (!published.identity) return fail("published owner");
				if (published.weights[0] < .999f || published.weights[1] > .001f || published.weights[2] > .001f) return fail("curve settling");
			}
		}
		if (!ClockValue(out.phase) || out.phase < 0 || out.phase > Cycle(bank)) return fail("phase range");
		if (!Rate(out.rate)) return fail("rate range");
		out.reason = "ready";
		return true;
	}
	static bool BeginFade(Result ending)
	{
		s_state.stage = Stage::Fading; s_state.ending = ending; s_state.fading = 0;
		unsigned epoch = s_epoch;
		for (unsigned actor = 0; actor < kActors; ++actor) {
			Context context = s_state.contexts[actor];
			auto* sequence = Sequence(context, s_state.gait, actor);
			if (!sequence || reinterpret_cast<std::uintptr_t>(sequence) != s_state.sequences[actor]
				|| sequence->state != NiControllerSequence::kState_Animating) return false;
			TempNiRefObject root(context.root), manager(context.manager), lease(sequence);
			//0xa34ba0 keeps sampling during ordinary ease-out; no frozen transition pose.
			sequence->Deactivate(kEase, false);
			if (epoch != s_epoch || s_reset || s_hardCancel || !Current(context)
				|| Sequence(context, s_state.gait, actor) != sequence || sequence->state != NiControllerSequence::kState_EaseOut) return false;
		}
		return true;
	}
	static void Admission(unsigned reason, const PoseClock (&clocks)[kActors])
	{
		if (s_state.diagnostics & reason) return;
		s_state.diagnostics |= reason;
		const char* label = reason == kWaitNative ? "native pose" : reason == kWaitPhase ? "matching phase/rate"
			: reason == kWaitOwner ? "pose handoff" : reason == kWaitPose ? "riding pose readiness" : "existing pose layers";
		Log("horse moving care: %08X waiting for %s after %.3fs; horse %s state %u phase %.6f rate %.3f weights %.4f/%.4f/%.4f; rider %s state %u phase %.6f rate %.3f weights %.4f/%.4f/%.4f",
			s_state.ids[0], label, s_state.elapsed, clocks[0].reason, clocks[0].state, clocks[0].phase, clocks[0].rate,
			clocks[0].weights[0], clocks[0].weights[1], clocks[0].weights[2], clocks[1].reason, clocks[1].state, clocks[1].phase, clocks[1].rate,
			clocks[1].weights[0], clocks[1].weights[1], clocks[1].weights[2]);
	}
	void Update(const Frame& frame)
	{
		if (s_busy || s_state.stage == Stage::None) return;
		Operation operation;
		const unsigned epoch = s_epoch, bank = Bank(frame.gait);
		s_state.currentGait = frame.gait;
		if (!frame.eligible) { Finish(Result::Cancelled, "unsafe ride"); return; }
		if (!frame.layersReady && s_state.stage != Stage::Pending) { Finish(Result::Cancelled, "pose layer resumed"); return; }
		if (!frame.poseReady && s_state.stage != Stage::Pending) { Finish(Result::Cancelled, "riding pose lost"); return; }
		if (s_state.initialized && s_state.gait != bank) {
			if (s_state.stage != Stage::Pending) { Finish(Result::Cancelled, "gait changed"); return; }
			s_state.settled = 0; s_state.tracking = s_state.crossed = false;
		}
		const HorseMotion::ActorPose poses[kActors] = { frame.horse, frame.rider };
		Context contexts[kActors] = { Capture(s_state.ids[0], &poses[0]), Capture(s_state.ids[1], &poses[1]) };
		if (!contexts[0].id || !contexts[1].id) { Finish(Result::Cancelled, "actor context lost"); return; }
		auto horse = RideContinuation::Capture(contexts[0].actor, contexts[0].data);
		auto rider = RideContinuation::Capture(contexts[1].actor, contexts[1].data);
		auto valid = [&]() {
			if (epoch != s_epoch || s_reset || s_hardCancel || !Current(contexts[0], true)
				|| !Current(contexts[1], true) || !RideContinuation::Current(horse) || !RideContinuation::Current(rider)) return false;
			for (unsigned actor = 0; actor < kActors; ++actor) {
				PoseClock now;
				bool ready = ReadClock(poses[actor], contexts[actor], actor, bank, now);
				s_state.observed[actor] = now;
				if (!ready || now.identity != s_state.poses[actor]) return false;
				float distance = std::fabs(now.phase - s_state.phase);
				if (distance > Cycle(bank) / 2) distance = Cycle(bank) - distance;
				if (distance > kPoseTolerance || std::fabs(now.rate - s_state.rate) > .03f) return false;
			}
			return true;
		};
		float elapsed = 0;
		for (unsigned actor = 0; actor < kActors; ++actor) {
			float clock = contexts[actor].data->timePassed;
			if (!ClockValue(clock)) { Finish(Result::Unavailable, "invalid animation clock"); return; }
			if (s_state.initialized) {
				if (!Current(s_state.contexts[actor])) { Finish(Result::Cancelled, "actor context changed"); return; }
				float delta = clock - s_state.clocks[actor];
				if (!std::isfinite(delta) || delta < 0 || delta > kMaxGap) { Finish(Result::Unavailable, "animation clock discontinuity"); return; }
				if (actor == kHorse) elapsed = delta;
				else if (std::fabs(delta - elapsed) > kClockTolerance) { Finish(Result::Unavailable, "actor clock delta mismatch"); return; }
			}
			s_state.contexts[actor] = contexts[actor]; s_state.clocks[actor] = clock;
		}
		s_state.initialized = true; s_state.gait = bank; s_state.elapsed += elapsed;
		if (s_state.stage == Stage::Pending && s_state.elapsed > kAdmissionWait) { Finish(Result::Unavailable, "admission timeout"); return; }
		if (!frame.poseReady || bank >= kGaits) {
			s_state.settled = 0; s_state.tracking = s_state.crossed = false;
			Admission(kWaitPose, s_state.observed);
			return;
		}
		PoseClock clocks[kActors];
		bool horseReady = ReadClock(poses[0], contexts[0], 0, bank, clocks[0]);
		bool riderReady = ReadClock(poses[1], contexts[1], 1, bank, clocks[1]);
		s_state.observed[0] = clocks[0]; s_state.observed[1] = clocks[1];
		if (!horseReady || !riderReady) {
			if (s_state.stage != Stage::Pending) Finish(Result::Cancelled, "native pose changed");
			else { s_state.settled = 0; s_state.tracking = s_state.crossed = false; Admission(kWaitNative, clocks); }
			return;
		}
		float difference = std::fabs(clocks[0].phase - clocks[1].phase);
		if (difference > Cycle(bank) / 2) difference = Cycle(bank) - difference;
		if (difference > kPoseTolerance || std::fabs(clocks[0].rate - clocks[1].rate) > .03f
			|| clocks[0].published != clocks[1].published) {
			if (s_state.stage == Stage::Pending) { s_state.settled = 0; s_state.tracking = s_state.crossed = false; Admission(kWaitPhase, clocks); }
			else Finish(Result::Unavailable, "pose phase/rate mismatch");
			return;
		}
		float advance = 0;
		if (s_state.tracking) {
			bool changed = false;
			for (unsigned actor = 0; actor < kActors; ++actor)
				if (s_state.bases[actor] != reinterpret_cast<std::uintptr_t>(poses[actor].base)
					|| s_state.poses[actor] != clocks[actor].identity) changed = true;
			if (changed) {
				if (s_state.stage != Stage::Pending) { Finish(Result::Cancelled, "base pose replaced"); return; }
				s_state.settled = 0; s_state.tracking = s_state.crossed = false; Admission(kWaitOwner, clocks);
			}
		}
		if (s_state.tracking) {
			advance = clocks[kRider].phase - s_state.phase;
			if (advance < -.00001f) { advance += Cycle(bank); s_state.crossed = true; }
			else if (advance < 0) advance = 0;
			float low = (std::fmin)(s_state.rate, clocks[kRider].rate) * elapsed;
			float high = (std::fmax)(s_state.rate, clocks[kRider].rate) * elapsed;
			if (advance < low - kClockTolerance || advance > high + kClockTolerance
				|| (!elapsed && std::fabs(advance) > .00001f)) { Finish(Result::Unavailable, "gait clock discontinuity"); return; }
		}
		for (unsigned actor = 0; actor < kActors; ++actor) {
			s_state.bases[actor] = reinterpret_cast<std::uintptr_t>(poses[actor].base);
			s_state.poses[actor] = clocks[actor].identity;
		}
		if (s_state.stage == Stage::Pending && s_state.tracking) s_state.settled += elapsed;
		s_state.tracking = true; s_state.phase = clocks[kRider].phase; s_state.rate = clocks[kRider].rate;
		if (s_state.stage == Stage::Pending) {
			if (!frame.layersReady) {
				s_state.settled = 0; s_state.tracking = s_state.crossed = false; Admission(kWaitLayers, clocks);
				return;
			}
			if (s_state.settled < .2f || !s_state.crossed || s_state.phase > .15f) return;
			for (unsigned actor = 0; actor < kActors; ++actor) {
				bool loaded = Load(bank, actor);
				if (!valid()) { Finish(Result::Cancelled, "load callback changed pair"); return; }
				if (!loaded) { Finish(Result::Unavailable, "source unavailable"); return; }
				TempNiRefObject root(contexts[actor].root), manager(contexts[actor].manager);
				auto* sequence = Sequence(contexts[actor], bank, actor);
				if (!sequence) {
					auto* clone = static_cast<NiControllerSequence*>(s_sources[bank][actor].model->controllerSequence->Clone());
					TempNiRefObject lease(clone);
					if (!valid()) { Finish(Result::Cancelled, "clone callback changed pair"); return; }
					if (!clone) { Finish(Result::Unavailable, "clone failed"); return; }
					s_state.sequences[actor] = reinterpret_cast<std::uintptr_t>(clone);
					bool bound = contexts[actor].manager->AddSequence(clone, s_sources[bank][actor].name, true);
					if (!valid()) { Finish(Result::Cancelled, "bind callback changed pair"); return; }
					if (!bound || Sequence(contexts[actor], bank, actor) != clone) { Finish(Result::Unavailable, "bind failed or replaced"); return; }
					sequence = clone;
				}
				if (sequence->state != NiControllerSequence::kState_Inactive) { Finish(Result::Unavailable, "private sequence occupied"); return; }
				s_state.sequences[actor] = reinterpret_cast<std::uintptr_t>(sequence);
			}
			s_state.authored = s_state.phase;
			s_state.stage = Stage::Playing;
			for (unsigned actor = 0; actor < kActors; ++actor) {
				auto* sequence = Sequence(contexts[actor], bank, actor);
				if (!sequence || reinterpret_cast<std::uintptr_t>(sequence) != s_state.sequences[actor]) { Finish(Result::Unavailable, "bound sequence replaced"); return; }
				TempNiRefObject root(contexts[actor].root), manager(contexts[actor].manager), lease(sequence);
				sequence->frequency = s_state.rate;
				bool started = sequence->Activate(kPriority, true, 1, 0);
				if (!valid()) { Finish(Result::Cancelled, "activate callback changed pair"); return; }
				if (!started || Sequence(contexts[actor], bank, actor) != sequence
					|| sequence->state != NiControllerSequence::kState_Animating) { Finish(Result::Unavailable, "activation failed or replaced"); return; }
				HorseAnimClock::SeedPhase(sequence, s_state.authored, contexts[actor].data->timePassed);
				s_state.seededTime[actor] = sequence->lastTime;
			}
			for (unsigned actor = 0; actor < kActors; ++actor) {
				auto* sequence = Sequence(contexts[actor], bank, actor);
				if (!sequence || reinterpret_cast<std::uintptr_t>(sequence) != s_state.sequences[actor]
					|| sequence->state != NiControllerSequence::kState_Animating) { Finish(Result::Unavailable, "paired activation lost"); return; }
			}
			Log("horse moving care: %08X started %s phase %.3f rate %.3f", s_state.ids[0], bank ? "Canter" : "Trot", s_state.authored, s_state.rate);
			return;
		}
		s_state.authored += advance;
		if (s_state.authored > kDuration) { Finish(Result::Unavailable, "authored tail exhausted"); return; }
		bool inactive = true;
		for (unsigned actor = 0; actor < kActors; ++actor) {
			auto* sequence = Sequence(contexts[actor], bank, actor);
			if (!sequence || reinterpret_cast<std::uintptr_t>(sequence) != s_state.sequences[actor]) { Finish(Result::Unavailable, "active sequence replaced"); return; }
			if (sequence->state == NiControllerSequence::kState_Inactive) {
				if (s_state.stage != Stage::Fading) { Finish(Result::Unavailable, "private sequence stopped"); return; }
				continue;
			}
			inactive = false;
			unsigned expected = s_state.stage == Stage::Fading ? NiControllerSequence::kState_EaseOut : NiControllerSequence::kState_Animating;
			if (sequence->state != expected || sequence->partnerSequence || sequence->destFrame != -FLT_MAX
				|| sequence->cycleType != NiControllerSequence::kCycle_Clamp || sequence->beginKeyTime != 0
				|| sequence->endKeyTime != kDuration || sequence->weight != 1 || !Rate(sequence->frequency)
				|| !ClockValue(sequence->offset) || (sequence->lastTime != -FLT_MAX
					&& (!ClockValue(sequence->lastTime) || !ClockValue(sequence->weightedLastTime)))) { Finish(Result::Unavailable, "private sequence contract"); return; }
			if (!ClockValue(sequence->lastScaledTime) || sequence->lastScaledTime < 0 || sequence->lastScaledTime > kDuration) { Finish(Result::Unavailable, "private sample range"); return; }
			//seedphase writes +3c too; only a subsequent native +34 update proves the return was sampled.
			if (ClockValue(sequence->lastTime) && sequence->lastTime != s_state.seededTime[actor]) {
				if (sequence->lastScaledTime >= .9f) s_state.contact[actor] = true;
				if (sequence->lastScaledTime >= kReturn) s_state.returned[actor] = true;
			}
			sequence->frequency = s_state.rate;
			HorseAnimClock::SeedPhase(sequence, s_state.authored, contexts[actor].data->timePassed);
			s_state.seededTime[actor] = sequence->lastTime;
		}
		if (s_state.stage == Stage::Fading) {
			if (s_softCancel) { s_state.ending = Result::Cancelled; s_softCancel = false; }
			s_state.fading += elapsed;
			if (inactive) Finish(s_state.ending, "native fade complete");
			else if (s_state.fading > kEase + kMaxGap) Finish(Result::Unavailable, "native fade timeout");
			return;
		}
		if (s_softCancel || (s_state.returned[0] && s_state.returned[1])) {
			Result ending = s_softCancel ? Result::Cancelled : Result::Completed;
			s_softCancel = false;
			bool fading = BeginFade(ending);
			if (!valid()) { Finish(Result::Cancelled, "fade callback changed pair"); return; }
			if (!fading) Finish(Result::Unavailable, "native fade failed");
		} else if (s_state.authored > kReturn + .4f) Finish(Result::Unavailable, "native return not observed");
	}
}
