#ifndef HORSE_RECIPROCAL_CARE_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "HorseReactionAnimation.h"
#include "SceneApi.h"
#include "Log.h"
#endif
#include "HorseReciprocalCare.h"
#include <cfloat>
#include <cmath>
#include <cstring>
#include <optional>

namespace Drivables::HorseReciprocalCare
{
	namespace Reaction = HorseReactionAnimation;
	constexpr unsigned kPlayer = 0x14, kTemplate = 0x3BCB;
	constexpr float kDuration = 3.6f, kEntry = .25f, kContact = 1.2f, kClear = .85f, kExit = 2.7f;
	constexpr float kWithdraw = .4f, kSkew = .08f, kClockGap = .25f;
	static const char* const kPaths[] = {
		"Characters\\_Male\\IdleAnims\\Drivables\\SpecialIdle_DrvHorse_ReciprocalPet_L.kf",
		"Characters\\_Male\\IdleAnims\\Drivables\\SpecialIdle_DrvHorse_ReciprocalPet_R.kf"
	};
	static const char* const kWithdrawPaths[] = {
		"Meshes\\drivables\\hap_horse\\affinity\\CareWithdraw_L.kf",
		"Meshes\\drivables\\hap_horse\\affinity\\CareWithdraw_R.kf"
	};
	static const char* const kWithdrawNames[] = { "DrvHorseCareWithdraw_L", "DrvHorseCareWithdraw_R" };
	static const char* const kBones[] = {
		"Bip01 NonAccum", "Bip01 Pelvis", "Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot", "Bip01 L Toe0",
		"Bip01 R Thigh", "Bip01 R Calf", "Bip01 R Foot", "Bip01 R Toe0", "Bip01 Spine", "Bip01 Spine1",
		"Bip01 Spine2", "Bip01 Neck", "Bip01 Neck1", "Bip01 Head", "HeadAnims", "Bip01 L Clavicle",
		"Bip01 L UpperArm", "Bip01 LUpArmTwistBone", "Bip01 L Forearm", "Bip01 L ForeTwist", "Bip01 L Hand",
		"Bip01 L Thumb1", "Bip01 L Thumb11", "Bip01 L Thumb12", "Bip01 L Finger1", "Bip01 L Finger11",
		"Bip01 L Finger12", "Bip01 L Finger2", "Bip01 L Finger21", "Bip01 L Finger22", "Bip01 L Finger3",
		"Bip01 L Finger31", "Bip01 L Finger32", "Bip01 L Finger4", "Bip01 L Finger41", "Bip01 L Finger42",
		"Bip01 R Clavicle", "Bip01 R UpperArm", "Bip01 RUpArmTwistBone", "Bip01 R Forearm", "Bip01 R ForeTwist",
		"Bip01 R Hand", "Bip01 R Thumb1", "Bip01 R Thumb11", "Bip01 R Thumb12", "Bip01 R Finger1",
		"Bip01 R Finger11", "Bip01 R Finger12", "Bip01 R Finger2", "Bip01 R Finger21", "Bip01 R Finger22",
		"Bip01 R Finger3", "Bip01 R Finger31", "Bip01 R Finger32", "Bip01 R Finger4", "Bip01 R Finger41",
		"Bip01 R Finger42", "Bip01 R ForeTwistDriver", "Bip01 LPauldron", "Bip01 RPauldron"
	};
	struct Context {
		unsigned id = 0;
		Actor* actor = nullptr;
		BaseProcess* process = nullptr;
		AnimData* data = nullptr;
		NiNode* root = nullptr;
		NiControllerManager* manager = nullptr;
	};
	struct Source { KFModel* model = nullptr; NiFixedString name; bool tried = false; };
	enum class Release { None, Late, Captured, Lowered, Fading };
	struct State {
		unsigned horse = 0, side = 0, form = 0;
		const TESIdleForm* formIdentity = nullptr;
		Context player, animal;
		Reaction::Clip clip = Reaction::Count;
		Status status = Status::Cancelled;
		Release release = Release::None;
		NiControllerSequence* main = nullptr;
		NiControllerSequence* withdrawal = nullptr;
		float phase = 0, rate = 1, playerClock = 0, horseClock = 0, wait = 0, releaseClock = 0;
		bool clocks = false, contact = false, paired = false, cleanup = false, clear = false;
	};
	static Source s_sources[2];
	static unsigned s_forms[2];
	static const TESIdleForm* s_formIdentities[2];
	static State s_state;
	static std::optional<TempNiRefObject> s_root, s_manager, s_main;
	static unsigned s_epoch = 0;
	static bool s_busy = false, s_hard = false, s_soft = false;

	static bool Clock(float value) { return std::isfinite(value) && value != FLT_MAX && value != -FLT_MAX; }
	static bool Rate(float value) { return std::isfinite(value) && value >= .25f && value <= 4; }
	static Context Capture(unsigned id, bool alive = false)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor()) return {};
		auto* actor = (Actor*)form;
		if (alive && (actor->IsDeleted() || actor->GetDisabled() || actor->GetDead())) return {};
		auto* process = actor->baseProcess;
		auto* data = process ? process->GetAnimData() : nullptr;
		if (!data || data->byte0CD || data->actor != actor || !data->nSceneRoot || !data->controllerMngr) return {};
		return { id, actor, process, data, data->nSceneRoot, data->controllerMngr };
	}
	static bool Current(const Context& context, bool alive = false)
	{
		auto now = Capture(context.id, alive);
		return now.id && now.actor == context.actor && now.process == context.process && now.data == context.data
			&& now.root == context.root && now.manager == context.manager;
	}
	static bool Valid(unsigned epoch)
	{
		return epoch == s_epoch && !s_hard && Current(s_state.player, true) && Current(s_state.animal, true);
	}
	static bool Owns(const AnimIdle* idle)
	{
		return idle && idle->idleForm && idle->idleForm == s_state.formIdentity && idle->idleForm->refID == s_state.form;
	}
	static bool Foreign()
	{
		if (!Current(s_state.player)) return true;
		auto* data = s_state.player.data;
		return (data->idleAnim && !Owns(data->idleAnim)) || (data->queuedIdleAnim && !Owns(data->queuedIdleAnim));
	}
	static NiControllerSequence* Withdrawal()
	{
		if (!s_state.horse || !Current(s_state.player) || !s_sources[s_state.side].model) return nullptr;
		auto* seq = s_state.player.manager->GetSequenceByName(s_sources[s_state.side].name);
		return seq && seq == s_state.withdrawal && seq->manager == s_state.player.manager ? seq : nullptr;
	}
	static bool StopOwned()
	{
		const auto context = s_state.player;
		if (!s_state.form || !Current(context)) return true;
		TempNiRefObject root(context.root), manager(context.manager);
		if (Owns(context.data->queuedIdleAnim)) {
			//0x498670: animdata this, animidle slot argument, ret 4
			ThisCall<void>(0x498670, context.data, &context.data->queuedIdleAnim);
			if (!Current(context)) return true;
		}
		if (Owns(context.data->idleAnim)) {
			auto* seq = context.data->idleAnim->agSequence;
			if (seq && (seq->state == NiControllerSequence::kState_EaseIn || seq->state == NiControllerSequence::kState_TransDest)) return false;
			if (!seq && !context.data->idleAnim->unk08 && !context.data->idleAnim->unk10) {
				ThisCall<void>(0x498670, context.data, &context.data->idleAnim);
			} else if (context.data->queuedIdleAnim) {
				//false preserves and promotes a foreign queue; the sdk's no-arg helper clears it
				ThisCall<void>(0x498910, context.data, false, false);
			} else context.data->StopIdle();
			if (!Current(context)) return true;
		}
		return !Owns(context.data->idleAnim) && !Owns(context.data->queuedIdleAnim);
	}
	static void Cleanup()
	{
		s_hard = false;
		if (!s_state.horse) return;
		const unsigned epoch = s_epoch;
		s_state.cleanup = true;
		if (s_state.paired) {
			s_state.paired = false;
			Reaction::StopClip(s_state.horse, s_state.clip, 0);
		}
		if (auto* seq = Withdrawal()) {
			TempNiRefObject lease(seq);
			if (seq->state != NiControllerSequence::kState_Inactive) seq->Deactivate(0, false);
		}
		if (!StopOwned()) return;
		if (s_state.status == Status::Completed && (!Valid(epoch) || Foreign())) s_state.status = Status::Failed;
		s_state.cleanup = false;
		s_state.main = nullptr; s_state.withdrawal = nullptr;
		s_main.reset(); s_manager.reset(); s_root.reset();
		if (s_state.clear) s_state = {};
	}
	struct Operation {
		Operation() { s_busy = true; }
		~Operation() { if (s_hard || s_state.cleanup) Cleanup(); s_busy = false; }
	};
	static void Finish(Status status, const char* reason)
	{
		s_state.status = status; s_state.cleanup = true; s_soft = false;
		Log("horse reciprocal care: %08X side %c result %u phase %.3f; %s", s_state.horse, s_state.side ? 'R' : 'L', unsigned(status), s_state.phase, reason);
	}
	static bool Tracks(const NiControllerSequence* seq, unsigned priority, bool bound)
	{
		constexpr unsigned count = sizeof(kBones) / sizeof(*kBones);
		if (!seq || seq->numControlledBlocks != count || !seq->controlledBlocks || !seq->idTags) return false;
		bool seen[count] = {};
		for (unsigned i = 0; i < count; ++i) {
			const auto& tag = seq->idTags[i];
			const auto& block = seq->controlledBlocks[i];
			const char* name = tag.m_kAVObjectName.Get();
			const char* type = tag.m_kCtlrType.Get();
			unsigned bone = 0;
			while (bone < count && (!name || std::strcmp(name, kBones[bone]))) ++bone;
			if (bone == count || seen[bone] || !type || std::strcmp(type, "NiTransformController")
				|| block.priority != priority || !block.interpolator || (bound && (!block.controller || !block.blendInterpolator))) return false;
			seen[bone] = true;
		}
		return true;
	}
	static bool Load(unsigned side)
	{
		auto& source = s_sources[side];
		if (source.tried) return source.model != nullptr;
		source.tried = true;
		source.name = NiFixedString::Intern(kWithdrawNames[side]);
		auto* loader = ModelLoader::GetSingleton();
		auto* model = loader ? loader->LoadKFModel(kWithdrawPaths[side]) : nullptr;
		auto* seq = model ? model->controllerSequence : nullptr;
		bool valid = seq && !seq->manager && !seq->partnerSequence && !seq->unk6C && !seq->word70
			&& seq->state == NiControllerSequence::kState_Inactive && seq->cycleType == NiControllerSequence::kCycle_Clamp
			&& seq->beginKeyTime == 0 && std::fabs(seq->endKeyTime-kWithdraw) < .0001f && seq->frequency == 1
			&& (!seq->textKeyData || !seq->textKeyData->m_uiNumKeys) && Tracks(seq, 98, false);
		if (valid) source.model = model;
		else Log("horse reciprocal care: rejected withdrawal %s", kWithdrawPaths[side]);
		return valid;
	}
	static bool MatchesForm(TESForm* form, unsigned side)
	{
		if (!form || form->typeID != kFormType_TESIdleForm) return false;
		const char* path = ((TESIdleForm*)form)->anim.GetModelPath();
		return path && !std::strcmp(path, kPaths[side]);
	}
	static TESIdleForm* Form(unsigned side, unsigned epoch)
	{
		if (auto* form = LookupForm(s_forms[side]))
			if (form == s_formIdentities[side] && MatchesForm(form, side)) return (TESIdleForm*)form;
		auto* source = LookupForm(kTemplate);
		if (!source || source->typeID != kFormType_TESIdleForm) return nullptr;
		auto* form = (TESIdleForm*)TESForm::CreateFormByType(kFormType_TESIdleForm);
		if (!form || !Valid(epoch)) return nullptr;
		unsigned id = form->refID;
		source = LookupForm(kTemplate);
		if (!source || source->typeID != kFormType_TESIdleForm) return nullptr;
		form->CopyFrom(source);
		if (!Valid(epoch) || LookupForm(id) != form) return nullptr;
		form->anim.SetModelPath(kPaths[side]);
		if (!Valid(epoch) || LookupForm(id) != form) return nullptr;
		form->data.groupFlags = TESIdleForm::eIFgf_groupIdle;
		form->data.loopMin = form->data.loopMax = 1;
		form->data.flags = 0;
		form->parent = form->previous = nullptr; form->children = nullptr;
		//0x483370 assigns and registers the factory id; doaddform has no idle-form case
		auto* registered = LookupForm(id);
		if (registered != form || !MatchesForm(registered, side)) return nullptr;
		s_forms[side] = id;
		s_formIdentities[side] = form;
		return (TESIdleForm*)registered;
	}
	bool Begin(unsigned horse, bool left, bool enjoyed)
	{
		if (s_busy || s_state.horse || s_hard || !horse || horse == kPlayer) return false;
		Operation operation;
		const unsigned epoch = ++s_epoch;
		auto player = Capture(kPlayer, true), animal = Capture(horse, true);
		if (!player.id || !animal.id || player.data->idleAnim || player.data->queuedIdleAnim) return false;
		s_state = {};
		s_state.horse = horse; s_state.side = left ? 0 : 1;
		s_state.player = player; s_state.animal = animal; s_state.status = Status::Waiting;
		s_state.clip = enjoyed ? (left ? Reaction::CareEnjoyLeft : Reaction::CareEnjoyRight)
			: (left ? Reaction::CareAcceptLeft : Reaction::CareAcceptRight);
		s_root.emplace(player.root); s_manager.emplace(player.manager);
		auto* form = Form(s_state.side, epoch);
		if (!form || !Valid(epoch)) { Finish(Status::Failed, "idle form unavailable"); return false; }
		s_state.form = form->refID; s_state.formIdentity = form;
		if (!Load(s_state.side) || !Valid(epoch)) { Finish(Status::Failed, "withdrawal unavailable"); return false; }
		auto* seq = player.manager->GetSequenceByName(s_sources[s_state.side].name);
		if (!seq) {
			auto* clone = static_cast<NiControllerSequence*>(s_sources[s_state.side].model->controllerSequence->Clone());
			TempNiRefObject lease(clone);
			if (!clone || !Valid(epoch) || !player.manager->AddSequence(clone, s_sources[s_state.side].name, true)
				|| !Valid(epoch) || player.manager->GetSequenceByName(s_sources[s_state.side].name) != clone) {
				Finish(Status::Failed, "withdrawal bind failed"); return false;
			}
			seq = clone;
		}
		if (seq->manager != player.manager || seq->state != NiControllerSequence::kState_Inactive || !Tracks(seq, 98, true) || Foreign()) {
			Finish(Status::Failed, "withdrawal or idle already owned"); return false;
		}
		s_state.withdrawal = seq;
		auto* currentForm = LookupForm(s_state.form);
		if (currentForm != form || !MatchesForm(currentForm, s_state.side)
			|| player.data->idleAnim || player.data->queuedIdleAnim) {
			Finish(Status::Failed, "idle form or owner replaced"); return false;
		}
		player.data->PlayIdle((TESIdleForm*)currentForm);
		if (!Valid(epoch) || Foreign()) { Finish(Status::Failed, "idle start changed scene or owner"); return false; }
		Log("horse reciprocal care: %08X awaiting player side %c enjoyed %u", horse, left ? 'L' : 'R', unsigned(enjoyed));
		return true;
	}
	static bool ObserveClocks()
	{
		float player = s_state.player.data->timePassed, horse = s_state.animal.data->timePassed;
		if (!Clock(player) || !Clock(horse)) return false;
		if (s_state.clocks) {
			float p = player-s_state.playerClock, h = horse-s_state.horseClock;
			if (p < 0 || h < 0 || p > kClockGap || h > kClockGap || std::fabs(p-h) > kSkew) return false;
		}
		return true;
	}
	static void SaveClocks()
	{
		s_state.playerClock = s_state.player.data->timePassed;
		s_state.horseClock = s_state.animal.data->timePassed;
		s_state.clocks = true;
	}
	static float ReverseFrame(float phase)
	{
		float low = 0, high = 1, target = 1-phase/kClear;
		for (unsigned i = 0; i < 24; ++i) {
			float x = (low+high)*.5f, smooth = x*x*x*(x*(x*6-15)+10);
			if (smooth < target) low = x; else high = x;
		}
		return (low+high)*.5f*kWithdraw;
	}
	static bool BeginWithdrawal(unsigned epoch)
	{
		s_soft = false;
		s_state.status = Status::Withdrawing;
		s_state.releaseClock = s_state.player.data->timePassed;
		if (s_state.phase >= kExit) { s_state.release = Release::Late; return true; }
		auto* seq = Withdrawal();
		if (!seq || seq->state != NiControllerSequence::kState_Inactive) return false;
		float frame = s_state.phase <= kClear ? ReverseFrame(s_state.phase) : 0;
		float blend = s_state.phase <= kClear ? .04f : kWithdraw;
		TempNiRefObject lease(seq);
		seq->frequency = 1;
		s_state.release = Release::Captured;
		//0xa2f800 captures native controller poses; transdest holds frame until the blend ends
		if (!s_state.player.manager->BlendFromPose(seq, frame, blend, 98, nullptr) || !Valid(epoch) || Foreign()) return false;
		Reaction::StopClip(s_state.horse, s_state.clip, .8f);
		return Valid(epoch) && !Foreign();
	}
	static void UpdateWithdrawal(unsigned epoch)
	{
		auto* seq = Withdrawal();
		if (!seq || !Clock(seq->lastScaledTime) || seq->frequency != 1
			|| s_state.player.data->timePassed-s_state.releaseClock > 2) { Finish(Status::Failed, "withdrawal lost"); return; }
		if (s_state.release == Release::Fading) {
			if (seq->state == NiControllerSequence::kState_Inactive) Finish(Status::Cancelled, "withdrawal finished");
			return;
		}
		if (seq->state == NiControllerSequence::kState_TransDest) return;
		if (seq->state != NiControllerSequence::kState_Animating) { Finish(Status::Failed, "withdrawal replaced"); return; }
		TempNiRefObject lease(seq);
		if (!StopOwned() || !Valid(epoch) || Foreign() || Withdrawal() != seq) return;
		s_state.release = Release::Lowered;
		if (seq->lastScaledTime >= kWithdraw-.0001f) {
			s_state.release = Release::Fading;
			seq->Deactivate(.1f, false);
			if (!Valid(epoch) || Foreign()) Finish(Status::Failed, "withdrawal fade changed owner");
		}
	}
	static Sample Tick(float dt)
	{
		const unsigned epoch = s_epoch;
		bool contact = false;
		if (s_hard || s_state.cleanup) { Cleanup(); return { s_state.status, s_state.phase, false }; }
		if (s_state.status == Status::Completed || s_state.status == Status::Cancelled || s_state.status == Status::Failed)
			return { s_state.status, s_state.phase, false };
		if (!Valid(epoch) || Foreign() || !std::isfinite(dt) || dt < 0 || !ObserveClocks()) {
			Finish(Status::Failed, "scene, owner or clock changed"); return { s_state.status, s_state.phase, false };
		}
		if (s_state.release != Release::None && s_state.release != Release::Late) {
			UpdateWithdrawal(epoch);
			if (Valid(epoch)) SaveClocks();
			return { s_state.status, s_state.phase, false };
		}
		auto* idle = s_state.player.data->idleAnim;
		auto* seq = Owns(idle) ? idle->agSequence : nullptr;
		if (!s_state.main) {
			s_state.wait += dt;
			if (s_soft) Finish(Status::Cancelled, "cancelled before playback");
			else if (!seq) { if (s_state.wait > 1.5f) Finish(Status::Failed, "player start timeout"); }
			else if (seq->manager != s_state.player.manager || !Clock(seq->lastScaledTime) || seq->lastScaledTime < 0
				|| seq->lastScaledTime > kEntry || !Rate(seq->frequency) || seq->beginKeyTime != 0
				|| !Clock(seq->endKeyTime) || std::fabs(seq->endKeyTime-kDuration) > .0001f
				|| seq->cycleType != NiControllerSequence::kCycle_Clamp || !Tracks(seq, 90, true)
				|| (seq->state != NiControllerSequence::kState_Animating && seq->state != NiControllerSequence::kState_EaseIn
					&& seq->state != NiControllerSequence::kState_TransDest)) Finish(Status::Failed, "player start outside entry");
			else {
				s_state.main = seq; s_main.emplace(seq); s_state.phase = seq->lastScaledTime; s_state.rate = seq->frequency;
				s_state.paired = Reaction::StartPaired(s_state.horse, s_state.clip, s_state.phase, s_state.rate);
				if (!s_state.paired || !Valid(epoch) || Foreign()) Finish(Status::Failed, "horse start rejected");
				else s_state.status = Status::Playing;
			}
		}
		else {
			auto* main = s_state.main;
			float phase = main->lastScaledTime, delta = s_state.player.data->timePassed-s_state.playerClock;
			float low = delta*(s_state.rate < main->frequency ? s_state.rate : main->frequency);
			float high = delta*(s_state.rate > main->frequency ? s_state.rate : main->frequency);
			float advance = phase-s_state.phase;
			bool endpoint = Clock(phase) && phase >= kDuration-.0001f && phase <= kDuration+.0001f;
			bool active = main->state == NiControllerSequence::kState_Animating || main->state == NiControllerSequence::kState_EaseIn
				|| main->state == NiControllerSequence::kState_TransDest || main->state == NiControllerSequence::kState_EaseOut;
			if ((seq && seq != main) || (!seq && !endpoint) || main->manager != s_state.player.manager || !Clock(phase)
				|| !Rate(main->frequency) || advance < -.001f || advance > high+kSkew
				|| (!endpoint && advance < low-kSkew) || (!active && !endpoint)) Finish(Status::Failed, "player phase or sequence replaced");
			else {
				s_state.phase = phase; s_state.rate = main->frequency;
				if (!Reaction::FollowPaired(s_state.horse, s_state.clip, phase, main->frequency)
					|| !Valid(epoch) || Foreign()) Finish(Status::Failed, "horse phase diverged");
				else if (endpoint) Finish(s_state.release == Release::Late || s_soft ? Status::Cancelled
					: s_state.contact ? Status::Completed : Status::Failed, "native player endpoint");
				else if (main->state == NiControllerSequence::kState_EaseOut && phase < 3.35f) Finish(Status::Failed, "player faded before authored exit");
				else if (s_soft) { if (!BeginWithdrawal(epoch)) Finish(Status::Failed, "withdrawal start failed"); }
				else if (s_state.status == Status::Playing && !s_state.contact && phase >= kContact) {
					s_state.contact = contact = true;
					Log("horse reciprocal care: %08X contact %.3f", s_state.horse, phase);
				}
			}
		}
		if (Valid(epoch)) SaveClocks();
		return { s_state.status, s_state.phase, contact && Valid(epoch) };
	}
	Sample Update(float dt)
	{
		if (s_busy) return { s_state.status, s_state.phase, false };
		const unsigned epoch = s_epoch;
		Sample sample{ s_state.status, s_state.phase, false };
		{
			Operation operation;
			if (s_state.horse) sample = Tick(dt);
		}
		return { s_state.status, s_state.phase, sample.contact && epoch == s_epoch && s_state.status == Status::Playing };
	}
	void Withdraw()
	{
		if (s_state.status == Status::Waiting || s_state.status == Status::Playing) s_soft = true;
	}
	void Stop()
	{
		++s_epoch; s_hard = true; s_soft = false;
		s_state.clear = true; s_state.status = Status::Cancelled;
		if (!s_busy) { Operation operation; }
	}
	bool Busy() { return s_busy || s_hard || s_state.horse != 0; }
}
