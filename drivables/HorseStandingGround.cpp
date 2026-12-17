#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "HorseStandingGround.h"
#include "HorseSlope.h"
#include "HorseIdlePolicy.h"
#include "HorseOwnership.h"
#include "HorseLead.h"
#include "HorseTethers.h"
#include "HorseAppearance.h"
#include "HorseCommandRuntime.h"
#include "HorseCareAccess.h"
#include "HorseSocial.h"
#include "HorseCrap.h"
#include "HorseReactions.h"
#include "HavokBodyApi.h"
#include "SceneQueries.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "Log.h"
#include <cmath>
#include <cstdint>
#include <iterator>

namespace Drivables { bool HorsePettingActive(UInt32 refID); }

namespace Drivables::HorseStandingGround
{
	constexpr const char* kPivot = "##DrvHorseSlope";
	constexpr float kWaitHandoffSeconds = .5f;
	struct Scene
	{
		unsigned id = 0;
		std::uintptr_t actor = 0, root = 0, cell = 0, process = 0;
		NiVector3 position;
		float yaw = 0, scale = 1;
		bool enabled = false;
	};
	struct State
	{
		Scene scene;
		HorseSlope::State forward, side;
		float poll = 0, settled = 0, returned = 0;
		unsigned reason = HorseSlope::kReleased, logs = 0;
		bool written = false, attempted = false, unavailable = false;
	};
	//the player's held horse, then the riderless horses standing near the player
	static State s_state;
	constexpr unsigned kLoose = 8;
	//units from the player inside which a riderless horse is fitted, and the s between looks for them
	constexpr float kLooseReach = 3000.0f, kLooseScan = 1.0f;
	//s between a state's ground samples
	constexpr float kHeldPoll = .2f, kLoosePoll = .5f;
	static State s_loose[kLoose];
	static unsigned s_looseHorse[kLoose] = {};
	static float s_looseScan = 0;
	static UInt32 s_known[4096];
	static unsigned s_epoch = 0;
	static bool s_busy = false, s_interrupted = false;
	struct Operation
	{
		Operation() { s_busy = true; s_interrupted = false; }
		~Operation() { s_busy = false; }
	};
	static Actor* Resolve(unsigned id)
	{
		auto* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor() || LookupForm(id) != form) return nullptr;
		auto* horse = static_cast<Actor*>(form);
		return !horse->IsDeleted() && horse->baseForm
			&& HorseAppearance::IsBase(horse->baseForm->refID) ? horse : nullptr;
	}
	static bool Capture(unsigned id, Scene& scene)
	{
		auto* horse = Resolve(id);
		if (!horse || !horse->parentCell || !horse->GetRefNiNode()
			|| horse->parentCell->loadingStage != TESObjectCELL::kState_Attached) return false;
		scene.id = id;
		scene.actor = reinterpret_cast<std::uintptr_t>(horse);
		scene.root = reinterpret_cast<std::uintptr_t>(horse->GetRefNiNode());
		scene.cell = reinterpret_cast<std::uintptr_t>(horse->parentCell);
		scene.process = reinterpret_cast<std::uintptr_t>(horse->baseProcess);
		scene.position = horse->position;
		scene.yaw = horse->rotation.z;
		scene.scale = horse->GetRefNiNode()->m_transformWorld.scale;
		auto* profile = ProfileForForm(horse->baseForm->refID);
		scene.enabled = profile && profile->mountSlopeAlignment && profile->horseAppearance;
		return std::isfinite(scene.position.x) && std::isfinite(scene.position.y)
			&& std::isfinite(scene.position.z) && std::isfinite(scene.yaw)
			&& std::isfinite(scene.scale) && scene.scale >= .1f && scene.scale <= 10;
	}
	static bool SameScene(const Scene& a, const Scene& b)
	{
		return a.id == b.id && a.actor == b.actor && a.root == b.root && a.cell == b.cell
			&& a.process == b.process && a.scale == b.scale && a.enabled == b.enabled;
	}
	static bool FreeStanding(unsigned id)
	{
		auto command = HorseOwnership::GetCommand(id);
		return !HorseTethers::Contains(id)
			&& (command == HorseOwnership::kCommandFree || command == HorseOwnership::kCommandFollow);
	}
	static bool Held(unsigned id)
	{
		return HorseOwnership::ActiveHorseRefID() == id && HorseOwnership::IsStabled(id)
			&& !AnySessionDriving(id) && (HorseWaitOwnsRestraint(id) || FreeStanding(id) || HorseActivationPending(id) || HorseCareMounting(id) || (s_state.scene.id == id && s_state.returned > 0 && HorseOwnership::GetCommand(id) == HorseOwnership::kCommandWait));
	}
	//any other horse nobody rides
	static bool Loose(unsigned id)
	{
		return id != HorseOwnership::ActiveHorseRefID() && !AnySessionDriving(id);
	}
	using Holds = bool (*)(unsigned);
	static Holds HoldsFor(const State& state) { return &state == &s_state ? Held : Loose; }
	static bool Current(const Scene& scene, unsigned epoch, Holds holds)
	{
		Scene now;
		return epoch == s_epoch && !s_interrupted && (!holds || holds(scene.id)) && Capture(scene.id, now)
			&& epoch == s_epoch && !s_interrupted && SameScene(scene, now)
			&& (!holds || holds(scene.id))
			&& scene.position.x == now.position.x && scene.position.y == now.position.y
			&& scene.position.z == now.position.z && scene.yaw == now.yaw;
	}
	static NiAVObject* Find(NiNode* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		return root ? root->GetObjectByName(&key) : nullptr;
	}
	static void Restore(unsigned id)
	{
		unsigned epoch = s_epoch;
		Scene now;
		if (!Capture(id, now)) return;
		auto* pivot = Find(reinterpret_cast<NiNode*>(now.root), kPivot);
		if (!Current(now, epoch, nullptr) || !pivot) return;
		pivot->m_transformLocal.translate = { 0, 0, 0 };
		ThisCall(kAddr_MakeZRotation, &pivot->m_transformLocal.rotate, 0.0f);
		UpdateSceneObject(reinterpret_cast<UInt8*>(pivot));
	}
	static void Reset(State& state)
	{
		bool wasBusy = s_busy;
		s_busy = true;
		unsigned id = state.written ? state.scene.id : 0;
		state = {};
		++s_epoch;
		s_interrupted = false;
		if (id) Restore(id);
		s_busy = wasBusy;
	}
	void Reset()
	{
		Reset(s_state);
		for (unsigned i = 0; i < kLoose; ++i) {
			Reset(s_loose[i]);
			s_looseHorse[i] = 0;
		}
		s_looseScan = 0;
	}
	static State* Of(unsigned id)
	{
		if (!id) return nullptr;
		if (s_state.scene.id == id) return &s_state;
		for (State& state : s_loose)
			if (state.scene.id == id) return &state;
		return nullptr;
	}
	void Release(unsigned id)
	{
		if (State* state = Of(id)) Reset(*state);
		else if (id) {
			bool wasBusy = s_busy;
			s_busy = true;
			++s_epoch;
			Restore(id);
			s_busy = wasBusy;
		}
	}
	bool Read(unsigned id, Pose& pose)
	{
		State* state = s_busy ? nullptr : Of(id);
		if (!state || !state->written || state->reason != HorseSlope::kSupported
			|| !Current(state->scene, s_epoch, nullptr)) return false;
		pose = {state->forward.pitch, state->side.pitch, state->forward.height, state->scene.root};
		return true;
	}
	bool Take(unsigned id, Pose& pose)
	{
		if (!Read(id, pose)) return false;
		//the rider takes the existing pivot without an intervening identity write.
		*Of(id) = {};
		++s_epoch;
		return true;
	}
	bool Return(unsigned id, const Pose& pose)
	{
		if (s_busy || !id || HorseOwnership::ActiveHorseRefID() != id
			|| (s_state.written && s_state.scene.id != id)
			|| !HorseOwnership::IsStabled(id)
			|| HorseOwnership::GetCommand(id) != HorseOwnership::kCommandWait) return false;
		Scene scene;
		if (!Capture(id, scene) || !scene.enabled || scene.root != pose.root
			|| !std::isfinite(pose.pitch) || !std::isfinite(pose.roll) || !std::isfinite(pose.height)) return false;
		s_state = {};
		++s_epoch;
		s_state.scene = scene;
		s_state.forward.pitch = s_state.forward.target = pose.pitch;
		s_state.forward.height = s_state.forward.targetHeight = pose.height;
		s_state.side.pitch = s_state.side.target = pose.roll;
		s_state.reason = HorseSlope::kSupported;
		s_state.written = true;
		s_state.settled = .25f;
		s_state.returned = kWaitHandoffSeconds;
		return true;
	}
	static bool Eligible(const State& state, const Scene& scene, unsigned epoch)
	{
		const Holds holds = HoldsFor(state);
		const bool loose = holds == Loose;
		auto Current = [holds](const Scene& s, unsigned e) {
			return HorseStandingGround::Current(s, e, holds);
		};
		if (!scene.enabled || !holds(scene.id)
			|| HorsePettingActive(scene.id) || HorseLead::Active(scene.id)
			|| HorseCrap::Busy(scene.id)
			|| HorseReactions::Busy(scene.id) || HorseSocial::Busy(scene.id)) return false;
		auto* horse = Resolve(scene.id);
		if (!horse || !Current(scene, epoch) || horse->GetDead()) return false;
		if (loose ? horse->lifeState != Actor::kLifeState_Alive
				  : (horse->lifeState != Actor::kLifeState_Restrained
						&& !(horse->lifeState == Actor::kLifeState_Alive && (HorseActivationPending(scene.id) || HorseCareMounting(scene.id) || state.returned > 0 || FreeStanding(scene.id))))
					|| (horse->lifeState == Actor::kLifeState_Restrained && !HorseWaitOwnsRestraint(scene.id)
						&& !HorseActivationPending(scene.id) && !HorseCareMounting(scene.id) && state.returned <= 0)) return false;
		if (horse->isInCombat
			|| horse->combatTarget || horse->inWater || horse->isSwimming
			|| !horse->baseProcess || horse->baseProcess->processLevel != 0) return false;
		bool disabled = horse->GetDisabled();
		if (!Current(scene, epoch) || disabled) return false;
		bool knocked = horse->GetHasKnockedState();
		if (!Current(scene, epoch) || knocked) return false;
		bool sitting = horse->GetSitSleepState() != 0;
		if (!Current(scene, epoch) || sitting) return false;
		auto* package = horse->baseProcess->GetInterruptPackage();
		if (!Current(scene, epoch) || package) return false;
		if (loose || FreeStanding(scene.id)) {
			auto* mover = horse->actorMover;
			if (!mover) return false;
			UInt32 flags = mover->GetMovementFlags();
			if (!Current(scene, epoch) || horse->actorMover != mover
				|| HorseIdlePolicy::HasMovementIntent(flags)) return false;
		}
		auto* controller = horse->baseProcess->GetCharacterController();
		if (!Current(scene, epoch) || !controller
			|| controller->chrContext.hkState != hkpCharacterState::kState_OnGround) return false;
		return true;
	}
	static bool Sample(State& state, const Scene& scene, unsigned epoch)
	{
		const Holds holds = HoldsFor(state);
		auto Current = [holds](const Scene& s, unsigned e) {
			return HorseStandingGround::Current(s, e, holds);
		};
		auto* horse = Resolve(scene.id);
		if (!horse || !Current(scene, epoch)) return false;
		UInt32 filter = VehicleFilterInfo(horse, LAYER_CAMERAPICK);
		if (!Current(scene, epoch) || !(filter & 0xFFFF0000)) return false;
		float fx = std::sin(scene.yaw), fy = std::cos(scene.yaw);
		float x[] = { fx, 0, -fx, fy, -fy };
		float y[] = { fy, 0, -fy, -fx, fx };
		HorseSlope::Contact forward[3], side[3];
		SceneQueries::GroundRequest request;
		GroundProbePolicy policy;
		policy.above = 120 * scene.scale; policy.below = 180 * scene.scale;
		policy.ignoreWater = true;
		for (unsigned i = 0; i < 5; ++i) {
			horse = Resolve(scene.id);
			if (!horse || !Current(scene, epoch)) return false;
			request = { { scene.position.x + x[i] * HorseSlope::kProbeHalfSpan * scene.scale,
				scene.position.y + y[i] * HorseSlope::kProbeHalfSpan * scene.scale, scene.position.z },
				filter, horse, nullptr, &policy };
			float height = 0;
			NiVector3 normal = {};
			bool hit = SceneQueries::ProbeGroundSelected({}, request,
				{ &height, nullptr, nullptr, nullptr, nullptr, &normal });
			if (!Current(scene, epoch)) return false;
			if (i < 3) forward[i] = { hit, height, normal.x * fx + normal.y * fy, normal.z };
			if (i == 1) side[1] = { hit, height, normal.x * fy - normal.y * fx, normal.z };
			if (i >= 3) side[i == 3 ? 0 : 2] = { hit, height, normal.x * fy - normal.y * fx, normal.z };
		}
		auto along = HorseSlope::Solve(forward[0], forward[1], forward[2], scene.position.z, scene.scale);
		auto across = HorseSlope::Solve(side[0], side[1], side[2], scene.position.z, scene.scale);
		unsigned reason = along.reason != HorseSlope::kSupported ? along.reason : across.reason;
		float gx = std::tan(across.pitch), gy = std::tan(along.pitch);
		if (reason == HorseSlope::kSupported && std::atan(std::sqrt(gx * gx + gy * gy)) > HorseSlope::kMaxPitch)
			reason = HorseSlope::kSteep;
		state.forward.target = reason == HorseSlope::kSupported ? along.pitch : 0;
		state.forward.targetHeight = reason == HorseSlope::kSupported ? along.height : 0;
		state.side.target = reason == HorseSlope::kSupported ? HorseSlope::SideRoll(gx, along.pitch) : 0;
		if (reason != state.reason && state.logs < 12) {
			++state.logs;
			Log("horse standing ground: %08X %s pitch=%.1f roll=%.1f height=%.2f",
				scene.id, HorseSlope::ReasonName(reason), state.forward.target * 57.2957795f,
				state.side.target * 57.2957795f, state.forward.targetHeight);
		}
		state.reason = reason;
		return true;
	}
	static NiMatrix33 Product(const NiMatrix33& a, const NiMatrix33& b)
	{
		NiMatrix33 out;
		((NiMatrix33*(__thiscall*)(const NiMatrix33*, NiMatrix33*, const NiMatrix33*))
			kAddr_MatrixMultiply)(&a, &out, &b);
		return NiMatrix33(out);
	}
	static void Apply(State& state, const Scene& scene, unsigned epoch)
	{
		const Holds holds = HoldsFor(state);
		auto Current = [holds](const Scene& s, unsigned e) {
			return HorseStandingGround::Current(s, e, holds);
		};
		auto* root = reinterpret_cast<NiNode*>(scene.root);
		auto* pivot = Find(root, kPivot);
		if (!Current(scene, epoch)) return;
		auto* bone = Find(root, "Bip01 NonAccum");
		if (!Current(scene, epoch)) return;
		if (!pivot && bone && !state.attempted) {
			state.attempted = true;
			SpliceNodeAbove(bone, kPivot);
			if (!Current(scene, epoch)) return;
			pivot = Find(root, kPivot);
			if (!Current(scene, epoch)) return;
			bone = Find(root, "Bip01 NonAccum");
			if (!Current(scene, epoch)) return;
		}
		if (!pivot || !bone || bone->m_parent != pivot || !pivot->m_parent) {
			Reset(state);
			if (Current(scene, s_epoch)) {
				state.scene = scene;
				state.unavailable = true;
			}
			return;
		}
		auto* parent = pivot->m_parent;
		if (!std::isfinite(parent->m_transformWorld.scale) || parent->m_transformWorld.scale < .001f) return;
		NiMatrix33 yaw, inverseYaw, tilt;
		ThisCall(kAddr_MakeZRotation, &yaw, scene.yaw);
		ThisCall(kAddr_MakeZRotation, &inverseYaw, -scene.yaw);
		ThisCall(kAddr_MatrixFromEuler, &tilt, -state.forward.pitch, state.side.pitch, 0.0f);
		auto worldTilt = Product(Product(yaw, tilt), inverseYaw);
		NiTransform inverseParent;
		ThisCall(0x4B4880, &parent->m_transformWorld, &inverseParent);
		pivot->m_transformLocal.rotate = Product(inverseParent.rotate, Product(worldTilt, parent->m_transformWorld.rotate));
		NiVector3 delta = { parent->m_transformWorld.translate.x - scene.position.x,
			parent->m_transformWorld.translate.y - scene.position.y,
			parent->m_transformWorld.translate.z - scene.position.z };
		NiVector3 rotated;
		ThisCall(0x4B4500, &worldTilt, &rotated, &delta);
		delta = {rotated.x - delta.x, rotated.y - delta.y, rotated.z - delta.z + state.forward.height};
		pivot->m_transformLocal.translate = WorldDeltaToLocal(parent, delta);
		state.written = true;
		UpdateSceneObject(reinterpret_cast<UInt8*>(pivot));
	}
	static void Step(State& state, unsigned id, float dt, float poll)
	{
		if (state.returned > 0) state.returned -= HorseSlope::FrameTime(dt);
		Scene scene;
		if (!std::isfinite(dt) || dt <= 0 || dt > .25f || !Capture(id, scene)) {
			Reset(state);
			return;
		}
		if (!SameScene(scene, state.scene)) {
			Reset(state);
			state.scene = scene;
		}
		unsigned epoch = s_epoch;
		if (!Eligible(state, scene, epoch)) {
			Reset(state);
			return;
		}
		if (state.unavailable) return;
		bool moved = HorseIdlePolicy::TransformMoved(state.scene.position.x, state.scene.position.y,
			state.scene.position.z, state.scene.yaw, scene.position.x, scene.position.y, scene.position.z, scene.yaw);
		state.scene = scene;
		if (moved) {
			Reset(state);
			return;
		}
		state.settled += dt;
		if (state.settled < .25f) return;
		state.poll -= dt;
		if (state.poll <= 0) {
			state.poll = poll;
			if (!Sample(state, scene, epoch)) {
				if (epoch == s_epoch) Reset(state);
				return;
			}
		}
		HorseSlope::Step(state.forward, true, dt);
		HorseSlope::Step(state.side, true, dt);
		if (Current(scene, epoch, HoldsFor(state)) && Eligible(state, scene, epoch)) Apply(state, scene, epoch);
		else if (epoch == s_epoch) Reset(state);
	}
	//squared planar distance to the player of a riderless horse worth fitting, negative for any other
	static float LooseDistance(unsigned id, PlayerCharacter* player)
	{
		auto* horse = Resolve(id);
		if (!horse || !Loose(id) || horse->GetDead() || !horse->GetRefNiNode() || !horse->parentCell) return -1;
		auto* here = player->parentCell;
		auto* there = horse->parentCell;
		if (there != here && (there->IsInterior() || here->IsInterior() || there->worldSpace != here->worldSpace)) return -1;
		float dx = horse->position.x - player->position.x, dy = horse->position.y - player->position.y;
		float distance2 = dx * dx + dy * dy;
		return distance2 < kLooseReach * kLooseReach ? distance2 : -1;
	}
	//the nearest riderless horses take the free slots, one that left reach or was mounted gives its slot up
	static void Assign(float dt)
	{
		s_looseScan -= HorseSlope::FrameTime(dt);
		if (s_looseScan > 0) return;
		s_looseScan = kLooseScan;
		auto* player = PlayerCharacter::GetSingleton();
		if (!player || !player->parentCell) return;
		for (unsigned i = 0; i < kLoose; ++i)
			if (s_looseHorse[i] && LooseDistance(s_looseHorse[i], player) < 0) {
				Reset(s_loose[i]);
				s_looseHorse[i] = 0;
			}
		unsigned count = HorseAppearance::Known(s_known, (unsigned)std::size(s_known));
		for (unsigned i = 0; i < kLoose; ++i) {
			if (s_looseHorse[i]) continue;
			unsigned best = 0;
			float nearest = -1;
			for (unsigned k = 0; k < count; ++k) {
				bool taken = false;
				for (unsigned held : s_looseHorse) taken |= held == s_known[k];
				if (taken) continue;
				float distance2 = LooseDistance(s_known[k], player);
				if (distance2 >= 0 && (nearest < 0 || distance2 < nearest)) {
					nearest = distance2;
					best = s_known[k];
				}
			}
			if (!best) return;
			s_looseHorse[i] = best;
		}
	}
	void Update(float dt, bool gameplay)
	{
		if (s_busy) {
			s_interrupted = true;
			return;
		}
		Operation operation;
		if (!gameplay) return;
		Step(s_state, HorseOwnership::ActiveHorseRefID(), dt, kHeldPoll);
		Assign(dt);
		for (unsigned i = 0; i < kLoose; ++i)
			if (s_looseHorse[i]) Step(s_loose[i], s_looseHorse[i], dt, kLoosePoll);
	}
}
