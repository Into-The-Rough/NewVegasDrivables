#include "audio/ContextActionAudio.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "HorseReactions.h"
#include "HorseReactionPolicy.h"
#include "HorseReactionAnimation.h"
#include "HorseMovingCare.h"
#include "HorseVoice.h"
#include "HorseMount.h"
#include "HorseLife.h"
#include "HorseOwnership.h"
#include "HorseAppearance.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "MountNoun.h"
#include "Log.h"
#include <cmath>
#include <cstdio>

namespace Drivables { void PlayerMessage(const char* message); }

namespace Drivables::HorseReactions
{
	enum Cue { None, Care, Greeting, Alarm, Recovery, Reassurance };
	struct State {
		HorseAffinity::Token affinityToken = 0;
		unsigned id = 0, rider = 0, gait = 0;
		HorseReactionPolicy::State policy;
		Cue pending = None, active = None;
		float deadline = 0, elapsed = 0, calmElapsed = 0;
		float quiet = 8;
		HorseReactionAnimation::Clip mountedAlarm = HorseReactionAnimation::SpookFront;
		bool sounded = false, reassuring = false, wrist = false, wristDone = false, still = false;
		bool pendingCalms = false, careCalms = false;
		bool visible = false, responseDone = false, gestureRequested = false, contactFoley = false;
		HorseMovingCare::Result gestureResult = HorseMovingCare::Result::None;
	};
	static State s_states[64];
	static bool s_busy = false;
	static unsigned s_epoch = 0;
	constexpr float kResponseWait = 1.5f, kResponseComplete = 2.2f, kResponseTimeout = 5;
	static State* Get(unsigned id)
	{
		if (!id) return nullptr;
		State* empty = nullptr;
		for (auto& state : s_states) {
			if (state.id == id) return &state;
			if (!state.id && !empty) empty = &state;
		}
		if (empty) empty->id = id;
		return empty;
	}
	static Actor* Resolve(unsigned id)
	{
		auto* form = LookupForm(id);
		auto* horse = form && form->IsActor() ? (Actor*)form : nullptr;
		return horse && !horse->IsDeleted() && !horse->GetDisabled() && !horse->GetDead()
				&& horse->baseForm && HorseAppearance::IsBase(horse->baseForm->refID)
			? horse
			: nullptr;
	}
	static const char* Named(unsigned id, const char* text)
	{
		static char s_text[96];
		return MountNoun::Expand(text, MountNounOf(Resolve(id)), s_text);
	}
	static void Queue(State& state, Cue cue, bool calms = false)
	{
		if (state.pending == Alarm && cue != Alarm) return;
		if (state.reassuring && cue != Alarm && cue != Reassurance) return;
		state.pending = cue; state.deadline = kResponseWait; state.pendingCalms = calms;
	}
	bool Busy(unsigned id)
	{
		for (const auto& state : s_states) if (state.id == id) return state.pending != None || state.active != None;
		return false;
	}
	bool SocialReady(unsigned id)
	{
		for (const auto& state : s_states) if (state.id == id)
			return state.quiet >= 8 && state.policy.arousal < .2f;
		return true;
	}
	void Touch(unsigned id) { if (auto* state = Get(id)) Queue(*state, Care, true); }
	void Greet(unsigned id) { if (auto* state = Get(id)) Queue(*state, Greeting); }
	void Frighten(unsigned id, float strength, int threatSide)
	{
		auto* state = Get(id);
		if (!state) return;
		if (std::isfinite(strength) && strength > 0) state->quiet = 0;
		auto traits = HorseOwnership::Experience(id);
		if (HorseReactionPolicy::Stimulus(state->policy, strength, traits.nerve, HorseExperiencePolicy::Bond(traits))) {
			using namespace HorseReactionAnimation;
			state->mountedAlarm = threatSide < 0 ? SpookLeft : threatSide > 0 ? SpookRight
																			  : SpookFront;
			Queue(*state, Alarm);
		}
	}
	bool VoicePreferred(unsigned id, const HorseMount::ReactionRide& ride, bool danger)
	{
		if (danger || ride.careBlock == HorseMount::CareBlock::Weapon || ride.careBlock == HorseMount::CareBlock::FirstPerson
			|| (ride.gait >= HorseLife::Gallop && ride.gait <= HorseLife::SprintRight)) return true;
		for (const auto& state : s_states)
			if (state.id == id) return state.pending == Alarm || state.active == Alarm;
		return false;
	}

	bool VoiceCalm(unsigned id, unsigned rider, bool bolting)
	{
		if (s_busy || !id || !rider) return false;
		s_busy = true;
		struct Guard {
			~Guard() { s_busy = false; }
		} guard;
		auto ride = HorseMount::ReactionState(id);
		if ((!ride.safe && !bolting) || ride.rider != rider) return false;
		auto* state = Get(id);
		if (!state || !HorseReactionPolicy::Calm(state->policy)) return false;
		unsigned epoch = s_epoch;
		HorseVoice::Foley(rider, "Data\\Sound\\fx\\drivables\\rider\\soothe.wav", .85f);
		if (epoch != s_epoch) return false;
		Log("horse calm: %08X rider %08X vocal arousal %.2f", id, rider, state->policy.arousal);
		return HorseMount::ReactionState(id).rider == rider;
	}

	bool MovingPat(unsigned id, unsigned rider)
	{
		if (s_busy) return false;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		auto* state = Get(id);
		auto ride = HorseMount::ReactionState(id);
		const char* blocked = nullptr;
		if (!state || !rider || ride.rider != rider) blocked = "You cannot reassure this {mount} right now.";
		else if (state->reassuring) blocked = "You are already reassuring your {mount}.";
		else if (ride.careBlock == HorseMount::CareBlock::Weapon) blocked = "Holster your weapon to reassure your {mount}.";
		else if (ride.careBlock == HorseMount::CareBlock::FirstPerson) blocked = "Use third person to reassure your {mount} while riding.";
		else if (ride.careBlock != HorseMount::CareBlock::None) blocked = "Wait until you and the {mount} are safe to reassure it.";
		else if (state->policy.calmCooldown > 0) blocked = "Give your {mount} a moment before reassuring it again.";
		else if (state->pending != None || state->active != None) blocked = "Your {mount} is responding. Give it a moment.";
		else if (HorseMovingCare::OwnsPose(id, rider)) blocked = "Finish the pat before reassuring your {mount} again.";
		if (blocked) {
			blocked = Named(id, blocked);
			Log("horse calm: %08X refused: %s", id, blocked);
			PlayerMessage(blocked);
			return false;
		}
		state->rider = rider; state->reassuring = true; state->wrist = state->wristDone = false; state->calmElapsed = 0;
		state->responseDone = false; state->gestureResult = HorseMovingCare::Result::None;
		HorseMovingCare::TakeResult(id, rider);
		state->gestureRequested = HorseMovingCare::Supported(ride.gait);
		state->visible = state->gestureRequested && HorseMovingCare::Request(id, rider);
		if (state->gestureRequested && !state->visible) state->gestureResult = HorseMovingCare::Result::Unavailable;
		state->contactFoley = false;
		state->affinityToken = HorseAffinity::BeginCare(id, HorseAffinity::Care::Pat);
		if (state->visible) state->wristDone = true;
		Queue(*state, Reassurance);
		Log("horse calm: %08X requested rider %08X gait %u; visible pat %u", id, rider, ride.gait, state->visible ? 1u : 0u);
		unsigned epoch = s_epoch;
		PlayerMessage(Named(id, "Reassuring your {mount}..."));
		return epoch == s_epoch;
	}
	bool Reassuring(unsigned id)
	{
		for (const auto& state : s_states) if (state.id == id) return state.reassuring;
		return false;
	}
	static void FinishReassurance(State& state, bool complete, const char* reason, bool immediate = true)
	{
		char said[96];
		snprintf(said, sizeof(said), "%s", reason);
		reason = said;
		unsigned id = state.id, rider = state.rider, epoch = s_epoch;
		bool wrist = state.wrist, head = !complete && state.active == Reassurance;
		auto gestureResult = state.gestureResult;
		auto affinityToken = state.affinityToken;
		bool rewardComplete = complete && (!state.gestureRequested || gestureResult == HorseMovingCare::Result::Completed);
		state.affinityToken = 0;
		state.reassuring = state.wrist = state.visible = false;
		if (state.pending == Reassurance) state.pending = None;
		if (head) state.active = None;
		Log("horse calm: %08X %s at %.2fs", id, reason, state.calmElapsed);
		if (!complete) HorseMovingCare::Cancel(id, immediate);
		if (epoch != s_epoch) return;
		if (wrist) HorseReactionAnimation::Stop(rider, HorseReactionAnimation::Gesture, complete ? .65f : .2f);
		if (epoch != s_epoch) return;
		if (head) HorseReactionAnimation::Stop(id, HorseReactionAnimation::Head, .2f);
		if (epoch != s_epoch) return;
		if (complete) {
			HorseReactionPolicy::Calm(state.policy);
		}
		HorseAffinity::CompleteCare(id, affinityToken, rewardComplete);
		if (epoch != s_epoch) return;
		const char* outcome = gestureResult == HorseMovingCare::Result::Cancelled
			? "You reassured your {mount}. The pat was interrupted."
			: gestureResult == HorseMovingCare::Result::Unavailable
			? "You reassured your {mount}. You couldn't pat it."
			: "You reassured your {mount}.";
		PlayerMessage(complete ? Named(id, outcome) : reason);
	}
	static void SoundCue(unsigned id, Cue cue, bool stroke = true, bool brushing = false)
	{
		if (cue == Care || cue == Reassurance) {
			unsigned epoch = s_epoch;
			if (stroke) HorseVoice::Foley(id, brushing ? ContextActionAudio::Path(ContextActionAudio::Cue::Brush) : "Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\stroke.wav", .7f);
			if (epoch != s_epoch) return;
			HorseVoice::Play(id, "Data\\Sound\\fx\\drivables\\hap_horse\\idle\\nose.wav", .65f, HorseVoice::Friendly, 1.7f);
		} else if (cue == Greeting)
			HorseVoice::Play(id, "Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\nicker.wav", .8f, HorseVoice::Greeting, 3);
		else if (cue == Alarm)
			HorseVoice::Play(id, "Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\alarm_snort.wav", .65f, HorseVoice::Alarm, .7f);
		else if (cue == Recovery)
			HorseVoice::Play(id, "Data\\Sound\\fx\\drivables\\hap_horse\\idle\\breathing\\breathing_03.wav", .35f, HorseVoice::Recovery, 3.6f);
	}
	void StandingContact(unsigned id, bool brushing)
	{
		if (s_busy || !Resolve(id)) return;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		if (auto* state = Get(id)) HorseReactionPolicy::Calm(state->policy);
		SoundCue(id, Care, true, brushing);
	}
	void Update(float dt, bool gameplay)
	{
		if (s_busy || !gameplay || !std::isfinite(dt) || dt <= 0) return;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		unsigned epoch = s_epoch;
		if (dt > .1f) dt = .1f;
		HorseVoice::Update(dt);
		if (epoch != s_epoch) return;
		HorseReactionAnimation::Update();
		if (epoch != s_epoch) return;
		using namespace HorseReactionAnimation;
		for (auto& state : s_states) {
			if (!state.id) continue;
			auto* horse = Resolve(state.id);
			if (!horse || !horse->GetRefNiNode() || horse->inWater || horse->isSwimming) {
				unsigned id = state.id, rider = state.rider;
				bool interrupted = state.reassuring;
				state = {};
				HorseMovingCare::Cancel(id, true);
				if (epoch != s_epoch) return;
				HorseMovingCare::TakeResult(id, rider);
				Stop(id, Head);
				if (epoch != s_epoch) return;
				Stop(rider, Gesture);
				if (epoch != s_epoch) return;
				if (interrupted) {
					Log("horse calm: %08X interrupted; horse unavailable", id);
					PlayerMessage("Reassurance interrupted.");
				}
				if (epoch != s_epoch) return;
				continue;
			}
			auto ride = HorseMount::ReactionState(state.id);
			auto traits = HorseOwnership::Experience(state.id);
			HorseReactionPolicy::Step(state.policy, dt, traits.nerve, HorseExperiencePolicy::Bond(traits));
			state.quiet = std::fmin(8.f, state.quiet + dt);
			auto gestureResult = HorseMovingCare::TakeResult(state.id, state.rider);
			if (state.reassuring) {
				state.calmElapsed += dt;
				float response = state.active == Reassurance ? Progress(state.id, Head) : -1;
				if (state.active == Reassurance && state.sounded && response >= kResponseComplete) state.responseDone = true;
				if (state.visible && gestureResult != HorseMovingCare::Result::None) {
					state.gestureResult = gestureResult;
					state.visible = false;
					Log("horse calm: %08X visible pat outcome %u", state.id, static_cast<unsigned>(gestureResult));
				}
				const char* cancel = nullptr;
				if (ride.rider != state.rider || ride.careBlock != HorseMount::CareBlock::None)
					cancel = "Reassurance interrupted.";
				else if (state.pending == Alarm) cancel = Named(state.id, "Your {mount} was startled. Reassurance interrupted.");
				else if ((!state.responseDone && ((state.active != Reassurance && state.pending != Reassurance)
					|| (state.active == Reassurance && response < 0)))
					|| state.calmElapsed > (state.gestureRequested ? 12.f : kResponseTimeout))
					cancel = Named(state.id, "Your {mount} couldn't respond. Try again.");
				bool complete = !cancel && state.responseDone && !state.visible;
				if (!cancel && state.gestureRequested && !state.contactFoley
					&& (HorseMovingCare::ContactReached(state.id, state.rider) || gestureResult == HorseMovingCare::Result::Completed)) {
					state.contactFoley = true;
					HorseVoice::Foley(state.id, "Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\stroke.wav", .7f);
					if (epoch != s_epoch) return;
				}
				if (cancel || complete) FinishReassurance(state, complete, complete ? "completed" : cancel,
					ride.rider != state.rider || ride.careBlock != HorseMount::CareBlock::None || state.pending != Alarm);
				else if (state.wrist && (!ride.calmSafe || ride.gait != state.gait || Progress(state.rider, Gesture) < 0)) {
					state.wrist = false; state.wristDone = true;
					Stop(state.rider, Gesture, .2f);
				} else if (!state.wrist && !state.wristDone && state.calmElapsed <= kResponseWait && ride.calmSafe) {
					bool started = Start(state.rider, static_cast<Clip>(CalmRider + ride.gait));
					if (epoch != s_epoch) return;
					if (started) { state.wrist = true; state.gait = ride.gait; }
				}
				if (epoch != s_epoch) return;
			}
			if (state.pending == Alarm && state.active != None && state.active != Alarm) {
				state.active = None;
				Stop(state.id, Head, .12f);
				if (epoch != s_epoch) return;
			}
			if (state.active != None) {
				float phase = Progress(state.id, Head);
				state.elapsed += dt;
				if (!ride.safe || (state.still && !ride.still)) {
					state.active = None;
					Stop(state.id, Head);
				} else if (!state.sounded && phase >= .12f) {
					state.sounded = true;
					if (state.active == Care && state.careCalms) HorseReactionPolicy::Calm(state.policy);
					SoundCue(state.id, state.active, state.active != Reassurance || !state.gestureRequested);
				}
				if (epoch != s_epoch) return;
				if (phase < 0 || state.elapsed > 4) state.active = None;
			}
			if (state.pending != None) {
				state.deadline -= dt;
				if (state.deadline <= 0) state.pending = None;
				else if (state.active == None && ride.safe) {
					Cue cue = state.pending;
					bool still = ride.still && !ride.rider;
					Clip clip = cue == Reassurance ? CareRide : cue == Care ? (still ? CareStill : CareRide)
						: cue == Alarm                                      ? (ride.rider ? state.mountedAlarm : still ? AlarmStill
																													   : AlarmRide)
						: cue == Greeting && still                          ? HorseReactionAnimation::Greeting
						: still                                             ? RecoveryStill
																			: RecoveryRide;
					if (ride.rider && (cue == Care || cue == Reassurance))
						clip = HorseAffinity::Get(state.id).stage >= HorseAffinityPolicy::Trusted ? MountedRelax : MountedAttend;
					if (Start(state.id, clip) && epoch == s_epoch) {
						if (state.pending == cue) state.pending = None;
						state.active = cue; state.sounded = false;
						state.careCalms = state.pendingCalms;
						state.elapsed = 0; state.still = still;
					}
					if (epoch != s_epoch) return;
				}
			} else if (state.policy.recovery && state.active == None) {
				state.policy.recovery = false; Queue(state, Recovery);
			} else if (state.policy.arousal > .3f && state.policy.breath <= 0 && state.active == None) {
				state.policy.breath = 7; SoundCue(state.id, Recovery);
				if (epoch != s_epoch) return;
			}
		}
	}
	void Reset()
	{
		++s_epoch;
		for (auto& state : s_states) state = {};
		HorseMovingCare::Reset();
		HorseReactionAnimation::Reset(); HorseVoice::Reset();
	}
}
