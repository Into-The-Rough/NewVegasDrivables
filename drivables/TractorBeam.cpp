#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameSound.h"
#include "nvse/GameEffects.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/SceneApi.h"
#include "drivables/HudApi.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/VehicleCombat.h"
#include "drivables/RideApi.h"
#include "drivables/RideControls.h"
#include "drivables/ConfigMenu.h"
#include "drivables/EngineUI.h"
#include "drivables/Log.h"
#include "audio/LoopApi.h"
#include "audio/CueApi.h"
#include "dynamics/ContactFilter.h"
#include "internal/RagdollSpring.h"
#include "drivables/TractorBeam.h"
#include "drivables/BeamStation.h"
#include <cmath>

namespace Drivables::TractorBeam
{
	constexpr unsigned kCapacity = 4;
	constexpr unsigned kMaxActors = 512;
	constexpr float kScanInterval = 0.2f;
	constexpr float kGrabSeconds = 1.5f;	//knockdown to a live ragdoll torso
	constexpr float kRiseSpeed = 150.0f;	//game units/s up the beam
	constexpr float kPullSpeed = 280.0f;
	constexpr float kPullSeconds = 1.5f;
	constexpr float kHangDepth = 110.0f;	//torso below the hull origin while carried
	constexpr float kInsideHeight = 60.0f;
	//havok gravity is 98.1 units/s2, two bones carry the whole ragdoll between them
	constexpr float kSpringAcceleration = 2500.0f;
	constexpr float kPelvisDrop = 45.0f;
	constexpr float kKnockForce = 3.0f;
	constexpr float kSlotSpread = 45.0f;
	constexpr float kFallSeconds = 8.0f;
	constexpr float kSafeDrop = 150.0f;
	constexpr float kDropDamagePerUnit = 0.35f;
	constexpr float kBeamGrowRate = 6.0f;
	constexpr float kBeamHidden = 0.001f;
	constexpr float kVanishSeconds = 1.2f;
	constexpr float kHoldFatigue = -40.0f;	//knocked out, the knock machine never queues the get-up
	constexpr float kHoldInterval = 0.5f;
	//FalloutNV.esm: AlienCritGlowFXShader while carried, effectAlienDisintegration as they go aboard
	constexpr UInt32 kGlowShader = 0x0005C6C4;
	constexpr UInt32 kVanishShader = 0x0005C6C0;
	//the first dynamic one carries the body, the pelvis below it keeps the hang upright
	static const char* const kTorsoBones[] = { "Bip01 Spine2", "Bip01 Spine1", "Bip01 Spine", "Bip01 Pelvis" };
	static const char* const kPelvis = "Bip01 Pelvis";
	static const char* const kBeamNode = "##TractorBeam";

	enum Phase : UInt8 { kFree, kGrabbing, kLifting, kPulling, kVanishing, kFalling };
	struct Entry
	{
		UInt32 actorID = 0, actorBase = 0;
		std::uintptr_t actorRoot = 0;
		Phase phase = kFree;
		float age = 0, hang = 0, liftZ = 0, slotX = 0, slotY = 0;
		float dropTop = 0, lastZ = 0, still = 0, holdTimer = 0;
		int state = -1;
		bool fell = false;
		bhkSerializable* spring = nullptr;
		bhkSerializable* pelvisSpring = nullptr;
	};
	static Entry s_entries[kCapacity];
	static UInt32 s_vehicleID = 0;
	static UInt32 s_generation = 0;
	static float s_scanTimer = 0;
	static float s_beamScale = kBeamHidden;
	static Sound s_beamLoop;
	static bool s_updating = false;
	static bool s_engaged = false;
	static bool s_refused = false;

	static Actor* ResolveActor(const Entry& e)
	{
		TESForm* form = LookupForm(e.actorID);
		if (!form || !form->IsActor()) return nullptr;
		auto actor = (Actor*)form;
		return !actor->IsDeleted() && !actor->GetDisabled() && actor->baseForm
			&& actor->baseForm->refID == e.actorBase && actor->parentCell
			&& (std::uintptr_t)actor->GetRefNiNode() == e.actorRoot ? actor : nullptr;
	}

	static hkpRigidBody* Bone(Actor* actor, const char* bone)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		auto node = root ? CdeclCall<NiAVObject*>(kAddr_GetObjectByName, root, bone) : nullptr;
		auto collision = node ? node->m_collisionObject : nullptr;
		auto wrapper = collision ? collision->worldObj : nullptr;
		auto body = wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
		return body && body->collisionType == 1 ? body : nullptr;
	}

	static bool Dynamic(hkpRigidBody* body);

	static hkpRigidBody* Torso(Actor* actor)
	{
		for (const char* bone : kTorsoBones) {
			hkpRigidBody* body = Bone(actor, bone);
			if (Dynamic(body)) return body;
		}
		return nullptr;
	}

	static bool Dynamic(hkpRigidBody* body)
	{
		return body && body->pWorld
			&& (body->layerType & 0x7F) == ContactFilter::kLayerDeadBiped
			&& !(body->filterFlags & hkpWorldObject::kFilterFlag_NoCollision)
			&& std::isfinite(body->motion.bodyMassInv) && body->motion.bodyMassInv > 0
			&& body->motion.type != hkpMotion::kMotionType_FixedRigid
			&& body->motion.type != hkpMotion::kMotionType_KeyframedRigid;
	}

	//knocked down, ragdolling, unconscious or going unconscious; get-up queued and getting up are not
	static bool Down(Actor* actor)
	{
		if (!actor || !actor->baseProcess) return false;
		SInt32 state = actor->baseProcess->GetKnockedState();
		return state >= MiddleHighProcess::kState_KnockedDown && state <= MiddleHighProcess::kState_Unknown4;
	}

	//0x920150 queues the get-up from a lying actor only while fatigue is not negative
	static void HoldDown(Entry& e, Actor* actor, float dt)
	{
		e.holdTimer -= dt;
		if (e.holdTimer > 0) return;
		e.holdTimer = kHoldInterval;
		float fatigue = actor->avOwner.GetActorValue(kAVCode_Fatigue);
		if (std::isfinite(fatigue) && fatigue > kHoldFatigue * 0.5f)
			actor->DamageActorValue(kAVCode_Fatigue, kHoldFatigue - fatigue, PlayerCharacter::GetSingleton());
	}

	static void Track(Entry& e, Actor* actor)
	{
		SInt32 state = actor && actor->baseProcess ? actor->baseProcess->GetKnockedState() : -1;
		if (state == e.state) return;
		Log("tractor beam: %08X knock state %d -> %d phase %u", e.actorID, e.state, state, e.phase);
		e.state = state;
	}

	static TESEffectShader* Shader(UInt32 formID)
	{
		TESForm* form = LookupForm(formID);
		return form && form->typeID == kFormType_TESEffectShader ? (TESEffectShader*)form : nullptr;
	}

	//the vehicle flames' native temp-effect route: construct, init, hand to the process lists
	static void PlayShader(Actor* actor, UInt32 formID, float duration)
	{
		TESEffectShader* shader = Shader(formID);
		if (!actor || !actor->parentCell || !actor->GetRefNiNode() || !shader) return;
		MagicShaderHitEffect* effect = Ni_Alloc<MagicShaderHitEffect>();
		if (!effect) return;
		effect = ThisCall<MagicShaderHitEffect*>(0x81F580, effect, actor, shader, duration);
		UInt32* vtable = *(UInt32**)effect;
		if (!((bool(__thiscall*)(MagicShaderHitEffect*))vtable[0xC4 / 4])(effect)) {
			((void(__thiscall*)(MagicShaderHitEffect*, bool))vtable[0])(effect, true);
			return;
		}
		ThisCall<void>(0x973FD0, ProcessManager::Get(), effect);
	}

	static void StopShader(UInt32 actorID, UInt32 formID)
	{
		TESForm* form = LookupForm(actorID);
		TESEffectShader* shader = Shader(formID);
		if (form && form->IsActor() && shader) ThisCall<void>(0x974A50, ProcessManager::Get(), form, shader);
	}

	static bool Finite(const hkVector4& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	static float TorsoZ(hkpRigidBody* body)
	{
		hkVector4 origin{ 0, 0, 0, 0 }, world;
		RagdollSpring::ToWorld(world, body, origin);
		return world.z * kGameUnitsPerHavok;
	}

	static void Drop(Entry& e, hkpRigidBody* torso, const char* why)
	{
		Log("tractor beam: drop %08X phase %u state %d lift %.0f (%s)", e.actorID, e.phase, e.state, e.liftZ, why);
		StopShader(e.actorID, kGlowShader);
		auto spring = e.spring, pelvis = e.pelvisSpring;
		e.spring = e.pelvisSpring = nullptr;
		RagdollSpring::Release(spring);
		RagdollSpring::Release(pelvis);
		if (!torso) { e = {}; return; }
		e.phase = kFalling;
		e.age = 0;
		e.still = 0;
		e.fell = false;
		e.dropTop = e.lastZ = TorsoZ(torso);
	}

	static void Clear(Entry& e, bool stopGlow = true)
	{
		auto spring = e.spring, pelvis = e.pelvisSpring;
		UInt32 id = e.actorID;
		bool glowing = stopGlow && (e.phase == kLifting || e.phase == kPulling);
		e = {};
		if (glowing) StopShader(id, kGlowShader);
		RagdollSpring::Release(spring);
		RagdollSpring::Release(pelvis);
	}

	//the vanilla horn and ready controls both default to r, the beam owns the key on this craft
	static bool Held(const VehicleSessionState& session)
	{
		return session.driving && session.cfg.tractorBeam && !session.aiDriving
			&& !session.transition.phase && !ConfigMenu::IsOpen() && !ConsoleIsOpen()
			&& RideControls::Held(RideControls::Action::Horn);
	}

	static bool Eligible(Actor* actor, PlayerCharacter* pc)
	{
		if (!actor || !pc || actor == pc || actor->IsDeleted() || actor->GetDisabled()
			|| !actor->parentCell || !actor->GetRefNiNode()) return false;
		if (actor->lifeState != Actor::kLifeState_Alive || !actor->baseProcess
			|| actor->baseProcess->processLevel != 0 || actor->GetIsGhost()
			|| actor->GetHasKnockedState()) return false;
		if (actor->isTeammate || actor->GetSitSleepState()) return false;
		TESActorBase* base = (TESActorBase*)actor->baseForm;
		if (base && (base->baseData.flags & (TESActorBaseData::kFlags_NoKnockdowns
			| TESActorBaseData::kFlags_NotPushable))) return false;
		return !IsLivingMountActor(actor) && !IsRegisteredVehicleActor(actor)
			&& !IsCombatSurrogate(actor->refID) && !IsAiSessionDriver(actor->refID)
			&& !SeatOccupancy::IsSeatedOccupant(actor->refID) && !RideVehicleForDriver(actor->refID);
	}

	static bool Essential(Actor* actor)
	{
		TESActorBase* base = actor ? (TESActorBase*)actor->baseForm : nullptr;
		return base && (base->baseData.flags & TESActorBaseData::kFlags_Essential);
	}

	static bool Tracked(UInt32 id)
	{
		for (const Entry& e : s_entries)
			if (e.phase != kFree && e.actorID == id) return true;
		return false;
	}

	static void Scan(TESObjectREFR* vehicle, PlayerCharacter* pc, const Config& config)
	{
		unsigned free = 0;
		for (const Entry& e : s_entries) if (e.phase == kFree) ++free;
		if (!free) return;
		UInt32 ids[kMaxActors];
		unsigned used = 0;
		//snapshot before attacked-by reactions or ragdoll callbacks can change the actor list
		if (ProcessManager* pm = ProcessManager::Get()) {
			unsigned walked = 0;
			for (auto n = pm->highActors.Head(); n && walked++ < kMaxActors && used < kMaxActors; n = n->next)
				if (n->data) ids[used++] = n->data->refID;
		}
		NiVector3 centre = vehicle->position;
		UInt32 generation = s_generation;
		for (unsigned i = 0; i < used && free; ++i) {
			TESForm* form = LookupForm(ids[i]);
			Actor* actor = form && form->IsActor() ? (Actor*)form : nullptr;
			if (!actor || Tracked(ids[i]) || !Eligible(actor, pc)) continue;
			TESObjectCELL* a = vehicle->parentCell;
			TESObjectCELL* b = actor->parentCell;
			if (!a || !b || (a != b && (!a->worldSpace || a->worldSpace != b->worldSpace))) continue;
			float depth = centre.z - actor->position.z;
			if (!std::isfinite(depth) || depth < -40.0f || depth > config.tractorBeamReach) continue;
			//the beam widens from the belly towards the ground
			float radius = config.tractorBeamRadius * (0.45f + 0.55f * depth / config.tractorBeamReach);
			float dx = actor->position.x - centre.x, dy = actor->position.y - centre.y;
			if (dx * dx + dy * dy > radius * radius) continue;
			Entry* slot = nullptr;
			unsigned index = 0;
			for (unsigned k = 0; k < kCapacity; ++k)
				if (s_entries[k].phase == kFree) { slot = &s_entries[k]; index = k; break; }
			if (!slot) return;
			NiNode* root = actor->GetRefNiNode();
			UInt32 id = ids[i], baseID = actor->baseForm->refID;
			//attacked-by owns aggression, faction and crime
			ThisCall<void>(0x8987F0, actor, pc, nullptr);
			if (generation != s_generation) return;
			form = LookupForm(id);
			actor = form && form->IsActor() ? (Actor*)form : nullptr;
			pc = PlayerCharacter::GetSingleton();
			if (!actor || !pc || !Eligible(actor, pc) || actor->GetRefNiNode() != root) continue;
			float force = actor->AdjustPushForce(kKnockForce);
			if (!std::isfinite(force) || force <= 0) continue;
			*slot = {};
			slot->actorID = id;
			slot->actorBase = baseID;
			slot->actorRoot = (std::uintptr_t)root;
			slot->phase = kGrabbing;
			slot->slotX = (index & 1 ? 1.0f : -1.0f) * kSlotSpread * (index < 2 ? 0.5f : 1.0f);
			slot->slotY = (index & 2 ? 1.0f : -1.0f) * kSlotSpread * 0.5f;
			--free;
			Log("tractor beam: grab %08X base %08X depth %.0f planar %.0f", id, baseID,
				depth, std::sqrt(dx * dx + dy * dy));
			//pushed up from under the feet, the knockdown hands the body to the ragdoll
			actor->baseProcess->PushActorAway(actor, actor->position.x, actor->position.y,
				actor->position.z - 100.0f, force);
			if (generation != s_generation) return;
			form = LookupForm(id);
			if (form && form->IsActor() && slot->actorID == id) HoldDown(*slot, (Actor*)form, kHoldInterval);
			if (generation != s_generation) return;
			pc = PlayerCharacter::GetSingleton();
			if (!pc) return;
		}
	}

	static void MoveSprings(Entry& e, hkpRigidBody* hull)
	{
		hkVector4 point{ e.slotX / kGameUnitsPerHavok, e.slotY / kGameUnitsPerHavok,
			e.liftZ / kGameUnitsPerHavok, 0 }, target;
		RagdollSpring::ToWorld(target, hull, point);
		if (Finite(target)) RagdollSpring::Move(e.spring, target);
		if (!e.pelvisSpring || !Dynamic(RagdollSpring::Body(e.pelvisSpring))) return;
		point.z -= kPelvisDrop / kGameUnitsPerHavok;
		RagdollSpring::ToWorld(target, hull, point);
		if (Finite(target)) RagdollSpring::Move(e.pelvisSpring, target);
	}

	static void Abduct(Entry& e, Actor* actor, const Config& config)
	{
		UInt32 id = e.actorID;
		StopShader(id, kGlowShader);
		e.phase = kVanishing;
		e.age = 0;
		PlayShader(actor, kVanishShader, kVanishSeconds + 1.0f);
		if (!SoundDisabled(config.sndAbduct)) PlayAttachedVehicleSound(config.sndAbduct, 0.9f);
		float health = actor->avOwner.GetActorValue(kAVCode_Health);
		Log("tractor beam: abduct %08X health %.0f", id, health);
		UInt32 generation = s_generation;
		if (ActorHitData* hit = actor->baseProcess ? actor->baseProcess->GetHitData() : nullptr)
			hit->projectile = nullptr;
		//a signed delta through the actor value slot, the engine resolves death and crime
		actor->DamageActorValue(kAVCode_Health, -(std::fabs(health) + 1000.0f), PlayerCharacter::GetSingleton());
		if (generation != s_generation) return;
	}

	static void Vanish(Entry& e, hkpRigidBody* hull, float dt)
	{
		e.age += dt;
		if (e.age < kVanishSeconds) {
			//death handlers may have pulled the 3d out of the world since the kill
			if (hull && e.spring && Dynamic(RagdollSpring::Body(e.spring))) MoveSprings(e, hull);
			return;
		}
		UInt32 id = e.actorID;
		Actor* actor = ResolveActor(e);
		Clear(e);
		if (actor && actor->GetDead() && !actor->GetDisabled()) ThisCall<void>(kAddr_RefrDisable, actor);
		Log("tractor beam: aboard %08X", id);
	}

	static void Fall(Entry& e, float dt)
	{
		Actor* actor = ResolveActor(e);
		hkpRigidBody* torso = actor ? Torso(actor) : nullptr;
		e.age += dt;
		if (!actor || !Dynamic(torso) || e.age > kFallSeconds) { e = {}; return; }
		float z = TorsoZ(torso);
		float vz = dt > 0 ? (z - e.lastZ) / dt : 0;
		e.lastZ = z;
		if (vz < -150.0f) e.fell = true;
		e.still = std::fabs(vz) < 30.0f ? e.still + dt : 0;
		if (!e.fell || e.still < 0.3f) return;
		float drop = e.dropTop - z;
		float damage = (drop - kSafeDrop) * kDropDamagePerUnit;
		UInt32 id = e.actorID;
		e = {};
		Log("tractor beam: landed %08X drop %.0f damage %.0f", id, drop, damage > 0 ? damage : 0);
		if (damage > 0 && !actor->GetDead()) {
			if (ActorHitData* hit = actor->baseProcess ? actor->baseProcess->GetHitData() : nullptr)
				hit->projectile = nullptr;
			actor->DamageActorValue(kAVCode_Health, -damage, PlayerCharacter::GetSingleton());
		}
	}

	static void Carry(Entry& e, hkpRigidBody* hull, bool held, const Config& config, float dt)
	{
		Actor* actor = ResolveActor(e);
		e.age += dt;
		if (!actor || actor->GetDead()) { Clear(e); return; }
		hkpRigidBody* torso = Torso(actor);
		Track(e, actor);
		if (!held) {
			Drop(e, Dynamic(torso) ? torso : nullptr, "released");
			return;
		}
		if (e.phase == kGrabbing) {
			if (!Down(actor) || !Dynamic(torso) || torso->pWorld != hull->pWorld) {
				if (e.age > kGrabSeconds) {
					Log("tractor beam: grab %08X lapsed state %d torso %u", e.actorID, e.state, Dynamic(torso) ? 1u : 0u);
					Clear(e);
				}
				return;
			}
			hkVector4 origin{ 0, 0, 0, 0 }, world, local;
			RagdollSpring::ToWorld(world, torso, origin);
			RagdollSpring::ToLocal(local, hull, world);
			if (!Finite(world) || !Finite(local)) { Clear(e); return; }
			UInt32 generation = s_generation;
			auto spring = RagdollSpring::Create(torso, origin, world, kSpringAcceleration);
			if (generation != s_generation) { RagdollSpring::Release(spring); return; }
			if (!spring) { Clear(e); return; }
			e.spring = spring;
			hkpRigidBody* pelvis = Bone(actor, kPelvis);
			if (pelvis != torso && Dynamic(pelvis) && pelvis->pWorld == hull->pWorld) {
				hkVector4 hip;
				RagdollSpring::ToWorld(hip, pelvis, origin);
				auto second = Finite(hip) ? RagdollSpring::Create(pelvis, origin, hip, kSpringAcceleration) : nullptr;
				if (generation != s_generation) { RagdollSpring::Release(second); return; }
				e.pelvisSpring = second;
			}
			e.liftZ = local.z * kGameUnitsPerHavok;
			e.phase = kLifting;
			e.age = e.hang = 0;
			PlayShader(actor, kGlowShader, 120.0f);
			return;
		}
		//a body that got up, left the world or swapped skeletons is let go
		if (!Down(actor) || !Dynamic(torso) || RagdollSpring::Body(e.spring) != torso) {
			Drop(e, Dynamic(torso) ? torso : nullptr, !Down(actor) ? "got up" : !Dynamic(torso) ? "torso not dynamic" : "body changed");
			return;
		}
		UInt32 generation = s_generation;
		HoldDown(e, actor, dt);
		if (generation != s_generation || ResolveActor(e) != actor) return;
		if (e.phase == kLifting) {
			e.liftZ += kRiseSpeed * dt;
			if (e.liftZ >= -kHangDepth) {
				e.liftZ = -kHangDepth;
				e.hang += dt;
				if (e.hang >= config.tractorBeamHang && !Essential(actor)) {
					e.phase = kPulling;
					e.age = 0;
				}
			}
		}
		else if (e.phase == kPulling) {
			e.liftZ += kPullSpeed * dt;
			if (e.liftZ > kInsideHeight) e.liftZ = kInsideHeight;
			hkVector4 origin{ 0, 0, 0, 0 }, world, local;
			RagdollSpring::ToWorld(world, torso, origin);
			RagdollSpring::ToLocal(local, hull, world);
			//the belly's collision stops the body short of the target, it is inside the beam mouth
			if (e.age > kPullSeconds || (Finite(local) && local.z * kGameUnitsPerHavok > -40.0f)) {
				Abduct(e, actor, config);
				return;
			}
		}
		MoveSprings(e, hull);
	}

	static void PresentBeam(TESObjectREFR* vehicle, bool held, const Config& config, float dt)
	{
		float goal = held ? 1.0f : kBeamHidden;
		float blend = kBeamGrowRate * dt;
		s_beamScale += (goal - s_beamScale) * (blend > 1.0f ? 1.0f : blend);
		if (!held && s_beamScale < 0.01f) s_beamScale = kBeamHidden;
		NiNode* root = vehicle ? vehicle->GetRefNiNode() : nullptr;
		auto node = root ? CdeclCall<NiAVObject*>(kAddr_GetObjectByName, root, kBeamNode) : nullptr;
		if (node && node->m_transformLocal.scale != s_beamScale) {
			node->m_transformLocal.scale = s_beamScale;
			UpdateSceneObject((UInt8*)node);
		}
		bool audible = held && !SoundDisabled(config.sndTractorBeam);
		if (audible && s_beamLoop.soundKey == 0xFFFFFFFF) StartLoopFile(&s_beamLoop, config.sndTractorBeam, 0);
		if (s_beamLoop.soundKey != 0xFFFFFFFF) {
			if (audible) SetLoopVolDb(s_beamLoop, 0.0f);
			else StopLoopHandle(s_beamLoop);
		}
	}

	void Update(float dt)
	{
		if (s_updating || !std::isfinite(dt) || dt <= 0) return;
		const VehicleSessionState& session = s_playerSession;
		bool active = session.driving && session.cfg.tractorBeam;
		if (!active && s_vehicleID) Release("ride left");
		bool busy = false;
		for (const Entry& e : s_entries) busy |= e.phase != kFree;
		if (!active && !busy) return;
		s_updating = true;
		//the beam opens only at a crawl and then holds the craft on station, a press at speed is refused
		bool wanted = active && Held(session);
		float speedMS = std::fabs(session.planarMotion.speed) / 70.0f;
		bool held = wanted && (s_engaged || speedMS <= session.cfg.tractorBeamMaxSpeed);
		if (wanted && !held && !s_refused) {
			Log("tractor beam: refused at %.1f m/s, limit %.1f", speedMS, session.cfg.tractorBeamMaxSpeed);
			CornerMessage("Too fast for the beam");
			if (!SoundDisabled(session.cfg.sndBoostSpent)) PlayAttachedVehicleSound(session.cfg.sndBoostSpent, 0.6f);
		}
		s_refused = wanted && !held;
		s_engaged = held;
		TESForm* form = active ? LookupForm(session.vehRefID) : nullptr;
		TESObjectREFR* vehicle = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		UInt8* wrapper = nullptr;
		NiAVObject* hullRoot = nullptr;
		hkpRigidBody* hull = vehicle && vehicle->parentCell
			? (hkpRigidBody*)HkResolveBody(vehicle, &wrapper, &hullRoot) : nullptr;
		if (vehicle) {
			if (s_vehicleID != vehicle->refID) {
				for (Entry& e : s_entries) if (e.phase != kFalling) Clear(e);
				s_vehicleID = vehicle->refID;
			}
			PresentBeam(vehicle, held, session.cfg, dt);
		}
		if (!hull) held = false;
		s_scanTimer -= dt;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (held && pc && s_scanTimer <= 0) {
			s_scanTimer = kScanInterval;
			Scan(vehicle, pc, session.cfg);
		}
		for (Entry& e : s_entries) {
			if (e.phase == kFree) continue;
			if (e.phase == kFalling) Fall(e, dt);
			else if (e.phase == kVanishing) Vanish(e, hull, dt);
			else if (hull) Carry(e, hull, held, session.cfg, dt);
			else Drop(e, nullptr, "hull lost");
		}
		//the view follows the first body on the beam up to the hull
		NiVector3 focus;
		bool focused = false;
		for (const Entry& e : s_entries) {
			if (e.phase != kLifting && e.phase != kPulling) continue;
			Actor* actor = ResolveActor(e);
			hkpRigidBody* torso = actor ? Torso(actor) : nullptr;
			if (!Dynamic(torso)) continue;
			hkVector4 origin{ 0, 0, 0, 0 }, world;
			RagdollSpring::ToWorld(world, torso, origin);
			if (!Finite(world)) continue;
			focus = { world.x * kGameUnitsPerHavok, world.y * kGameUnitsPerHavok, world.z * kGameUnitsPerHavok };
			focused = true;
			break;
		}
		BeamStation::Update(dt, held, vehicle, session.cfg, focused ? &focus : nullptr);
		s_updating = false;
	}

	void Release(const char* why)
	{
		unsigned dropped = 0;
		for (Entry& e : s_entries) {
			if (e.phase != kGrabbing && e.phase != kLifting && e.phase != kPulling) continue;
			Actor* actor = ResolveActor(e);
			hkpRigidBody* torso = actor ? Torso(actor) : nullptr;
			Drop(e, Dynamic(torso) ? torso : nullptr, why);
			++dropped;
		}
		if (s_beamLoop.soundKey != 0xFFFFFFFF) StopLoopHandle(s_beamLoop);
		s_beamScale = kBeamHidden;
		s_vehicleID = 0;
		s_engaged = s_refused = false;
		BeamStation::Release();
		if (dropped) Log("tractor beam: released %u (%s)", dropped, why);
	}

	void Reset()
	{
		++s_generation;
		//the engine drops its temp effects with the world, only the springs are ours to release
		for (Entry& e : s_entries) Clear(e, false);
		if (s_beamLoop.soundKey != 0xFFFFFFFF) StopLoopHandle(s_beamLoop);
		s_beamLoop = Sound();
		s_beamScale = kBeamHidden;
		s_vehicleID = 0;
		s_scanTimer = 0;
		s_engaged = s_refused = false;
		BeamStation::Reset();
	}
}
