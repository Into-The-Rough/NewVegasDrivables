#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/InboundSlow.h"
#include "drivables/RideApi.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "drivables/ShipWeapons.h"
#include "drivables/TankFlameStream.h"
#include "drivables/ThermalView.h"
#include "drivables/VehicleCombat.h"
#include "dynamics/MissileSteering.h"
#include "dynamics/MissilePrediction.h"
#include <mutex>
#include <atomic>
#include <limits>

namespace ShipWeapons
{
	using Drivables::LookupForm;
	constexpr float kTurnRate = MissilePrediction::kTurnRate;
	constexpr float kFlightLimit = 20.0f;
	constexpr float kSampleInterval = 0.75f;
	constexpr int kAimCenter = 1;
	constexpr UInt32 kBeamCount = 64;
	constexpr UInt32 kGetProjectileSpeed = 0x9669C0;
	//covers the authored airframe from ProjectileNode, including a projectile margin
	constexpr float kLaunchClearance = 1400.0f;

	struct Flight
	{
		Shot shot;
		UInt32 identity = 0, hullID = 0, sourceID = 0, weaponID = 0, baseID = 0, targetID = 0;
		UInt32 impactID = 0, explosionID = 0, targetIdentity = 0, steeringSteps = 0;
		UInt32 explosionChecks = 0;
		UInt32 launchContacts = 0;
		NiVector3 position{ 0, 0, 0 }, targetPosition{ 0, 0, 0 };
		MissilePrediction::State prediction;
		MissileSteering::Vector direction{ 0, 1, 0 };
		float age = 0, lifetime = 0, distance = 0, sample = 0, terminalAge = 0;
		float nearest = -1, targetHealth = -1, speed = 0, estimatedSeconds = 0;
		bool impacted = false, terminal = false, guidance = false, sourceChanged = false, estimateValid = false;
		bool payload = true;
		bool decoyRolled = false, decoyed = false;
	};

	struct DecoyState
	{
		UInt32 targetID = 0;
		NiVector3 position{ 0, 0, 0 };
		float remaining = 0, chance = 0;
	};
	static DecoyState s_decoy;
	constexpr float kDecoySink = 400.0f;	//game units per second the flare falls

	struct Capture
	{
		Capture* previous = nullptr;
		Shot shot;
		UInt32 sourceID = 0, attackerID = 0, weaponID = 0, targetID = 0, generation = 0;
		UInt32 hullIdentity = 0;
		float clearance = 0;
		float yaw = 0, pitch = 0;
		bool missile = false, claimed = false;
		LaunchOptions options;
	};

	struct Beam
	{
		UInt32 refID = 0, identity = 0, hullID = 0, hullIdentity = 0;
		UInt32 attackerID = 0, generation = 0, serial = 0;
		bool log = false;
	};
	using BeamImpactsFn = bool(__thiscall*)(Projectile*);
	static BeamImpactsFn s_beamImpacts = nullptr;
	static Beam s_beams[kBeamCount];
	static std::mutex s_beamMutex;
	static UInt32 s_beamNext = 0, s_beamGeneration = 0, s_beamSerial = 0;

	struct Observation
	{
		Shot shot;
		UInt32 identity = 0, hullID = 0, hullIdentity = 0;
		float clearance = 0;
		UInt32 checks = 0, launchContacts = 0, hitID = 0, material = 0;
		UInt32 explosionID = 0, explosionBaseID = 0;
		NiVector3 contact{ 0, 0, 0 }, explosion{ 0, 0, 0 };
		bool contactPending = false, explosionPending = false;
	};
	static Observation s_observations[kFlightCount];
	static std::mutex s_observationMutex;

	//the factory takes 36 matrix bytes on the stack, not a pointer or a nontrivial ni copy
	struct ExplosionRotation { float values[9]; };
	static_assert(sizeof(ExplosionRotation) == 0x24);
	static_assert(std::is_trivially_copyable_v<ExplosionRotation>);
	using CheckExplosionFn = void(__thiscall*)(Projectile*, float);
	using CreateExplosionFn = Explosion*(__cdecl*)(BGSExplosion*, TESObjectREFR*,
		TESObjectREFR*, TESObjectCELL*, float, float, float, ExplosionRotation);
	static CheckExplosionFn s_checkExplosion = nullptr;
	static CreateExplosionFn s_createExplosion = nullptr;
	static Flight s_flights[kFlightCount];
	static Capture* s_capture = nullptr;
	static thread_local UInt32 s_exploding = 0;
	static UInt32 s_serial = 0, s_generation = 0, s_thread = 0, s_active = 0;
	static UInt32 s_impactSource = 0;
	static UInt32 s_attributionLogs = 0;
	static bool s_spawnAvailable = false, s_contactAvailable = false, s_hooks = false;
	static std::atomic<UInt32> s_workerCheckThread{ 0 }, s_workerContactThread{ 0 }, s_workerCreateThread{ 0 };

	static bool Finite(const NiVector3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	static Actor* Target(UInt32 id)
	{
		TESForm* f = id ? LookupForm(id) : nullptr;
		return f && f->IsActor() && !((Actor*)f)->IsDeleted() ? (Actor*)f : nullptr;
	}

	static bool __fastcall BeamImpactsHook(Projectile* p, void*)
	{
		Beam beam;
		{
			std::lock_guard<std::mutex> lock(s_beamMutex);
			for (const Beam& entry : s_beams)
				if (entry.refID == p->refID && entry.identity == (UInt32)p) { beam = entry; break; }
		}
		if (!beam.refID || (UInt32)p->sourceRef != beam.hullIdentity) return s_beamImpacts(p);
		Actor* attacker = Target(beam.attackerID);
		if (!attacker) return s_beamImpacts(p);
		UInt32 attackerIdentity = (UInt32)attacker;
		p->sourceRef = attacker;
		bool result = s_beamImpacts(p);
		{
			std::lock_guard<std::mutex> lock(s_beamMutex);
			if (beam.generation != s_beamGeneration) return result;
			bool retained = false;
			for (const Beam& entry : s_beams)
				if (entry.serial == beam.serial) { retained = true; break; }
			if (!retained) return result;
		}
		//hit handlers can unload the world or replace refs; no pre-call pointer is reused
		TESForm* form = LookupForm(beam.refID);
		Projectile* current = form && form->typeID == kFormType_BeamProjectile
			&& (UInt32)form == beam.identity ? (Projectile*)form : nullptr;
		bool restored = false;
		if (current && (UInt32)current->sourceRef == attackerIdentity) {
			TESForm* hull = LookupForm(beam.hullID);
			current->sourceRef = hull && (UInt32)hull == beam.hullIdentity && hull->GetIsReference()
				? (TESObjectREFR*)hull : nullptr;
			restored = true;
		}
		if (result || !current || current->IsDeleted()) {
			std::lock_guard<std::mutex> lock(s_beamMutex);
			for (Beam& entry : s_beams)
				if (entry.serial == beam.serial && entry.generation == beam.generation)
					{ entry = Beam(); break; }
		}
		if (result && beam.log)
			Log("ship hit attribution: beam %08X hull %08X attacker %08X restored %u",
				beam.refID, beam.hullID, beam.attackerID, restored);
		return result;
	}

	static Actor* Target(const Flight& f)
	{
		Actor* target = Target(f.targetID);
		return target && (UInt32)target == f.targetIdentity ? target : nullptr;
	}

	static bool AimPoint(Actor* target, NiVector3& position)
	{
		if (!target || !target->parentCell || target->GetDisabled()
			|| target->GetDead() || !target->GetRefNiNode()) return false;
		//combatutilities uses actor height and posture instead of a fixed chest offset
		CdeclCall<NiVector3*>(0x9A8600, &position, target, kAimCenter);
		Drivables::AdjustExposedRiderAimPoint(target, position);
		return Finite(position);
	}

	static bool SameFlightSpace(Projectile* projectile, Actor* target)
	{
		//native getdistance rejects different interiors/worlds with the maximum float; sdk helper is not linked
		float distance = ThisCall<float>(0x5723B0, projectile, target, false, false);
		return std::isfinite(distance) && distance < (std::numeric_limits<float>::max)();
	}

	bool TargetPoint(UInt32 id, NiVector3& position)
	{
		return AimPoint(Target(id), position);
	}

	static Flight* Find(UInt32 serial)
	{
		if (serial) for (Flight& f : s_flights)
			if (f.shot.serial == serial) return &f;
		return nullptr;
	}

	static bool Matches(const Flight& f, Projectile* p)
	{
		return p && (UInt32)p == f.identity && p->refID == f.shot.refID
			&& p->typeID == kFormType_MissileProjectile
			&& p->baseForm && p->baseForm->refID == f.baseID
			//pre-explosion handlers can change source weapon on this same projectile
			&& p->lifeTime + 0.001f >= f.lifetime;
	}

	static Projectile* Resolve(const Flight& f)
	{
		TESForm* form = LookupForm(f.shot.refID);
		Projectile* p = form && form->typeID == kFormType_MissileProjectile
			? (Projectile*)form : nullptr;
		return Matches(f, p) ? p : nullptr;
	}

	UInt32 ImpactSerial(Projectile* p)
	{
		if (!p || p->typeID != kFormType_MissileProjectile) return 0;
		std::lock_guard<std::mutex> lock(s_observationMutex);
		for (const Observation& o : s_observations)
			if (o.shot.refID == p->refID && o.identity == (UInt32)p) return o.shot.serial;
		return 0;
	}

	bool IgnoreLaunchContact(UInt32 serial, Projectile* p, TESObjectREFR* hit)
	{
		if (!serial || !p || !hit || !std::isfinite(p->distTravelled) || p->distTravelled < 0) return false;
		std::lock_guard<std::mutex> lock(s_observationMutex);
		for (Observation& o : s_observations) {
			if (o.shot.serial != serial || o.shot.refID != p->refID || o.identity != (UInt32)p) continue;
			//sourceRef owns damage credit; the native contact result separates launch clearance
			if (o.hullID == hit->refID && o.hullIdentity == (UInt32)hit && p->distTravelled < o.clearance) {
				++o.launchContacts;
				return true;
			}
			break;
		}
		return false;
	}

	static void DrainObservations(Flight& f, bool retire = false)
	{
		Observation snapshot;
		{
			std::lock_guard<std::mutex> lock(s_observationMutex);
			Observation& o = s_observations[&f - s_flights];
			if (o.shot.serial == f.shot.serial) {
				snapshot = o;
				if (retire) o = Observation();
				else { o.checks = o.launchContacts = 0; o.contactPending = o.explosionPending = false; }
			}
		}
		f.explosionChecks += snapshot.checks;
		if (snapshot.launchContacts && !f.launchContacts)
			Log("missile launch clearance: shot %u proj %08X ignored-hull %08X distance-limit %.0f",
				f.shot.serial, f.shot.refID, f.hullID, snapshot.clearance);
		f.launchContacts += snapshot.launchContacts;
		if (snapshot.contactPending) {
			f.impacted = true;
			f.impactID = snapshot.hitID;
			f.position = snapshot.contact;
			TESForm* hit = snapshot.hitID ? LookupForm(snapshot.hitID) : nullptr;
			Log("missile contact: shot %u proj %08X accepted 1 hit %08X name %s material %u pos %.0f/%.0f/%.0f target %08X",
				f.shot.serial, f.shot.refID, snapshot.hitID, hit ? hit->GetName() : "world",
				snapshot.material, f.position.x, f.position.y, f.position.z, f.targetID);
			Drivables::MissileHullHit(snapshot.hitID, f.targetID);
		}
		if (snapshot.explosionPending) {
			f.explosionID = snapshot.explosionID;
			f.position = snapshot.explosion;
			Log("missile explosion: shot %u proj %08X created %u ref %08X base %08X pos %.0f/%.0f/%.0f target %08X",
				f.shot.serial, f.shot.refID, f.explosionID != 0, f.explosionID, snapshot.explosionBaseID,
				f.position.x, f.position.y, f.position.z, f.targetID);
			if (f.explosionID) { s_impactSource = f.hullID; ThermalView::NoteFire(0.35f); }
		}
	}

	static void Finish(Flight& f, const char* reason)
	{
		DrainObservations(f, true);
		Actor* target = Target(f);
		float health = target ? target->avOwner.GetActorValue(kAVCode_Health) : -1;
		int dead = target ? (target->GetDead() ? 1 : 0) : -1;
		Log("missile end: shot %u proj %08X reason %s impact %u hit %08X explosion %08X "
			"age %.2f life %.2f travelled %.0f pos %.0f/%.0f/%.0f target %08X hp %.1f->%.1f dead %d nearest %.0f steers %u checks %u "
			"worker-check %u worker-contact %u worker-create %u launch-contacts %u",
			f.shot.serial, f.shot.refID, reason, f.impacted ? 1u : 0, f.impactID, f.explosionID,
			f.age, f.lifetime, f.distance, f.position.x, f.position.y, f.position.z,
			f.targetID, f.targetHealth, health, dead, f.nearest, f.steeringSteps, f.explosionChecks,
			s_workerCheckThread.load(std::memory_order_relaxed), s_workerContactThread.load(std::memory_order_relaxed), s_workerCreateThread.load(std::memory_order_relaxed), f.launchContacts);
		if (target) Drivables::LogCombatActorState(target->refID, "missile-end");
		f = Flight{};
		--s_active;
	}

	void SetSpawnAvailable(bool available)
	{
		s_spawnAvailable = available;
	}

	void SetContactAvailable(bool available)
	{
		s_contactAvailable = available;
	}

	static Flight* SelectSlot(bool payload)
	{
		Flight* chosen = nullptr;
		for (Flight& f : s_flights) {
			if (!f.shot.serial) return &f;
			if (f.payload && !payload) continue;
			if (!chosen || (chosen->payload && !f.payload)
				|| (chosen->payload == f.payload && f.age > chosen->age)) chosen = &f;
		}
		return chosen;
	}

	Shot Fire(TESObjectREFR* source, Actor* attacker, TESObjectWEAP* weapon, const float* direction,
		bool missile, UInt32 targetID, const LaunchOptions& options)
	{
		if (!source || !weapon || weapon->typeID != kFormType_TESObjectWEAP
			|| !direction || GetCurrentThreadId() != s_thread) return {};
		if (options.overrideOrigin && (!std::isfinite(options.origin.x)
			|| !std::isfinite(options.origin.y) || !std::isfinite(options.origin.z))) return {};
		if (missile && !options.payload && !SelectSlot(false)) return {};
		MissileSteering::Vector aim{ direction[0], direction[1], direction[2] };
		if (!s_spawnAvailable || (missile && !s_contactAvailable) || !MissileSteering::Normalize(aim)) {
			Log("ship fire refused: spawn hook %u contact hook %u source %08X weapon %08X",
				s_spawnAvailable, s_contactAvailable, source->refID, weapon->refID);
			return {};
		}
		Capture capture;
		capture.previous = s_capture;
		capture.sourceID = source->refID;
		capture.hullIdentity = (UInt32)source;
		capture.clearance = std::isfinite(source->scale) && source->scale > 0
			? kLaunchClearance * source->scale : 0;
		capture.attackerID = attacker && attacker->IsActor() ? attacker->refID : 0;
		capture.weaponID = weapon->refID;
		capture.targetID = targetID;
		capture.generation = s_generation;
		capture.missile = missile;
		capture.options = options;
		//ship missiles fly at the fleet speed so their guidance can turn and the target can react
		if (missile && !(capture.options.speed > 0)) capture.options.speed = Drivables::ShipMissileSpeed();
		capture.yaw = std::atan2(aim.x, aim.y);
		capture.pitch = -std::asin(aim.z);
		if (missile) {
			capture.shot.serial = ++s_serial;
			if (!capture.shot.serial) capture.shot.serial = ++s_serial;
			Actor* target = Target(targetID);
			const char* name = target && target->baseForm ? target->baseForm->GetName() : nullptr;
			Log("missile request: shot %u source %08X attacker %08X weapon %08X target %08X name %s hp %.1f aim %.3f/%.3f/%.3f",
				capture.shot.serial, capture.sourceID, capture.attackerID, capture.weaponID, targetID,
				name ? name : "none", target ? target->avOwner.GetActorValue(kAVCode_Health) : -1,
				aim.x, aim.y, aim.z);
			Drivables::LogCombatActorState(targetID, "missile-request");
		}
		//a guided shot at the player slows the clock before the projectile exists, so its
		//first frame of flight is already slow
		if (missile && targetID == 0x14 && weapon->projectile) {
			Actor* target = Target(targetID);
			float speed = options.speed > 0 ? options.speed : weapon->projectile->speed;
			if (target && speed > 0) {
				float ox = options.overrideOrigin ? options.origin.x : source->position.x;
				float oy = options.overrideOrigin ? options.origin.y : source->position.y;
				float oz = options.overrideOrigin ? options.origin.z : source->position.z;
				float dx = target->position.x - ox, dy = target->position.y - oy, dz = target->position.z - oz;
				Drivables::InboundSlow::Launch(std::sqrt(dx * dx + dy * dy + dz * dz) / speed);
			}
		}
		s_capture = &capture;
		ThisCall(0x523150, weapon, source);
		s_capture = capture.previous;
		if (missile && !capture.shot.refID)
			Log("missile failed: shot %u reason %s", capture.shot.serial,
				capture.claimed ? "factory-returned-no-projectile" : "spawn-call-not-reached");
		return capture.shot;
	}

	void* BeginSpawn(TESObjectREFR* source, TESObjectWEAP* weapon,
		float& yaw, float& pitch, float& spreadYaw, float& spreadPitch,
		float& x, float& y, float& z, UInt32& node)
	{
		if (GetCurrentThreadId() != s_thread) return nullptr;
		Capture* capture = s_capture;
		if (!capture || capture->claimed || capture->generation != s_generation
			|| !source || !weapon || source->refID != capture->sourceID
			|| weapon->refID != capture->weaponID) return nullptr;
		capture->claimed = true;
		yaw = capture->yaw;
		pitch = capture->pitch;
		spreadYaw = spreadPitch = 0;
		if (capture->options.overrideOrigin) {
			x = capture->options.origin.x;
			y = capture->options.origin.y;
			z = capture->options.origin.z;
			node = 0;
		}
		return capture;
	}

	void EndSpawn(void* token, Projectile* p)
	{
		if (!p) return;
		//any native factory reuse retires our launch exception, including untracked rounds
		if (GetCurrentThreadId() == s_thread) {
			for (Flight& f : s_flights)
				if (f.shot.serial && f.shot.refID == p->refID) Finish(f, "reference-reused");
		}
		else {
			std::lock_guard<std::mutex> lock(s_observationMutex);
			for (Observation& o : s_observations)
				if (o.shot.refID == p->refID) o = Observation();
		}
		{
			std::lock_guard<std::mutex> lock(s_beamMutex);
			for (Beam& beam : s_beams) if (beam.refID == p->refID) beam = Beam();
		}
		Capture* capture = (Capture*)token;
		if (!capture || capture->generation != s_generation) return;
		capture->shot.refID = p->refID;
		if (capture->options.speed > 0) {
			//speedMult at +0xd0 is re-read by every movement step (0x9669c0)
			float native = float(ThisCall<double>(kGetProjectileSpeed, p));
			if (std::isfinite(native) && native > 0) p->speedMult *= capture->options.speed / native;
		}
		Actor* attacker = Target(capture->attackerID);
		++s_attributionLogs;
		bool log = capture->missile || s_attributionLogs <= 8 || s_attributionLogs % 100 == 0;
		bool deferred = false;
		//jip SetProjectileRefSource assigns this field; no sdk setter exists
		if (attacker && p->sourceRef && p->sourceRef->refID == capture->sourceID) {
			if (p->typeID == kFormType_FlameProjectile
				&& Drivables::TankFlameStream::Own(p, capture->sourceID, capture->attackerID))
				deferred = true;
			else if (p->typeID == kFormType_BeamProjectile && s_beamImpacts) {
				//beam updates follow sourceRef's muzzle, so only lend the actor to damage processing
				std::lock_guard<std::mutex> lock(s_beamMutex);
				if (!++s_beamSerial) ++s_beamSerial;
				s_beams[s_beamNext] = { p->refID, (UInt32)p, capture->sourceID,
					(UInt32)p->sourceRef, capture->attackerID, s_beamGeneration, s_beamSerial, log };
				s_beamNext = (s_beamNext + 1) % kBeamCount;
				deferred = true;
			}
			else p->sourceRef = attacker;
		}
		UInt32 actualSource = p->sourceRef ? p->sourceRef->refID : 0;
		if (log || (capture->attackerID && actualSource != capture->attackerID && !deferred))
			Log("ship attribution: %s hull %08X attacker %08X proj %08X source %08X deferred %u weapon %08X damage %.1f impacted %u",
				capture->missile ? "missile" : "gun", capture->sourceID, capture->attackerID,
				p->refID, actualSource, deferred, p->sourceWeap ? p->sourceWeap->refID : 0, p->hitDamage, p->hasImpacted);
		if (!capture->missile) return;
		BGSProjectile* base = p->baseForm && p->baseForm->typeID == kFormType_BGSProjectile
			? (BGSProjectile*)p->baseForm : nullptr;
		if (!base || p->typeID != kFormType_MissileProjectile || !p->sourceRef || !p->sourceWeap) {
			Log("missile unexpected: shot %u proj %08X type %u base %08X", capture->shot.serial,
				p->refID, p->typeID, p->baseForm ? p->baseForm->refID : 0);
			return;
		}
		Flight* slot = SelectSlot(capture->options.payload);
		if (!slot) return;
		if (slot->shot.serial) Finish(*slot, "tracking-capacity");
		Flight& f = *slot;
		++s_active;
		f.shot = capture->shot;
		f.identity = (UInt32)p;
		f.hullID = capture->sourceID;
		f.sourceID = p->sourceRef->refID;
		f.weaponID = p->sourceWeap->refID;
		f.baseID = base->refID;
		f.targetID = capture->targetID;
		f.payload = capture->options.payload;
		f.position = p->position;
		f.direction = MissileSteering::Direction(p->rotation.x, p->rotation.z);
		//native speed includes power interpolation and the runtime multiplier; no sdk equivalent
		f.speed = float(ThisCall<double>(kGetProjectileSpeed, p));
		f.lifetime = p->lifeTime;
		f.distance = p->distTravelled;
		f.impacted = p->hasImpacted != 0;
		Actor* target = Target(f.targetID);
		f.targetIdentity = (UInt32)target;
		f.targetHealth = target ? target->avOwner.GetActorValue(kAVCode_Health) : -1;
		f.guidance = s_hooks && !(base->projFlags & BGSProjectile::kFlags_Hitscan)
			&& base->explosion && AimPoint(target, f.targetPosition)
			&& p->parentCell && SameFlightSpace(p, target);
		if (f.guidance)
			MissilePrediction::Begin(f.prediction, { f.position.x, f.position.y, f.position.z },
				{ f.targetPosition.x, f.targetPosition.y, f.targetPosition.z }, f.speed);
		{
			std::lock_guard<std::mutex> lock(s_observationMutex);
			Observation& o = s_observations[slot - s_flights];
			o = Observation();
			o.shot = f.shot;
			o.identity = f.identity;
			o.hullID = f.hullID;
			o.hullIdentity = capture->hullIdentity;
			o.clearance = capture->clearance;
		}
		Log("missile launch: shot %u proj %08X base %08X flags %04X runtime %08X speed %.0f mult %.2f "
			"range %.0f explosion %08X pos %.0f/%.0f/%.0f pitch %.3f yaw %.3f target %08X guided %u impacted %u",
			f.shot.serial, p->refID, base->refID, base->projFlags, p->projFlags, base->speed, p->speedMult,
			base->range, base->explosion ? base->explosion->refID : 0, p->position.x, p->position.y, p->position.z,
			p->rotation.x, p->rotation.z, f.targetID, f.guidance, f.impacted);
		if (f.guidance)
			Log("missile guidance: shot %u phase %s native-speed %.0f loft %.0f", f.shot.serial,
				f.prediction.phase == MissilePrediction::Phase::Loft ? "loft" : "direct", f.speed, f.prediction.loftHeight);
	}

	void NoteImpact(UInt32 serial, UInt32 hitID, const NiVector3& position,
		UInt32 material, bool accepted)
	{
		if (!serial || !accepted) return;
		DWORD thread = GetCurrentThreadId();
		if (thread != s_thread && s_workerContactThread.load(std::memory_order_relaxed) != thread)
			s_workerContactThread.store(thread, std::memory_order_relaxed);
		std::lock_guard<std::mutex> lock(s_observationMutex);
		for (Observation& o : s_observations) if (o.shot.serial == serial) {
			o.hitID = hitID;
			o.contact = position;
			o.material = material;
			o.contactPending = true;
			break;
		}
	}

	static void Guide(Flight& f, Projectile* p, float dt)
	{
		f.estimateValid = false;
		if (!f.guidance || !std::isfinite(dt) || dt <= 0) return;
		NiVector3 target;
		Actor* actor = Target(f);
		if (!AimPoint(actor, target) || !p->parentCell || !SameFlightSpace(p, actor)) {
			f.guidance = false;
			Log("missile guidance lost: shot %u target %08X reason unavailable", f.shot.serial, f.targetID);
			return;
		}
		//a flare in the air takes some of the missiles aimed at its owner, decided once per flare
		if (s_decoy.remaining > 0 && s_decoy.targetID == f.targetID) {
			if (!f.decoyRolled) {
				f.decoyRolled = true;
				f.decoyed = (std::rand() / (RAND_MAX + 1.0f)) < s_decoy.chance;
				Log("missile decoy: shot %u %s", f.shot.serial, f.decoyed ? "seduced" : "held its lock");
			}
			if (f.decoyed) target = s_decoy.position;
		}
		MissilePrediction::Phase phase = f.prediction.phase;
		if (!MissilePrediction::Sample(f.prediction, { target.x, target.y, target.z }, dt)) {
			f.guidance = false;
			Log("missile guidance lost: shot %u target %08X reason teleported", f.shot.serial, f.targetID);
			return;
		}
		f.targetPosition = target;
		MissileSteering::Vector position{ p->position.x, p->position.y, p->position.z };
		float distance = MissilePrediction::Length(MissilePrediction::Sub({ target.x, target.y, target.z }, position));
		if (f.nearest < 0 || distance < f.nearest) f.nearest = distance;
		MissilePrediction::Solution solution;
		if (!MissilePrediction::Solve(f.prediction, position, { target.x, target.y, target.z }, f.speed, solution)) return;
		f.estimatedSeconds = solution.seconds;
		f.estimateValid = solution.estimateValid;
		if (phase != f.prediction.phase)
			Log("missile guidance: shot %u phase terminal range %.0f tti %.2f lead %.2f target-velocity %.0f/%.0f/%.0f",
				f.shot.serial, distance, f.estimateValid ? f.estimatedSeconds : -1, solution.leadSeconds,
				f.prediction.velocity.x, f.prediction.velocity.y, f.prediction.velocity.z);
		MissileSteering::Vector direction;
		if (!MissileSteering::Turn(MissileSteering::Direction(p->rotation.x, p->rotation.z),
			MissilePrediction::Sub(solution.aim, position), kTurnRate * (dt > 0.1f ? 0.1f : dt), direction)) return;
		float pitch = -std::asin(direction.z < -1 ? -1 : direction.z > 1 ? 1 : direction.z);
		float yaw = std::atan2(direction.x, direction.y);
		//nvse SetAngle resets 3d collision; native missile movement only needs ref angles
		ThisCall(0x575700, p, pitch, 0.0f, yaw);
		//native projectile refresh copies the new angles to its model without a collision reset
		ThisCall(0x9BF470, p, true, false);
		f.direction = direction;
		++f.steeringSteps;
	}

	static UInt32 __fastcall BeginCheckExplosion(Projectile* p)
	{
		DWORD thread = GetCurrentThreadId();
		if (thread != s_thread && s_workerCheckThread.load(std::memory_order_relaxed) != thread)
			s_workerCheckThread.store(thread, std::memory_order_relaxed);
		UInt32 serial = ImpactSerial(p), previous = s_exploding;
		if (serial) {
			std::lock_guard<std::mutex> lock(s_observationMutex);
			for (Observation& o : s_observations)
				if (o.shot.serial == serial) { ++o.checks; break; }
		}
		s_exploding = serial;
		return previous;
	}

	static void __fastcall EndCheckExplosion(UInt32 previous)
	{
		s_exploding = previous;
	}

	//a call-site hook inside CheckExplosion can return with esi/edi wrong, so nothing survives the call in a register
	static void __declspec(naked) CheckExplosionHook()
	{
		__asm {
			push ecx
			call BeginCheckExplosion
			push eax
			mov ecx, [esp + 4]
			push dword ptr [esp + 12]
			call s_checkExplosion
			pop ecx
			call EndCheckExplosion
			add esp, 4
			ret 4
		}
	}

	static Explosion* __cdecl CreateExplosionHook(BGSExplosion* base, TESObjectREFR* source,
		TESObjectREFR* bound, TESObjectCELL* cell, float x, float y, float z, ExplosionRotation rotation)
	{
		DWORD thread = GetCurrentThreadId();
		if (thread != s_thread && s_workerCreateThread.load(std::memory_order_relaxed) != thread)
			s_workerCreateThread.store(thread, std::memory_order_relaxed);
		UInt32 serial = s_exploding;
		UInt32 baseID = base ? base->refID : 0;
		//nested factories on this worker cannot inherit the outer rocket's observation
		s_exploding = 0;
		Explosion* result = s_createExplosion(base, source, bound, cell, x, y, z, rotation);
		s_exploding = serial;
		if (serial) {
			std::lock_guard<std::mutex> lock(s_observationMutex);
			for (Observation& o : s_observations) if (o.shot.serial == serial) {
				o.explosionID = result ? result->refID : 0;
				o.explosionBaseID = baseID;
				o.explosion = NiVector3(x, y, z);
				o.explosionPending = true;
				break;
			}
		}
		return result;
	}

	bool Position(Shot shot, NiVector3& position)
	{
		Flight* f = Find(shot.serial);
		if (!f || f->shot.refID != shot.refID || f->terminal || f->explosionID || f->impacted) return false;
		Projectile* p = Resolve(*f);
		if (!p || p->hasImpacted) return false;
		position = p->position;
		return Finite(position);
	}

	bool Telemetry(UInt32 sourceID, FlightTelemetry& result, Shot selected)
	{
		result = FlightTelemetry{};
		if (!sourceID || GetCurrentThreadId() != s_thread || (!selected.refID != !selected.serial)) return false;
		Flight* chosen = nullptr;
		for (Flight& f : s_flights) {
			if (!f.shot.serial || f.hullID != sourceID || !f.payload) continue;
			if (selected.serial) {
				if (f.shot.serial == selected.serial && f.shot.refID == selected.refID) { chosen = &f; break; }
			}
			else if (!f.terminal && !f.impacted && !f.explosionID && (!chosen || f.age > chosen->age)) chosen = &f;
		}
		if (!chosen || !Finite(chosen->position) || !MissilePrediction::Finite(chosen->direction)) return false;
		const Flight& f = *chosen;
		result.shot = f.shot;
		result.sourceID = f.hullID;
		result.targetID = f.targetID;
		result.position = { f.position.x, f.position.y, f.position.z };
		result.direction = { f.direction.x, f.direction.y, f.direction.z };
		result.target = { f.targetPosition.x, f.targetPosition.y, f.targetPosition.z };
		result.active = !f.terminal && !f.impacted && !f.explosionID;
		result.guided = result.active && f.guidance;
		result.lofted = result.guided && f.prediction.phase == MissilePrediction::Phase::Loft;
		result.estimateValid = result.guided && f.estimateValid;
		result.estimatedSeconds = result.estimateValid ? f.estimatedSeconds : 0;
		result.impacted = f.impacted || f.explosionID != 0;
		return true;
	}

	bool TakeImpactCue(UInt32 sourceID)
	{
		bool cue = sourceID && s_impactSource == sourceID;
		s_impactSource = 0;
		return cue;
	}

	bool Inbound(UInt32 targetID, NiVector3* position, float* seconds)
	{
		if (!targetID) return false;
		const Flight* best = nullptr;
		for (const Flight& f : s_flights) {
			if (!f.shot.serial || f.targetID != targetID || !f.guidance || f.decoyed
				|| f.terminal || f.impacted || f.explosionID) continue;
			if (!best || (f.estimateValid && (!best->estimateValid || f.estimatedSeconds < best->estimatedSeconds))) best = &f;
		}
		if (!best) return false;
		if (position) *position = best->position;
		if (seconds) *seconds = best->estimateValid ? best->estimatedSeconds : 0;
		return true;
	}

	bool FlareAbsorbs(const NiVector3& blast, UInt32 hullID)
	{
		if (!(s_decoy.remaining > 0) || !hullID) return false;
		UInt32 ride = s_decoy.targetID == 0x14 ? Drivables::GetPlayerVehicle() : Drivables::RideVehicleForDriver(s_decoy.targetID);
		if (!ride || ride != hullID) return false;
		TESForm* form = LookupForm(hullID);
		if (!form || form->typeID != kFormType_TESObjectREFR) return false;
		const NiVector3& hull = ((TESObjectREFR*)form)->position;
		float fx = blast.x - s_decoy.position.x, fy = blast.y - s_decoy.position.y, fz = blast.z - s_decoy.position.z;
		float hx = blast.x - hull.x, hy = blast.y - hull.y, hz = blast.z - hull.z;
		return fx * fx + fy * fy + fz * fz < hx * hx + hy * hy + hz * hz;
	}

	void Decoy(UInt32 targetID, const NiVector3& position, float seconds, float chance)
	{
		s_decoy.targetID = targetID;
		s_decoy.position = position;
		s_decoy.remaining = seconds;
		s_decoy.chance = chance < 0 ? 0 : chance > 1 ? 1 : chance;
		for (Flight& f : s_flights)
			if (f.targetID == targetID) f.decoyRolled = false;
	}

	void Update(float dt)
	{
		if (s_decoy.remaining > 0 && std::isfinite(dt) && dt > 0) {
			s_decoy.remaining -= dt;
			s_decoy.position.z -= kDecoySink * dt;
		}
		if (!s_active || !std::isfinite(dt) || dt <= 0) return;
		for (Flight& f : s_flights) {
			if (!f.shot.serial) continue;
			f.age += dt;
			Projectile* p = Resolve(f);
			if (p) {
				float moved = MissilePrediction::Length({ p->position.x - f.position.x,
					p->position.y - f.position.y, p->position.z - f.position.z });
				if (!std::isfinite(moved) || moved > (std::max)(2000.0f, f.speed * dt * 3 + 500)) {
					Finish(f, "projectile-discontinuity");
					continue;
				}
				f.position = p->position;
				f.direction = MissileSteering::Direction(p->rotation.x, p->rotation.z);
				f.speed = float(ThisCall<double>(kGetProjectileSpeed, p));
				f.lifetime = p->lifeTime;
				f.distance = p->distTravelled;
			}
			DrainObservations(f);
			if (!p || f.impacted || f.explosionID || p->hasImpacted || p->IsDeleted() || p->GetDisabled()) {
				if (!f.terminal)
					Log("missile terminal: shot %u proj %08X resolved %u native-impact %u deleted %u disabled %u flags %08X weapon %08X",
						f.shot.serial, f.shot.refID, p != nullptr, p ? p->hasImpacted : 0,
						p ? p->IsDeleted() : 0, p ? p->GetDisabled() : 0, p ? p->projFlags : 0,
						p && p->sourceWeap ? p->sourceWeap->refID : 0);
				f.terminal = true;
				f.terminalAge += dt;
				if (f.terminalAge >= 0.3f)
					Finish(f, f.explosionID ? "exploded" : f.impacted ? "ended-after-contact" : "removed-without-recorded-impact");
				continue;
			}
			if (f.age > kFlightLimit) { Finish(f, "tracking-timeout"); continue; }
			UInt32 sourceID = p->sourceRef ? p->sourceRef->refID : 0;
			UInt32 weaponID = p->sourceWeap ? p->sourceWeap->refID : 0;
			if (!f.sourceChanged && (sourceID != f.sourceID || weaponID != f.weaponID)) {
				f.sourceChanged = true;
				Log("missile source changed: shot %u source %08X->%08X weapon %08X->%08X",
					f.shot.serial, f.sourceID, sourceID, f.weaponID, weaponID);
			}
			Guide(f, p, dt);
			f.sample += dt;
			if (f.sample >= kSampleInterval) {
				f.sample = 0;
				Log("missile flight: shot %u proj %08X age %.2f life %.2f travelled %.0f pos %.0f/%.0f/%.0f target %08X guided %u nearest %.0f steers %u tti %.2f loft %u target-velocity %.0f/%.0f/%.0f",
					f.shot.serial, f.shot.refID, f.age, f.lifetime, f.distance, f.position.x, f.position.y,
						f.position.z, f.targetID, f.guidance, f.nearest, f.steeringSteps,
						f.estimateValid ? f.estimatedSeconds : -1, f.prediction.phase == MissilePrediction::Phase::Loft,
						f.prediction.velocity.x, f.prediction.velocity.y, f.prediction.velocity.z);
			}
		}
	}

	void Reset(const char* reason)
	{
		++s_generation;
		for (Flight& f : s_flights) if (f.shot.serial) Finish(f, reason);
		s_impactSource = 0;
		s_attributionLogs = 0;
		{
			std::lock_guard<std::mutex> lock(s_beamMutex);
			++s_beamGeneration;
			for (Beam& beam : s_beams) beam = Beam();
			s_beamNext = 0;
		}
	}

	void InitHooks()
	{
		s_thread = GetCurrentThreadId();
		static CallDetour check, create;
		if (!s_beamImpacts) {
			constexpr UInt32 kBeamImpactSlot = 0x108C6D8;
			s_beamImpacts = (BeamImpactsFn)*(UInt32*)kBeamImpactSlot;
			SafeWrite32(kBeamImpactSlot, (UInt32)BeamImpactsHook);
			Log("ship beam attribution installed (chained %08X)", (UInt32)s_beamImpacts);
		}
		if (s_hooks) return;
		constexpr UInt32 kCheckSite = 0x9B87AE, kCreateSite = 0x9C3653;
		if (*(UInt8*)kCheckSite != 0xE8 || *(UInt8*)kCreateSite != 0xE8) {
			Log("missile hooks unavailable: explosion call sites changed");
			return;
		}
		if (!check.ReplaceCall(kCheckSite, (UInt32)CheckExplosionHook)) return;
		s_checkExplosion = (CheckExplosionFn)check.GetOverwrittenAddr();
		if (!create.ReplaceCall(kCreateSite, (UInt32)CreateExplosionHook)) {
			WriteRelCall(kCheckSite, check.GetOverwrittenAddr());
			Log("missile hooks unavailable: explosion factory changed, rolled back");
			return;
		}
		s_createExplosion = (CreateExplosionFn)create.GetOverwrittenAddr();
		s_hooks = true;
		Log("missile hooks installed: check %08X create %08X slots %u turn %.0fdeg/s",
			(UInt32)s_checkExplosion, (UInt32)s_createExplosion, kFlightCount, kTurnRate * 57.29578f);
	}
}
