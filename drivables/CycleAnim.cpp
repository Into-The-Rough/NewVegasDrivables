#include "nvse/GameAPI.h"
#include "drivables/RideContinuation.h"
#include "nvse/GameForms.h"
#include "nvse/GameData.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/CycleAnim.h"
#include "drivables/RaceDynamite.h"
#include "drivables/Log.h"
#include "src/BuildMode.h"
#include "dynamics/CycleCadence.h"
#include <Windows.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace CycleAnim
{
	using namespace CyclePolicy;

	struct Entry
	{
		UInt8 group;
		bool loop;
		const char* path;
		bool right = false;
	};

	//loop and clamp behaviour lives in the kf itself, sequence names match files
	static const Entry kEntries[] = {
		{kGIdle, true, "SpecialIdle_DrvCy_Rest.kf"},
		{kGRideSlow, true, "SpecialIdle_DrvCy_Seated.kf"},
		{kGSprint, true, "SpecialIdle_DrvCy_Standing.kf"},
		{kGKickL, false, "SpecialIdle_DrvCycle_KickLeft.kf"},
		{kGKickR, false, "SpecialIdle_DrvCycle_KickRight.kf"},
		{kGMount, false, "SpecialIdle_DrvCy_Mount.kf"},
		{kGMount, false, "SpecialIdle_DrvCy_MountRight.kf", true},
		{kGDismount, false, "SpecialIdle_DrvCy_Dismount.kf"},
	};
	constexpr UInt32 kEntryCount = sizeof(kEntries) / sizeof(kEntries[0]);
	constexpr UInt32 kMountSideCount = 2;
	static const char* kPackRoot = "characters\\_male\\idleanims\\drivables\\cyclist_pack\\";

	static const char* kStateNames[] = {
		"none", "idle", "startpush", "ride", "turnL", "turnR",
		"brake", "sprint", "wheelie", "jump", "kickL", "kickR", "coast", "mount", "dismount"};

	static bool s_built = false;
	static bool s_buildOk = false;
	static TESIdleForm* s_forms[kEntryCount];
	static Rider s_player;
	static unsigned s_serial = 0;
	static_assert(kGroupCount <= 16, "rider cursor table");

	bool Active(const Rider& r) { return r.active; }
	bool Active() { return s_player.active; }
	unsigned SeatLoopForm()
	{
		return s_player.active && s_player.currentLoop && s_player.current
			&& s_player.machine.state != kSWheelie && s_player.machine.state != kSJump
			? s_player.current->refID : 0;
	}

	//acrobat clips own hands and feet outright, pinning them to the controls
	//forces near-antiparallel arm aims that spin the limbs
	bool FreeBody(const Rider& r)
	{
		return r.active && (r.yieldIdle || (r.seenActive && (r.machine.state == kSWheelie || r.machine.state == kSJump)));
	}
	bool FreeBody() { return FreeBody(s_player); }
	float StandWeight(const Rider& r) { return r.active ? r.machine.stand : 0; }
	float StandWeight() { return StandWeight(s_player); }
	int KickSide(const Rider& r)
	{
		if (!r.active || !r.seenActive) return 0;
		return r.machine.state == kSKickL ? -1 : r.machine.state == kSKickR ? 1 : 0;
	}
	int KickSide() { return KickSide(s_player); }

	static UInt32 GroupCount(UInt8 group)
	{
		UInt32 n = 0;
		for (UInt32 i = 0; i < kEntryCount; i++)
			if (kEntries[i].group == group && s_forms[i]) n++;
		return n;
	}

	static TESIdleForm* PickForm(const Rider& r, UInt8 group, bool* loop)
	{
		UInt32 count = GroupCount(group);
		if (!count) return nullptr;
		//the variant holds for the whole ride, re-picking on every entry made two
		//very different clips alternate and read as flicker
		UInt32 want = r.cursor[group] % count;
		UInt32 seen = 0;
		for (UInt32 i = 0; i < kEntryCount; i++) {
			if (kEntries[i].group != group || !s_forms[i]) continue;
			if (group == kGMount ? kEntries[i].right == r.transition.fromRight : seen++ == want) {
				if (loop) *loop = kEntries[i].loop;
				return s_forms[i];
			}
		}
		return nullptr;
	}

	static bool IsOurs(TESIdleForm* form)
	{
		if (!form) return false;
		for (UInt32 i = 0; i < kEntryCount; i++)
			if (s_forms[i] == form) return true;
		return false;
	}

	//an idle on the body or queued for it that is not this pack's
	static TESIdleForm* ForeignIdle(AnimData* data)
	{
		if (!data) return nullptr;
		if (data->idleAnim && !IsOurs(data->idleAnim->idleForm)) return data->idleAnim->idleForm;
		if (data->queuedIdleAnim && !IsOurs(data->queuedIdleAnim->idleForm)) return data->queuedIdleAnim->idleForm;
		return nullptr;
	}

	static const char* IdleName(TESIdleForm* form)
	{
		return form && form->anim.nifPath.m_data ? form->anim.nifPath.m_data : "an idle with no path";
	}

	static void BuildForms(TESIdleForm* templateIdle)
	{
		s_built = true;
		UInt32 made = 0, missing = 0;
		char buf[512];
		for (UInt32 i = 0; i < kEntryCount; i++) {
			snprintf(buf, sizeof(buf), "Data\\meshes\\%s%s", kPackRoot, kEntries[i].path);
			if (GetFileAttributesA(buf) == INVALID_FILE_ATTRIBUTES) {
				missing++;
				Log("cycleanim: missing %s", buf);
				continue;
			}
			TESIdleForm* form = (TESIdleForm*)TESForm::CreateFormByType(kFormType_TESIdleForm);
			if (!form) continue;
			form->CopyFrom(templateIdle);
			DataHandler::GetSingleton()->DoAddForm(form);
			snprintf(buf, sizeof(buf), "%s%s", kPackRoot, kEntries[i].path);
			form->anim.SetModelPath(buf);
			//the engine ends a special idle after loopMin..loopMax cycles, the
			//template's counts dropped every clip to vanilla for a beat each loop
			form->data.loopMin = kEntries[i].loop ? 255 : 1;
			form->data.loopMax = form->data.loopMin;
			form->parent = nullptr;
			form->previous = nullptr;
			form->children = nullptr;
			s_forms[i] = form;
			made++;
		}
		s_buildOk = GroupCount(kGIdle) && GroupCount(kGRideSlow) && GroupCount(kGSprint);
		Log("cycleanim: built %u idle forms (%u missing), %s", made, missing,
			s_buildOk ? "pack usable" : "pack unusable, falling back");
	}

	static AnimData* BodyAnimData(Actor* actor)
	{
		if (!actor || !actor->baseProcess) return nullptr;
		AnimData* animData = actor->baseProcess->GetAnimData();
		//a freshly spawned rider reaches here before its skeleton streams in, and
		//PlayIdle on a rootless actor is an engine crash, the machine waits for the 3d
		if (!animData || animData->actor != actor || !animData->nSceneRoot || !animData->controllerMngr || animData->byte0CD) return nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (actor == (Actor*)pc && animData == pc->animData1stPerson) return nullptr;
		return animData;
	}

	bool Crank(const Rider& r, Actor* actor, float& angle)
	{
		if (!r.active) return false;
		//phase zero is the left pedal at top dead centre on the shipped bicycle skeleton
		angle = CycleClock::Phase(r.clock, BodyAnimData(actor), r.current) * CycleCadence::kTurn + CycleCadence::kCrankAtTop;
		return true;
	}
	bool Crank(Actor* actor, float& angle) { return Crank(s_player, actor, angle); }
	float Cadence() { return s_player.active && s_player.clock.pedal ? s_player.clock.rpm : 0; }

	static bool Pending(AnimIdle* idle)
	{
		return idle && !idle->unk08 && !idle->unk10 && !idle->agSequence && IsOurs(idle->idleForm);
	}

	static bool BusyActive(AnimData* data)
	{
		//the native busy check also blocks easing sequences and can skip an occupied queue
		return data->idleAnim && !data->idleAnim->agSequence && ThisCall<bool>(0x498F80, data);
	}

	static bool SameBody(const IdleWait& wait, AnimData* data)
	{
		return wait.body == data && wait.root == data->nSceneRoot && wait.manager == data->controllerMngr;
	}

	static bool WaitingFor(const IdleWait& wait, AnimData* data, AnimIdle* idle, bool queued)
	{
		return idle && wait.record == idle && wait.queued == queued && wait.form == idle->idleForm && SameBody(wait, data);
	}

	static void Observe(Rider& r, AnimData* data, float dt)
	{
		auto& wait = r.wait;
		if constexpr (Drivables::BuildMode::Developer) {
			if (wait.queued && SameBody(wait, data) && (wait.record == data->object12C || wait.record == data->object130)) {
				++r.parked;
				Log("cycleanim: pending pose retired, parked %u retries %u", r.parked, r.retries);
			}
		}
		AnimIdle* idle = data->queuedIdleAnim;
		bool queued = idle != nullptr;
		if (queued ? !Pending(idle) : !BusyActive(data)) {
			wait = {};
			return;
		}
		if (!queued) idle = data->idleAnim;
		if (!WaitingFor(wait, data, idle, queued)) {
			wait = {data, data->nSceneRoot, data->controllerMngr, idle, idle->idleForm, queued};
		} else if (wait.seconds < CycleTransition::kPatience) {
			wait.seconds += dt;
			if constexpr (Drivables::BuildMode::Developer) {
				if (wait.seconds >= CycleTransition::kPatience)
					Log("cycleanim: %s timeout after %.2f s, serial %u", queued ? "queue" : "active", wait.seconds, r.serial);
			}
		}
	}

	static bool Blocked(const Rider& r, AnimData* data)
	{
		if (data->queuedIdleAnim) return true;
		return BusyActive(data) && !(r.wait.seconds >= CycleTransition::kPatience && WaitingFor(r.wait, data, data->idleAnim, false));
	}

	static void RetireQueued(AnimData* data)
	{
		std::chrono::steady_clock::time_point started{};
		if constexpr (Drivables::BuildMode::Developer) started = std::chrono::steady_clock::now();
		ThisCall<int>(0x498670, data, &data->queuedIdleAnim);
		if constexpr (Drivables::BuildMode::Developer) {
			std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - started;
			Log("cycleanim: queued release took %.3f ms", elapsed.count());
		}
	}

	static void CancelPending(Rider& r, Actor* actor, AnimData* data)
	{
		const auto wait = r.wait;
		r.wait = {};
		unsigned serial = r.serial;
		auto continuation = Drivables::RideContinuation::Capture(actor, data);
		//current also checks the actor against the form table
		if (!Drivables::RideContinuation::Current(continuation) || r.serial != serial || !r.active || data->byte0CD
			|| !WaitingFor(wait, data, data->queuedIdleAnim, true) || !Pending(data->queuedIdleAnim)) return;
		RetireQueued(data);
	}

	static bool CancelAction(Rider& r, Actor* actor, AnimData* data)
	{
		if (r.currentLoop || !r.current || !r.wait.queued || r.wait.form != r.current) return false;
		Clear(r.machine);
		r.current = nullptr;
		r.seenActive = false;
		r.serial = ++s_serial;
		CancelPending(r, actor, data);
		return true;
	}

	static bool Playing(AnimData* data, TESIdleForm* form)
	{
		auto* sequence = data->animSequence[AnimData::kSequence_SpecialIdle];
		return form && data->idleAnim && data->idleAnim->idleForm == form
			&& sequence && sequence == data->idleAnim->agSequence
			&& (sequence->state == NiControllerSequence::kState_Animating
				|| sequence->state == NiControllerSequence::kState_EaseIn
				|| sequence->state == NiControllerSequence::kState_TransDest);
	}

	static void Submit(Rider& r, AnimData* data)
	{
		if (Blocked(r, data)) return;
		if (r.currentLoop && Playing(data, r.current)) {
			r.seenActive = true;
			return;
		}
		if (r.requests || r.seenActive) {
			r.clock.phase = CycleClock::Phase(r.clock, data, r.current);
			CycleClock::Request(r.clock, data, r.clock.pedal);
			if constexpr (Drivables::BuildMode::Developer) {
				++r.retries;
				Log("cycleanim: retry %u, parked %u serial %u", r.retries, r.parked, r.serial);
			}
		}
		++r.requests;
		r.retry = 0.25f;
		data->PlayIdle(r.current);
	}

	static void Play(Rider& r, AnimData* animData, UInt8 before, UInt8 state, UInt8 group)
	{
		bool loop = true;
		TESIdleForm* form = PickForm(r, group, &loop);
		if (!form) return;
		if (form == r.current && loop) return;
		r.serial = ++s_serial;
		r.clock.phase = CycleClock::Phase(r.clock, animData, r.current);
		CycleClock::Request(r.clock, animData, group == kGRideSlow || group == kGSprint);
		Log("cycleanim: %s -> %s (%s)", kStateNames[before], kStateNames[state],
			form->anim.nifPath.m_data ? form->anim.nifPath.m_data : "?");
		r.current = form;
		r.currentLoop = loop;
		r.requests = 0;
		r.retry = 0;
		r.seenActive = false;
		r.oneshotCap = loop ? 0 : 2.5f;
		if constexpr (Drivables::BuildMode::Developer) {
			if (loop && r.wait.queued && r.wait.form != form && Playing(animData, form))
				Log("cycleanim: returned to playing loop with another pose pending, serial %u", r.serial);
		}
		Submit(r, animData);
	}

	static void Release(Rider& r, Actor* actor, AnimData* data)
	{
		if (!data) return;
		unsigned serial = r.serial;
		auto continuation = Drivables::RideContinuation::Capture(actor, data);
		auto* root = data->nSceneRoot;
		auto* manager = data->controllerMngr;
		if (data->queuedIdleAnim && IsOurs(data->queuedIdleAnim->idleForm)) {
			RetireQueued(data);
			if (!Drivables::RideContinuation::Current(continuation) || r.serial != serial
				|| data->byte0CD || data->nSceneRoot != root || data->controllerMngr != manager) return;
		}
		//stopidle's wrapper cannot force an easing idle without also clearing a foreign queue
		if (data->idleAnim && IsOurs(data->idleAnim->idleForm))
			ThisCall<void>(0x498910, data, false, true);
	}

	static BSAnimGroupSequence* KickSequence(const Rider& r, AnimData* data)
	{
		if (!data || (r.machine.state != kSKickL && r.machine.state != kSKickR) || !Playing(data, r.current)) return nullptr;
		return data->animSequence[AnimData::kSequence_SpecialIdle];
	}

	bool StartKick(Rider& r, Actor* actor, int side)
	{
		if (actor && Drivables::Dynamite::Busy(actor->refID)) return false;
		if (!r.active || !r.currentLoop || !r.seenActive || (side != -1 && side != 1)
			|| CycleTransition::Active(r.transition)
			|| r.machine.state == kSStartPush || r.machine.state == kSJump
			|| r.machine.state == kSWheelie) return false;
		AnimData* data = BodyAnimData(actor);
		if (!data || !data->idleAnim || data->idleAnim->idleForm != r.current
			|| Blocked(r, data)) return false;
		UInt8 group = side < 0 ? kGKickL : kGKickR;
		if (!GroupCount(group)) return false;
		UInt8 before = r.machine.state;
		Decision d = Request(r.machine, side < 0 ? kSKickL : kSKickR, group);
		Play(r, data, before, d.state, d.group);
		return true;
	}
	bool StartKick(PlayerCharacter* pc, int side) { return StartKick(s_player, (Actor*)pc, side); }
	bool KickContact(const Rider& r, Actor* actor)
	{
		if (!KickSide(r)) return false;
		BSAnimGroupSequence* sequence = KickSequence(r, BodyAnimData(actor));
		return sequence && std::isfinite(sequence->lastScaledTime)
			&& sequence->lastScaledTime >= kKickContactBegin && sequence->lastScaledTime <= kKickContactEnd;
	}
	bool KickContact(PlayerCharacter* pc) { return KickContact(s_player, (Actor*)pc); }

	TESIdleForm* RideForm(TESIdleForm* templateIdle)
	{
		if (!s_built && templateIdle) BuildForms(templateIdle);
		if (!s_buildOk) return nullptr;
		Rider pick;
		bool loop = true;
		TESIdleForm* form = PickForm(pick, kGRideSlow, &loop);
		if (!form) form = PickForm(pick, kGIdle, &loop);
		return form;
	}
	bool TransitionAvailable(TESIdleForm* templateIdle)
	{
		if (!s_built && templateIdle) BuildForms(templateIdle);
		return s_buildOk && GroupCount(kGMount) == kMountSideCount && GroupCount(kGDismount);
	}
	bool TransitionActive() { return s_player.active && CycleTransition::Active(s_player.transition); }
	float TransitionSeconds() { return s_player.active && s_player.transition.kind != CycleTransition::kNone ? CycleTransition::kSeconds : 0; }
	const CycleTransition::State& Transition() { return s_player.transition; }
	bool MountVisible()
	{
		return !s_player.active || s_player.transition.kind != CycleTransition::kMount
			|| s_player.transition.done || s_player.transition.visible;
	}

	bool DismountBraking()
	{
		return TransitionActive() && s_player.transition.kind == CycleTransition::kDismount;
	}

	bool TransitionActive(const Rider& r) { return r.active && CycleTransition::Active(r.transition); }
	const CycleTransition::State& Transition(const Rider& r) { return r.transition; }

	const char* DismountClip()
	{
		for (UInt32 i = 0; i < kEntryCount; i++)
			if (kEntries[i].group == kGDismount && s_forms[i]) return kEntries[i].path;
		return "no dismount clip";
	}

	float DismountBudget(float rate)
	{
		return CycleTransition::kSeconds / (std::isfinite(rate) && rate > 0 ? rate : 1.0f) + CycleTransition::kPatience;
	}

	//the dismount plays at the caller's rate, the engine accumulates each delta at the sequence frequency
	static void PaceDismount(Rider& r, AnimData* data, bool playing)
	{
		if (!(r.rate > 0) || !data || !r.current || r.machine.state != kSDismount) return;
		BSAnimGroupSequence* sequence = data->animSequence[AnimData::kSequence_SpecialIdle];
		if (!sequence || !data->idleAnim || data->idleAnim->idleForm != r.current || sequence != data->idleAnim->agSequence) return;
		sequence->frequency = playing ? r.rate : 1.0f;
	}

	float BeginDismount(Rider& r, Actor* actor, float speedMS, float rate)
	{
		if (!r.active || !r.currentLoop || TransitionActive(r) || !std::isfinite(speedMS)
			|| !GroupCount(kGDismount) || (actor && Drivables::Dynamite::Busy(actor->refID))) {
			if (r.active)
				Log("cycleanim: dismount refused, loop %u transition %u clips %u yielded %u", r.currentLoop ? 1u : 0u,
					TransitionActive(r) ? 1u : 0u, GroupCount(kGDismount), r.yieldIdle ? 1u : 0u);
			return 0;
		}
		AnimData* data = BodyAnimData(actor);
		if (!data || (data->idleAnim && !IsOurs(data->idleAnim->idleForm))
			|| (data->queuedIdleAnim && !IsOurs(data->queuedIdleAnim->idleForm))) {
			Log("cycleanim: dismount refused, the body plays %s", data ? IdleName(ForeignIdle(data)) : "nothing it can animate");
			return 0;
		}
		r.rate = std::isfinite(rate) && rate > 0 ? rate : 0;
		r.transition = {CycleTransition::kDismount};
		if (fabsf(speedMS) > CycleTransition::kStoppedSpeed || !r.seenActive
			|| !data->idleAnim || data->idleAnim->idleForm != r.current) {
			r.transition.stopping = true;
			Log("cycleanim: waiting to dismount at %.2f m/s", speedMS);
			return CycleTransition::kSeconds;
		}
		UInt8 before = r.machine.state;
		Decision decision = Request(r.machine, kSDismount, kGDismount);
		Play(r, data, before, decision.state, decision.group);
		return CycleTransition::kSeconds;
	}
	float BeginDismount(PlayerCharacter* pc, float speedMS) { return BeginDismount(s_player, (Actor*)pc, speedMS); }

	bool Begin(Rider& r, Actor* actor, TESIdleForm* templateIdle)
	{
		(void)actor;
		if (!templateIdle) return false;
		if (!s_built) BuildForms(templateIdle);
		if (!s_buildOk) return false;
		r.active = true;
		r.rate = 0;
		r.serial = ++s_serial;
		r.machine = Machine();
		r.current = nullptr;
		r.currentLoop = false;
		r.seenActive = false;
		r.requests = 0;
		r.retry = 0;
		r.oneshotCap = 0;
		r.yieldIdle = false;
		r.wait = {};
		r.parked = 0;
		r.retries = 0;
		r.clock = {};
		r.transition = {};
		r.clock.phase = -CycleCadence::kCrankAtTop / CycleCadence::kTurn;
		for (UInt32 i = 0; i < kGroupCount; i++) r.cursor[i]++;
		return true;
	}
	bool Begin(PlayerCharacter* pc, TESIdleForm* templateIdle, bool animateMount, bool fromRight)
	{
		if (!Begin(s_player, (Actor*)pc, templateIdle)) return false;
		if (animateMount && GroupCount(kGMount) == kMountSideCount && GroupCount(kGDismount)) {
			s_player.transition = {CycleTransition::kMount};
			s_player.transition.fromRight = fromRight;
		}
		return true;
	}

	void End(Rider& r, Actor* actor)
	{
		if (!r.active) return;
		AnimData* animData = BodyAnimData(actor);
		PaceDismount(r, animData, false);
		r.rate = 0;
		r.active = false;
		r.wait = {};
		r.serial = ++s_serial;
		Clear(r.machine);
		r.current = nullptr;
		r.currentLoop = false;
		r.seenActive = false;
		r.clock = {};
		r.transition = {};
		Release(r, actor, animData);
	}
	void End(PlayerCharacter* pc) { End(s_player, (Actor*)pc); }

	void Update(PlayerCharacter* pc, const Signals& in, float dt)
	{
		Update(s_player, (Actor*)pc, in, dt);
	}

	void Update(Rider& r, Actor* actor, const Signals& in, float dt)
	{
		if (!r.active) return;
		Stand(r.machine, in, dt);
		AnimData* animData = BodyAnimData(actor);
		if (!animData) {
			r.wait = {};
			CycleTransition::Step(r.transition, false, 0, dt);
			return;
		}
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		Observe(r, animData, dt);
		bool foreign = (animData->queuedIdleAnim && !IsOurs(animData->queuedIdleAnim->idleForm))
			|| ((r.seenActive || r.yieldIdle) && animData->idleAnim && !IsOurs(animData->idleAnim->idleForm));
		if (r.wait.queued && r.wait.seconds >= CycleTransition::kPatience) {
			if (r.transition.stopping || r.wait.form == r.current)
				CycleTransition::Step(r.transition, false, 0, dt);
			if (!CancelAction(r, actor, animData)) CancelPending(r, actor, animData);
			return;
		}
		if (foreign) {
			r.transition = {};
			if (r.yieldIdle) return;
			Log("cycleanim: yielding the special-idle channel to %s", IdleName(ForeignIdle(animData)));
			r.clock.phase = CycleClock::Phase(r.clock, animData, r.current);
			CycleClock::Request(r.clock, animData, false);
			r.current = nullptr;
			r.serial = ++s_serial;
			r.seenActive = false;
			r.yieldIdle = true;
			Clear(r.machine);
			return;
		}
		r.yieldIdle = false;
		if (CycleTransition::Active(r.transition) && !r.current) {
			bool mount = r.transition.kind == CycleTransition::kMount;
			UInt8 before = r.machine.state;
			Decision decision = Request(r.machine, mount ? kSMount : kSDismount, mount ? kGMount : kGDismount);
			Play(r, animData, before, decision.state, decision.group);
			return;
		}
		Advance(r.machine, dt);
		bool kick = r.machine.state == kSKickL || r.machine.state == kSKickR;
		if (kick && in.airborne) {
			if (CancelAction(r, actor, animData)) return;
			bool release = KickSequence(r, animData) != nullptr;
			Clear(r.machine);
			r.current = nullptr;
			r.serial = ++s_serial;
			r.seenActive = false;
			if (release) Release(r, actor, animData);
			return;
		}
		auto* sequence = animData->animSequence[AnimData::kSequence_SpecialIdle];
		bool playing = Playing(animData, r.current);
		PaceDismount(r, animData, !r.transition.done);
		if (playing) {
			if (sequence->state == NiControllerSequence::kState_Animating) r.transition.visible = true;
			r.seenActive = true;
			r.retry = 0;
			if (kick && std::isfinite(sequence->lastScaledTime) && sequence->lastScaledTime >= 0)
				r.machine.stateTime = sequence->lastScaledTime;
		}
		CycleClock::Update(r.clock, animData, r.currentLoop ? r.current : nullptr, in.cadenceRPM, in.sprint, dt,
			r.machine.state == kSCoast);
		if (r.transition.stopping && !r.transition.done) {
			if (playing && !in.airborne && std::isfinite(in.speedMS)
				&& fabsf(in.speedMS) <= CycleTransition::kStoppedSpeed) {
				r.transition = {CycleTransition::kDismount};
				UInt8 before = r.machine.state;
				Decision decision = Request(r.machine, kSDismount, kGDismount);
				Play(r, animData, before, decision.state, decision.group);
			} else if (CycleTransition::Step(r.transition, false, 0, dt))
				Log("cycleanim: dismount stop timed out at %.2f m/s", in.speedMS);
			return;
		}
		bool finished = CycleTransition::Step(r.transition, playing, playing ? sequence->lastScaledTime : 0, dt);
		if (r.transition.done && (r.machine.state == kSMount || r.machine.state == kSDismount)
			&& CancelAction(r, actor, animData)) return;
		if (finished && r.transition.kind == CycleTransition::kMount) {
			UInt8 before = r.machine.state;
			Decision decision = Request(r.machine, kSIdle, kGIdle);
			Play(r, animData, before, decision.state, decision.group);
			return;
		}
		if (r.transition.kind == CycleTransition::kDismount && r.transition.done) return;
		bool transition = CycleTransition::Active(r.transition);
		if (!transition && r.current && !r.currentLoop && !playing
			&& (r.seenActive || (r.requests >= 4 && !animData->queuedIdleAnim && r.retry <= 0) || r.machine.stateTime > r.oneshotCap)) {
			if (CancelAction(r, actor, animData)) return;
			Clear(r.machine);
			r.current = nullptr;
		}
		Available have;
		for (UInt32 g = 0; g < kGroupCount; g++) have.group[g] = GroupCount((UInt8)g) != 0;
		UInt8 before = r.machine.state;
		Decision decision = transition ? Decision{} : Step(r.machine, in, dt, have, r.seenActive);
		if (decision.request) {
			if (kick && CancelAction(r, actor, animData)) return;
			Play(r, animData, before, decision.state, decision.group);
			return;
		}
		if (!r.current || playing || animData->queuedIdleAnim) return;
		r.retry -= dt;
		if (!r.seenActive && r.requests >= 4) return;
		if (r.retry <= 0) Submit(r, animData);
	}
}
