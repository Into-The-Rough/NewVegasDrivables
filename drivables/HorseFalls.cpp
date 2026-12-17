#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/PluginAPI.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/havok.h"
#include "dynamics/HavokBody.h"
#include "dynamics/ContactFilter.h"
#include "HorseMount.h"
#include "HorseFalls.h"
#include "HorseAppearance.h"
#include "ActorVelocity.h"
#include "SceneApi.h"
#include "SeatOccupancy.h"
#include "Log.h"
#include <atomic>

namespace Drivables::HorseFalls
{
	constexpr unsigned kCrashSlots = 8;
	constexpr unsigned kCrashRecordVersion = 1;
	enum SlotState { kEmpty, kWriting, kReady };
	struct Crash
	{
		std::atomic<unsigned> ref{0};
		float elapsed = 0, retry = 0;
		int state = 0;
	};
	struct Slot
	{
		std::atomic<unsigned> state{kEmpty};
		Event event;
	};
	static Crash s_crashes[kCrashSlots];
	static Slot s_events[kEventCapacity];
	static std::atomic<unsigned> s_ridden{0}, s_epoch{1};
	static unsigned s_preLoad[kCrashSlots] = {};
	static bool s_loading = false, s_recordSeen = false, s_ready = false;
	static float s_resumeTime = 0;
	static HorseFall::Sample s_previous;
	static std::atomic_flag s_previousBusy = ATOMIC_FLAG_INIT;
	static thread_local TESActorBaseData* s_allowedBase = nullptr;
	static CallDetour s_pushCheck, s_updateCheck, s_baseCheck;
	using Eligibility = bool (__thiscall*)(Actor*);
	using BaseEligibility = bool (__thiscall*)(TESActorBaseData*);
	static Eligibility s_originalPush = nullptr, s_originalUpdate = nullptr;
	static BaseEligibility s_originalBase = nullptr;

	bool Holds(unsigned refID)
	{
		if (!refID) return false;
		for (const auto& entry : s_crashes)
			if (entry.ref.load(std::memory_order_relaxed) == refID) return true;
		return false;
	}

	//a seated occupant is never knocked out of its seat, refused per actor so no base form is written
	static bool Eligible(Actor* actor, Eligibility original)
	{
		if (actor && SeatOccupancy::IsSeatedOccupant(actor->refID)) return false;
		TESActorBaseData* previous = s_allowedBase;
		s_allowedBase = nullptr;
		if (actor && Holds(actor->refID)) {
			TESForm* base = actor->GetBaseForm();
			if (base && base->typeID == kFormType_TESCreature)
				s_allowedBase = &static_cast<TESActorBase*>(base)->baseData;
		}
		bool result = original(actor);
		s_allowedBase = previous;
		return result;
	}

	static bool __fastcall PushCheck(Actor* actor, void*)
	{
		return Eligible(actor, s_originalPush);
	}
	static bool __fastcall UpdateCheck(Actor* actor, void*)
	{
		return Eligible(actor, s_originalUpdate);
	}
	static bool __fastcall BaseCheck(TESActorBaseData* base, void*)
	{
		if (base && base == s_allowedBase) {
			s_allowedBase = nullptr;
			return true;
		}
		return s_originalBase(base);
	}

	bool InitHooks(bool knockAnimationGuard)
	{
		if (s_ready) return true;
		//each outer call carries its actor through the native checks. only the shared
		//no-knockdowns predicate is relaxed; the creature base is never modified.
		if (!knockAnimationGuard || *(UInt8*)0x91FF3E != 0xE8
			|| *(UInt8*)0x92019F != 0xE8 || *(UInt8*)0x8845F2 != 0xE8) {
			Log("horse fall: native crash hooks unavailable");
			return false;
		}
		bool base = s_baseCheck.ReplaceCall(0x8845F2, (UInt32)BaseCheck);
		s_originalBase = (BaseEligibility)s_baseCheck.GetOverwrittenAddr();
		bool push = base && s_pushCheck.ReplaceCall(0x91FF3E, (UInt32)PushCheck);
		s_originalPush = (Eligibility)s_pushCheck.GetOverwrittenAddr();
		bool update = push && s_updateCheck.ReplaceCall(0x92019F, (UInt32)UpdateCheck);
		s_originalUpdate = (Eligibility)s_updateCheck.GetOverwrittenAddr();
		if (!update) {
			if (push) WriteRelCall(0x91FF3E, s_pushCheck.GetOverwrittenAddr());
			if (base) WriteRelCall(0x8845F2, s_baseCheck.GetOverwrittenAddr());
			Log("horse fall: rolled back incomplete crash hooks");
			return false;
		}
		s_ready = true;
		Log("horse fall: native crash hooks ready, originals %08X/%08X/%08X",
			s_pushCheck.GetOverwrittenAddr(), s_updateCheck.GetOverwrittenAddr(),
			s_baseCheck.GetOverwrittenAddr());
		return true;
	}

	bool KnockRefusalReady()
	{
		return s_ready;
	}

	void SetRidden(unsigned refID, bool resume)
	{
		//menu resume resets the fall samples before havok finishes restoring the same horse
		if (resume && refID) s_resumeTime = 0.5f;
		else if (!refID || refID != s_ridden.load(std::memory_order_acquire)) s_resumeTime = 0;
		else if (s_resumeTime > 0) Log("horse resume: retained %.3fs of pose recovery for %08X", s_resumeTime, refID);
		s_ridden.store(0, std::memory_order_release);
		s_epoch.fetch_add(1, std::memory_order_acq_rel);
		s_ridden.store(refID, std::memory_order_release);
	}

	HorseFall::Sample Read(Actor* actor, bhkCharacterController* controller)
	{
		HorseFall::Sample sample;
		if (!actor || !controller || !controller->refObject || !actor->parentCell
			|| actor->inWater || actor->isSwimming)
			return sample;
		auto* proxy = static_cast<hkpCharacterProxy*>(controller->refObject);
		sample.ref = actor->refID;
		sample.epoch = s_epoch.load(std::memory_order_acquire);
		sample.controller = (std::uintptr_t)controller;
		sample.proxy = (std::uintptr_t)proxy;
		sample.cell = (std::uintptr_t)actor->parentCell;
		sample.state = controller->chrContext.hkState;
		sample.support = controller->surfaceInfo.supportedState;
		sample.supported = (controller->chrListener.flags & bhkCharacterListener::kSupported) != 0;
		sample.landed = (controller->chrListener.flags & bhkCharacterListener::kLanded) != 0;
		//use the scalar converter called by native controller Move (0xc73170).
		//the vehicle rigid-body velocity calibration is not the controller's scale.
		sample.velocityUnits = CdeclCall<float>(0x4A3E90, HavokBody::kMetresToGame);
		if (!std::isfinite(sample.velocityUnits) || sample.velocityUnits <= 0) return sample;
		sample.velocity = {proxy->velocity.x / sample.velocityUnits,
			proxy->velocity.y / sample.velocityUnits, proxy->velocity.z / sample.velocityUnits};
		sample.position = {actor->position.x / HavokBody::kMetresToGame,
			actor->position.y / HavokBody::kMetresToGame, actor->position.z / HavokBody::kMetresToGame};
		sample.nativeDrop = ThisCall<float>(0xC70550, controller) / HavokBody::kMetresToGame;
		//native grounded movement uses the listener normal, not surfaceInfo's cache.
		auto& normal = controller->chrListener.supportNormal;
		auto& surface = controller->surfaceInfo.surfaceVelocity;
		sample.normal = {normal.x, normal.y, normal.z};
		sample.surfaceVelocity = {surface.x / sample.velocityUnits,
			surface.y / sample.velocityUnits, surface.z / sample.velocityUnits};
		sample.gravity = controller->gravityMult;
		sample.valid = HorseFall::Finite(sample.position) && HorseFall::Finite(sample.velocity)
			&& HorseFall::Finite(sample.normal) && HorseFall::Finite(sample.surfaceVelocity)
			&& std::isfinite(sample.gravity) && HorseFall::Length(sample.velocity) < 100.0f;
		return sample;
	}

	HorseFall::Flight FlightFor(const HorseFall::Sample& sample, float dt)
	{
		if (!sample.valid || !HorseFall::Air(sample) || sample.supported
			|| sample.epoch != s_epoch.load(std::memory_order_acquire)
			|| sample.ref != s_ridden.load(std::memory_order_acquire)) return {};
		if (s_previousBusy.test_and_set(std::memory_order_acquire)) return {};
		auto previous = s_previous;
		s_previousBusy.clear(std::memory_order_release);
		return previous.state == HorseFall::kInAir && sample.state == HorseFall::kInAir
			&& HorseFall::SameStep(previous, sample, dt)
			&& HorseFall::Length(HorseFall::Sub(previous.position, sample.position)) < 0.5f
			? previous.flight : HorseFall::Flight{};
	}

	HorseFall::Sample BeforeMove(Actor* actor, bhkCharacterController* controller,
		float dt, NiVector3* delta)
	{
		if (!actor || actor->refID != s_ridden.load(std::memory_order_acquire)) return {};
		auto sample = Read(actor, controller);
		//the next movement job can run on another worker. a contended sample is
		//discarded; no worker waits and the lock never spans native Move.
		if (!s_previousBusy.test_and_set(std::memory_order_acquire)) {
			auto previous = s_previous;
			if (!sample.valid) s_previous = {};
			s_previousBusy.clear(std::memory_order_release);
			sample.continuous = HorseFall::SameStep(previous, sample, dt)
				&& HorseFall::Length(HorseFall::Sub(previous.position, sample.position)) < 0.5f;
			if (sample.continuous) sample.flight = previous.flight;
		}
		if (HorseFall::Air(sample) && delta) {
			//a rejected sample must not re-enable the grounded movement request.
			delta->x = delta->y = 0;
			if (sample.valid && std::isfinite(actor->rotation.z) && dt > 0 && dt <= 0.1f) {
				float x = sample.velocity.x * HavokBody::kMetresToGame;
				float y = sample.velocity.y * HavokBody::kMetresToGame;
				float ch = std::cos(actor->rotation.z), sh = std::sin(actor->rotation.z);
				delta->x = (x * ch - y * sh) * dt;
				delta->y = (x * sh + y * ch) * dt;
			}
		}
		return sample;
	}

	static bool Publish(const Event& event)
	{
		for (auto& slot : s_events) {
			unsigned empty = kEmpty;
			if (!slot.state.compare_exchange_strong(empty, kWriting, std::memory_order_acquire)) continue;
			slot.event = event;
			slot.state.store(kReady, std::memory_order_release);
			return true;
		}
		return false;
	}

	bool Ridden(unsigned refID)
	{
		return refID && refID == s_ridden.load(std::memory_order_acquire);
	}

	bool Strike(Actor* horse, HorseFall::Vector launch, bool knock)
	{
		if (!horse || !Ridden(horse->refID) || !horse->baseProcess || !HorseFall::Finite(launch)) return false;
		Event event;
		event.after = Read(horse, horse->baseProcess->GetCharacterController());
		if (event.after.ref != horse->refID) return false;
		event.before = event.after;
		event.before.velocity = {event.after.velocity.x + launch.x, event.after.velocity.y + launch.y,
			event.after.velocity.z + launch.z};
		event.restoredZ = event.after.velocity.z;
		event.impact.severity = knock ? HorseFall::kCrash : HorseFall::kStumble;
		event.impact.speed = HorseFall::Length(launch);
		event.impact.contact = true;
		return Publish(event);
	}

	void AfterMove(Actor* actor, bhkCharacterController* controller,
		const HorseFall::Sample& before, float dt, bool jump)
	{
		if (!before.valid) return;
		Event event;
		event.before = before;
		event.after = Read(actor, controller);
		if (!HorseFall::SameStep(before, event.after, dt)
			|| before.ref != s_ridden.load(std::memory_order_acquire)) {
			if (!s_previousBusy.test_and_set(std::memory_order_acquire)) {
				s_previous = {};
				s_previousBusy.clear(std::memory_order_release);
			}
			return;
		}
		event.after.flight = HorseFall::TrackFlight(before, event.after, dt);
		event.impact = HorseFall::Landing(before, event.after, dt);
		event.restoredZ = HorseFall::RestoredDescent(before, event.after, dt, jump);
		bool restored = event.restoredZ != event.after.velocity.z;
		if (restored) {
			SetWalkerVelocity(actor, event.after.velocity.x * event.after.velocityUnits,
				event.after.velocity.y * event.after.velocityUnits, event.restoredZ * event.after.velocityUnits);
		}
		if (!s_previousBusy.test_and_set(std::memory_order_acquire)) {
			s_previous = event.after;
			s_previous.velocity.z = event.restoredZ;
			if (event.after.state != HorseFall::kInAir) s_previous.flight = {};
			s_previousBusy.clear(std::memory_order_release);
		}
		if (restored || event.impact.speed > 0 || event.impact.landing
			|| (!before.flight.falling && event.after.flight.falling)
			|| HorseFall::Air(before) != HorseFall::Air(event.after)) Publish(event);
	}

	bool TakeEvent(Actor* horse, Event& event, unsigned& cursor)
	{
		while (cursor < kEventCapacity) {
			auto& slot = s_events[cursor++];
			if (slot.state.load(std::memory_order_acquire) != kReady) continue;
			Event next = slot.event;
			slot.state.store(kEmpty, std::memory_order_release);
			if (!horse || next.before.ref != horse->refID
				|| next.before.epoch != s_epoch.load(std::memory_order_acquire)
				|| !horse->baseProcess || next.after.controller != (std::uintptr_t)
					horse->baseProcess->GetCharacterController()
				|| next.after.cell != (std::uintptr_t)horse->parentCell) continue;
			HorseFall::Vector position{horse->position.x / HavokBody::kMetresToGame,
				horse->position.y / HavokBody::kMetresToGame, horse->position.z / HavokBody::kMetresToGame};
			if (!HorseFall::Finite(position)
				|| HorseFall::Length(HorseFall::Sub(position, next.after.position)) > 1.0f) continue;
			event = next;
			return true;
		}
		return false;
	}

	static Actor* Resolve(unsigned refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		return form && form->IsActor() && !((Actor*)form)->IsDeleted() ? (Actor*)form : nullptr;
	}

	bool BeginCrash(Actor* horse)
	{
		if (!s_ready || !horse || horse->GetDead() || horse->GetIsParalyzed()
			|| !horse->baseForm || !HorseAppearance::IsBase(horse->baseForm->refID)
			|| !horse->baseProcess || horse->baseProcess->processLevel != 0
			|| !horse->GetNiNode_v() || !horse->IsPushable()
			|| horse->baseProcess->GetKnockedState() || Holds(horse->refID)) return false;
		for (auto& entry : s_crashes) {
			if (entry.ref.load(std::memory_order_relaxed)) continue;
			entry.elapsed = entry.retry = 0;
			entry.state = 0;
			entry.ref.store(horse->refID, std::memory_order_relaxed);
			return true;
		}
		return false;
	}

	void Push(Actor* actor, HorseFall::Vector velocity, float side, float heading)
	{
		if (!actor || !actor->baseProcess || actor->GetDead() || !HorseFall::Finite(velocity)) return;
		velocity.x += std::cos(heading) * side;
		velocity.y -= std::sin(heading) * side;
		//no upward launch: the impact starts a fall or slide in the incoming direction.
		if (velocity.z > 0) velocity.z = 0;
		float speed = HorseFall::Length(velocity);
		if (speed < 0.1f) return;
		float force = actor->AdjustPushForce(speed < 24.0f ? speed : 24.0f);
		NiVector3 origin = actor->position;
		origin.x -= velocity.x / speed * 120.0f;
		origin.y -= velocity.y / speed * 120.0f;
		origin.z -= velocity.z / speed * 120.0f;
		actor->baseProcess->PushActorAway(actor, origin.x, origin.y, origin.z, force);
	}

	static bool DynamicThigh(NiNode* root, NiFixedString& name)
	{
		NiAVObject* node = root->GetObjectByName(&name);
		bhkNiCollisionObject* collision = node ? node->m_collisionObject : nullptr;
		auto* wrapper = collision && collision->worldObj ? collision->worldObj->GetRigidBody() : nullptr;
		auto* body = wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
		return body && body->pWorld && body->IsMobile()
			&& (body->layerType & 0x7F) == ContactFilter::kLayerDeadBiped;
	}

	static void RestoreRiddenPose(float dt)
	{
		Actor* horse = Resolve(s_ridden.load(std::memory_order_acquire));
		if (!horse || !horse->baseForm || !HorseAppearance::IsBase(horse->baseForm->refID)
			|| horse->lifeState != Actor::kLifeState_Restrained || horse->GetDead() || horse->GetIsParalyzed()
			|| !horse->baseProcess || horse->baseProcess->processLevel != 0 || horse->baseProcess->GetKnockedState()
			|| Holds(horse->refID) || HorseMount::HoldsDeathRagdoll(horse->refID)) {
			s_resumeTime = 0;
			return;
		}
		s_resumeTime -= dt;
		NiNode* root = horse->GetRefNiNode();
		static NiFixedString left = NiFixedString::Intern("Bip01 L Thigh");
		static NiFixedString right = NiFixedString::Intern("Bip01 R Thigh");
		if (!root || !DynamicThigh(root, left) || !DynamicThigh(root, right)) return;

		s_resumeTime = 0;
		Log("horse resume: restoring animation from dynamic ragdoll %08X", horse->refID);
		//living actor recovery at 0x8acca8 starts the blend at phase 1
		CdeclCall(0xC9BDF0, root, 1.0f);
	}

	void Update(float dt)
	{
		if (s_loading || !std::isfinite(dt) || dt <= 0) return;
		if (s_resumeTime > 0) RestoreRiddenPose(dt);
		for (auto& entry : s_crashes) {
			unsigned ref = entry.ref.load(std::memory_order_relaxed);
			if (!ref) continue;
			Actor* horse = Resolve(ref);
			if (!horse || horse->GetDead()) {
				entry.ref.store(0, std::memory_order_relaxed);
				continue;
			}
			if (!horse->baseProcess || horse->baseProcess->processLevel != 0 || !horse->GetNiNode_v()) continue;
			int state = horse->baseProcess->GetKnockedState();
			entry.elapsed += dt;
			if (state != entry.state) {
				Log("horse fall: %08X knock state %d -> %d after %.2fs", ref, entry.state, state, entry.elapsed);
				entry.state = state;
			}
			if (!state && entry.elapsed > 0.25f) {
				Log("horse fall: %08X recovered after %.2fs", ref, entry.elapsed);
				entry.ref.store(0, std::memory_order_relaxed);
			}
			else if (state == MiddleHighProcess::kState_KnockedDown
				&& entry.elapsed > 12.0f && (entry.retry -= dt) <= 0) {
				//the engine's no-get-up-clip fallback also resets blend collision and the
				//controller. it refuses to wake a paralysed or exhausted actor.
				entry.retry = 2.0f;
				horse->baseProcess->FinishKnockdown(horse);
				Log("horse fall: %08X requested native recovery", ref);
			}
		}
	}

	void OnWorldReset(bool loading)
	{
		SetRidden(0);
		for (unsigned i = 0; i < kCrashSlots; ++i) {
			s_preLoad[i] = loading ? s_crashes[i].ref.load(std::memory_order_relaxed) : 0;
			s_crashes[i].ref.store(0, std::memory_order_relaxed);
		}
		s_loading = loading;
		s_recordSeen = false;
	}
	void PrepareLoad()
	{
		for (auto& entry : s_crashes) entry.ref.store(0, std::memory_order_relaxed);
		s_recordSeen = false;
	}
	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord('HCRS', kCrashRecordVersion)) return;
		for (auto& entry : s_crashes) ser->WriteRecord32(entry.ref.load(std::memory_order_relaxed));
	}
	bool IsCrashRecord(unsigned version, unsigned length)
	{
		return version == kCrashRecordVersion && length == sizeof(unsigned) * kCrashSlots;
	}
	void LoadRecord(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (s_recordSeen || !IsCrashRecord(version, length)) return;
		s_recordSeen = true;
		for (auto& entry : s_crashes) {
			UInt32 ref = ser->ReadRecord32(), resolved = 0;
			entry.elapsed = entry.retry = 0;
			entry.state = 0;
			if (ref && ser->ResolveRefID(ref, &resolved)) {
				Actor* horse = Resolve(resolved);
				if (horse && horse->baseForm && HorseAppearance::IsBase(horse->baseForm->refID))
					entry.ref.store(resolved, std::memory_order_relaxed);
			}
		}
	}
	void OnPostLoad(bool succeeded)
	{
		if (!succeeded && s_loading)
			for (unsigned i = 0; i < kCrashSlots; ++i)
				s_crashes[i].ref.store(s_preLoad[i], std::memory_order_relaxed);
		s_loading = false;
		for (auto& ref : s_preLoad) ref = 0;
	}
	void ClearPersistent(bool loading)
	{
		if (loading) PrepareLoad();
		else OnWorldReset(false);
	}
}
