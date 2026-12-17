#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "HorseInertia.h"
#include "HorseInertiaPolicy.h"
#include "OccupantSway.h"
#include "SceneApi.h"
#include "SessionLimits.h"
#include "RideContinuation.h"
#include "HorseAnimTrace.h"
#include "HorseRiderTrace.h"

namespace HorseInertia
{
	struct State
	{
		Drivables::OccupantSway::State pose;
		HorseInertiaPolicy::State motion;
		HorseInertiaPolicy::CanterFlex flex;
		HorseInertiaPolicy::WeightShift shift;
		float poseDt = 0;
		bool canter = false;
		UInt32 riderID = 0, horseID = 0;
		const Actor* rider = nullptr;
		const TESObjectREFR* horse = nullptr;
		const AnimData* animation = nullptr;
		const NiNode* root = nullptr;
		const TESObjectCELL* cell = nullptr;
		const TESWorldSpace* world = nullptr;
		const NiControllerSequence* base = nullptr;
		unsigned frame = 0;
		bool busy = false, cancel = false;
	};
	static State s_states[Drivables::kMaxAiSessions + 1];
	static unsigned s_frame = 0;
	static HorseAnimTrace::Rider* Trace(unsigned slot)
	{
		auto* frame = slot ? nullptr : HorseAnimTrace::Current();
		return frame ? &frame->rider : nullptr;
	}
	struct TracePose
	{
		unsigned slot;
		Drivables::RideContinuation::Token context;
		std::uintptr_t root;
		~TracePose()
		{
			if (!root || !context.animation || !Drivables::RideContinuation::Current(context)) return;
			auto* current = context.animation->nSceneRoot;
			if (reinterpret_cast<std::uintptr_t>(current) == root) HorseRiderTrace::Capture(slot, current);
		}
	};

	static NiNode* Root(const State& state)
	{
		TESForm* form = state.riderID ? Drivables::LookupForm(state.riderID) : nullptr;
		if (!form || form != state.rider || !form->IsActor()) return nullptr;
		auto* actor = (Actor*)form;
		AnimData* animation = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		return animation && animation == state.animation && animation->actor == actor
			&& animation->nSceneRoot == state.root ? animation->nSceneRoot : nullptr;
	}
	static void Restore(State& state)
	{
		if (!state.pose.applied) return;
		NiNode* root = Root(state);
		TempNiRefObject lease(root);
		Drivables::OccupantSway::Restore(state.pose, root);
	}
	struct Operation
	{
		State& state;
		Operation(State& value) : state(value) { state.busy = true; }
		~Operation()
		{
			if (state.cancel) { Restore(state); state = {}; }
			state.busy = false;
		}
	};

	void Clear(unsigned slot)
	{
		if (slot > Drivables::kMaxAiSessions) return;
		State& state = s_states[slot];
		state.cancel = true;
		if (!state.busy) { Operation operation(state); }
	}
	void RestoreAll()
	{
		for (auto& state : s_states) {
			if (state.busy) { state.cancel = true; continue; }
			Operation operation(state);
			Restore(state);
		}
	}
	void ClearAll()
	{
		for (unsigned slot = 0; slot <= Drivables::kMaxAiSessions; ++slot) Clear(slot);
	}
	void BeginFrame()
	{
		RestoreAll();
		if (!++s_frame) ++s_frame;
	}
	void Update(unsigned slot, Actor* rider, TESObjectREFR* horse, AnimData* animation, float dt, Mode mode, Stride stride)
	{
		if (slot > Drivables::kMaxAiSessions) return;
		State& state = s_states[slot];
		if (state.busy) return;
		Operation operation(state);
		if (auto* trace = Trace(slot)) {
			trace->updateCalled = 1;
			trace->eligible = mode != Mode::Off;
		}
		if (mode == Mode::Off || !rider || !horse || !horse->IsActor() || !animation || animation->actor != rider || !animation->nSceneRoot) {
			state.cancel = true; return;
		}
		auto* cell = horse->parentCell;
		auto* world = cell ? cell->worldSpace : nullptr;
		bool same = state.rider == rider && state.horse == horse && state.riderID == rider->refID
			&& state.horseID == horse->refID && state.animation == animation
			&& state.root == animation->nSceneRoot && state.world == world
			&& (state.cell == cell || (!slot && world));
		if (same && state.frame == s_frame) return;
		bool consecutive = same && state.frame + 1 == s_frame;
		if (!consecutive && mode != Mode::Riding) {
			state.cancel = true;
			return;
		}
		auto riderToken = Drivables::RideContinuation::Capture(rider, animation);
		auto horseToken = Drivables::RideContinuation::Capture((Actor*)horse);
		Restore(state);
		if (state.cancel || !Drivables::RideContinuation::Current(riderToken)
			|| !Drivables::RideContinuation::Current(horseToken) || horse->parentCell != cell) {
			state.cancel = true;
			return;
		}
		if (!consecutive) state.motion = {};
		state.riderID = rider->refID; state.horseID = horse->refID;
		state.rider = rider; state.horse = horse; state.animation = animation;
		state.root = animation->nSceneRoot;
		state.cell = cell;
		state.world = world;
		state.frame = s_frame;
		state.base = animation->idleAnim ? animation->idleAnim->agSequence : nullptr;
		//reference position is actual movement, not the controller's requested speed
		state.motion.Step(horse->position.x, horse->position.y, horse->rotation.z, dt, mode == Mode::Air);
		if (!consecutive || !state.motion.samples) {
			state.flex = {};
			state.shift = {};
		}
		bool riding = !slot && state.motion.samples && mode != Mode::Air;
		state.canter = riding && stride.gait >= HorseLife::Canter && stride.gait <= HorseLife::CanterRight;
		bool trot = stride.gait == HorseLife::Trot;
		bool shifting = riding && mode == Mode::Riding && (stride.gait == HorseLife::Walk || trot);
		if (shifting || state.shift.roll != 0)
			state.shift.Step(shifting ? stride.phase : -1, stride.speed, trot, state.motion.roll.angle, dt);
		state.poseDt = dt;
		state.pose.motion.pitch.position = state.motion.pitch.angle;
		state.pose.motion.roll.position = state.motion.roll.angle + state.shift.roll;
		if (auto* trace = Trace(slot)) {
			trace->updated = 1;
			trace->pitch = state.motion.pitch.angle;
			trace->roll = state.pose.motion.roll.position;
			trace->ax = state.motion.ax;
			trace->ay = state.motion.ay;
		}
	}
	void Apply(unsigned slot, Actor* rider, NiNode* root, NiAVObject* frame)
	{
		if (slot > Drivables::kMaxAiSessions) return;
		State& state = s_states[slot];
		if (state.busy) return;
		bool recording = Trace(slot) && rider && root;
		//capture after operation cleanup so rejected poses include their native restoration.
		TracePose snapshot { slot, recording ? Drivables::RideContinuation::Capture(rider) : Drivables::RideContinuation::Token{},
			recording ? reinterpret_cast<std::uintptr_t>(root) : 0 };
		Operation operation(state);
		using Result = HorseAnimTrace::InertiaApply;
		if (auto* trace = Trace(slot)) { trace->sway = trace->attempts = trace->beforeValid = 0; trace->gain = trace->miss = 0; }
		auto fail = [&](Result reason) {
			if (auto* trace = Trace(slot)) trace->apply = reason;
			state.cancel = true;
		};
		if (!rider || !root || !frame) { fail(Result::InvalidInput); return; }
		if (state.rider != rider) { fail(Result::NoState); return; }
		if (state.frame != s_frame) { fail(Result::StaleFrame); return; }
		if (Root(state) != root) { fail(Result::RootChanged); return; }
		TESForm* horse = Drivables::LookupForm(state.horseID);
		const AnimData* animation = state.animation;
		if (!horse || horse != state.horse || !horse->IsActor() || ((TESObjectREFR*)horse)->parentCell != state.cell) { fail(Result::HorseChanged); return; }
		if (!animation->idleAnim || animation->idleAnim->agSequence != state.base || !state.base) { fail(Result::SequenceChanged); return; }
		if (state.base->state != NiControllerSequence::kState_Animating
			&& state.base->state != 2 && state.base->state != 5) {
			fail(Result::Blending);
			return;
		}
		if (rider->baseProcess->IsWeaponOut() || rider->baseProcess->GetWantsWeaponOut()) { fail(Result::Weapon); return; }
		TempNiRefObject rootLease(root), frameLease(frame);
		//the renderer can publish the same rider more than once per simulation step
		if (state.poseDt > 0 && (state.canter || state.flex.tracking || state.flex.pitch != 0)) {
			static NiFixedString spineName = NiFixedString::Intern("Bip01 Spine");
			auto* spine = state.canter ? root->GetObjectByName(&spineName) : nullptr;
			if (spine) {
				const auto& local = spine->LocalRotate();
				state.flex.Step(local.cr[0][0], local.cr[2][0], state.poseDt);
			} else {
				state.flex.Settle(state.poseDt);
			}
			state.pose.motion.pitch.position = state.motion.pitch.angle + state.flex.pitch;
			state.poseDt = 0;
		}
		if (auto* trace = Trace(slot)) trace->pitch = state.pose.motion.pitch.position;
		Drivables::OccupantSway::Apply(state.pose, root, frame, true, true);
		if (Root(state) != root || state.cancel) {
			if (auto* trace = Trace(slot)) trace->apply = Result::ContextLost;
			state.cancel = true;
		} else {
			if (auto* trace = Trace(slot)) trace->apply = Result::Sway;
			HorseRiderTrace::Adjustment(slot, state.pose);
		}
	}
}
