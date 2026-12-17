#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/PluginAPI.h"
#include "nvse/GameExtraData.h"
#include "src/CowboyLassoIdentity.h"
#include "internal/netimmerse.h"
#include "audio/ContextActionAudio.h"
#include "BootAccess.h"
#include "BootBed.h"
#include "Boots.h"
#include "Config.h"
#include "CowboyLasso.h"
#include "CowboyLassoAccess.h"
#include "EngineUI.h"
#include "HorseCareAccess.h"
#include "HorsePetting.h"
#include "HudApi.h"
#include "Hints.h"
#include "RideControls.h"
#include "Log.h"
#include "OneBody.h"
#include "PlayerSeat.h"
#include "Racing.h"
#include "ReferenceMoveApi.h"
#include "ReferenceLifetimeApi.h"
#include "SceneApi.h"
#include "SeatedCorpse.h"
#include "VehicleGarage.h"
#include "VehicleReference.h"
#include "VehicleInteraction.h"
#include "VehicleInteractionAccess.h"
#include "VehicleProfiles.h"
#include "VehicleServiceRuntime.h"
#include <atomic>
#include <cstdint>
#include <cmath>

namespace Drivables::BootAccess {
	constexpr unsigned kBodies = 32;
	//units from the bed a body let go of counts as dropped in, a body lies before it is fetched back, and the player
	//stands to use the boot
	constexpr float kDropReach = 95, kStray = 320, kStand = 200;
	//seconds a body is drawn out behind the tail, and a lifted lid stands before its storage opens
	constexpr float kOutSeconds = .9f, kStorageDelay = .45f, kStorageGiveUp = 2;
	constexpr UInt32 kFetchInterval = 2000;
	//units under the bed the ground lies behind the tail
	constexpr float kGround = 40;

	struct Body {
		UInt32 vehicle = 0, corpse = 0, fetched = 0;
		float out = 0;
		bool laid = false;
		UInt32 base = 0;
		bool stored = false, addedPersistence = false;
	};

	struct Deferred {
		enum : UInt32 { EnableBody = 1, Unpin = 2, Pending = 8, Dead = 16 };
		UInt32 id = 0, base = 0, flags = 0;
		std::uintptr_t instance = 0;
	};

	constexpr unsigned kDeferred = kBodies * 2;
	static Deferred s_deferred[kDeferred];
	static Body s_bodies[kBodies];
	constexpr UInt32 kSetRefPersists = 0x565480;
	static UInt32 s_carried = 0, s_storage = 0;
	static float s_storageAge = 0, s_storedCheck = 0;
	static std::atomic<UInt32> s_takeOut{0};
	static bool s_grabHeld = false;

	static TESObjectREFR* Hull(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		auto ref = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() && !ref->GetDisabled() && OneBody::IsHull(id) ? ref : nullptr;
	}

	static Actor* Character(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		auto actor = form && form->typeID == kFormType_Character ? (Actor*)form : nullptr;
		return actor && !actor->IsDeleted() ? actor : nullptr;
	}

	static Actor* Corpse(UInt32 id, bool stored = false)
	{
		auto* actor = Character(id);
		return actor && (stored || !actor->GetDisabled()) && actor->GetDead() ? actor : nullptr;
	}

	static Body* BodyIn(UInt32 vehicle)
	{
		for (Body& body : s_bodies)
			if (vehicle && body.vehicle == vehicle) return &body;
		return nullptr;
	}

	static Body* BodyOf(UInt32 corpse)
	{
		for (Body& body : s_bodies)
			if (corpse && body.corpse == corpse) return &body;
		return nullptr;
	}

	UInt32 Contents(UInt32 vehicle)
	{
		auto* body = BodyIn(vehicle);
		if (body) return CaptiveIdentity::Matches(Corpse(body->corpse, true), body->base) ? body->corpse : 0;
		UInt32 id = CowboyLasso::BootCaptive(vehicle);
		return id && CowboyLasso::BootActor(vehicle, false) ? id : 0;
	}

	bool Occupied(UInt32 vehicle) { return Contents(vehicle) != 0; }

	bool Holding(UInt32 actorID) { return BodyOf(actorID) != nullptr; }

	bool Pending(UInt32 vehicle)
	{
		auto* body = BodyIn(vehicle);
		return (body ? body->stored : CowboyLasso::BootStored(vehicle)) && Hull(vehicle);
	}

	static void Defer(UInt32 id, UInt32 base, UInt32 flags, Actor* actor)
	{
		Deferred* free = nullptr;
		for (auto& d : s_deferred) {
			if (d.id == id) {
				if (d.base == base) d.flags |= flags;
				return;
			}
			if (!d.id && !free) free = &d;
		}
		if (free) *free = {id, base, flags | Deferred::Pending, (std::uintptr_t)actor};
		else Log("boot: cleanup queue full for %08X", id);
	}

	static void ReleasePersistence(const VehicleReference& cargo)
	{
		auto* ref = cargo.Get();
		if (!ref || !ref->IsPersistent() || SaveLoadWindowOpen()) return;
		//setrefpersists(false) removes the persistent cell without assigning an unloaded actor to a grid cell
		if (ref->IsActor() && (!ref->parentCell || !ref->parentCell->IsAttached())) {
			auto* actor = static_cast<Actor*>(ref);
			Defer(cargo.id, CaptiveIdentity::Base(actor), Deferred::Unpin | (actor->GetDead() ? Deferred::Dead : 0), actor);
			return;
		}
		ThisCall<void>(kSetRefPersists, ref, false);
	}

	bool Pin(Actor* actor)
	{
		if (!actor || SaveLoadWindowOpen()) return false;
		if (actor->IsPersistent()) {
			for (auto& d : s_deferred) {
				if (d.id != actor->refID || !(d.flags & Deferred::Unpin) || (d.instance && d.instance != (std::uintptr_t)actor)
					|| actor->GetDead() != ((d.flags & Deferred::Dead) != 0) || !CaptiveIdentity::Matches(actor, d.base)) continue;
				d = {};
				return true;
			}
			return false;
		}
		VehicleReference cargo(actor);
		ThisCall<void>(kSetRefPersists, actor, true);
		return cargo.Get() && actor->IsPersistent();
	}

	void Unpin(Actor* actor) { ReleasePersistence(VehicleReference(actor)); }

	static void Clear(Body& body, const char* why)
	{
		Log("boot: body %08X leaves the boot of %08X, %s", body.corpse, body.vehicle, why);
		UInt32 corpse = body.corpse;
		if ((body.stored || body.addedPersistence) && !LookupForm(corpse)) {
			UInt32 flags = Deferred::Dead;
			if (body.stored) flags |= Deferred::EnableBody;
			if (body.addedPersistence) flags |= Deferred::Unpin;
			Defer(corpse, body.base, flags, nullptr);
		}
		auto* actor = body.addedPersistence ? Character(corpse) : nullptr;
		VehicleReference cargo(CaptiveIdentity::Matches(actor, body.base) ? actor : nullptr);
		body = Body();
		SeatedCorpse::Release(corpse, why);
		if (cargo.id) ReleasePersistence(cargo);
	}

	static float Distance(const NiVector3& a, const NiVector3& b);

	constexpr UInt32 kEnable = 0x573F40;
	static UInt32 s_scrapping = 0;

	bool Scrapping(UInt32 vehicle) { return vehicle && s_scrapping == vehicle; }

	static Actor* Content(UInt32 vehicle)
	{
		auto* body = BodyIn(vehicle);
		if (!body) return CowboyLasso::BootActor(vehicle, false);
		auto* actor = Corpse(body->corpse, true);
		return CaptiveIdentity::Matches(actor, body->base) ? actor : nullptr;
	}

	static void CheckStored(Body& body);

	static bool CheckCargo(UInt32 vehicle)
	{
		if (SaveLoadWindowOpen()) return false;
		UInt32 world = SpawnedActorWorld();
		if (auto* body = BodyIn(vehicle)) {
			if (body->stored) CheckStored(*body);
			else if (!Content(vehicle)) Clear(*body, "gone");
			if (world != SpawnedActorWorld() || (BodyIn(vehicle) && !Content(vehicle))) return false;
		}
		UInt32 id = CowboyLasso::BootCaptive(vehicle);
		if (id && !CowboyLasso::BootActor(vehicle, false)) CowboyLasso::Forget(id);
		return world == SpawnedActorWorld() && !SaveLoadWindowOpen();
	}

	bool Store(UInt32 vehicle)
	{
		if (!CheckCargo(vehicle)) return false;
		if (!Occupied(vehicle)) return true;
		Actor* actor = Content(vehicle);
		if (!actor || actor == PlayerCharacter::GetSingleton() || SaveLoadWindowOpen()) return false;
		VehicleReference cargo(actor);
		if (auto* body = BodyIn(vehicle)) {
			if (body->out > 0 || CowboyLasso::BootCaptive(vehicle)) return false;
			body->laid = false;
			SeatedCorpse::Release(cargo.id, "sent to garage");
		} else if (!CowboyLasso::BootActor(vehicle, true)) return false;
		if (!cargo.Get() || Content(vehicle) != actor) return false;
		bool pin = Pin(actor);
		if (!cargo.Get() || !actor->IsPersistent() || Content(vehicle) != actor) {
			if (pin) ReleasePersistence(cargo);
			return false;
		}
		if (!actor->GetDisabled()) ThisCall<void>(kAddr_RefrDisable, actor);
		if (!cargo.Get() || !actor->GetDisabled() || Content(vehicle) != actor) {
			if (pin) ReleasePersistence(cargo);
			return false;
		}
		if (auto* body = BodyIn(vehicle)) {
			body->stored = true;
			body->addedPersistence |= pin;
		} else CowboyLasso::Stored(vehicle, cargo.id, true, pin || CowboyLasso::BootPersistence(vehicle));
		return true;
	}

	static bool Enable(const VehicleReference& cargo)
	{
		auto* ref = cargo.Get();
		if (!ref || SaveLoadWindowOpen()) return false;
		if (ref->GetDisabled()) ThisCall<UInt8>(kEnable, ref);
		return cargo.Get() && !ref->GetDisabled();
	}

	bool RestoreOrphan(Actor* actor, bool addedPersistence)
	{
		if (!actor || actor == PlayerCharacter::GetSingleton()) return false;
		VehicleReference cargo(actor);
		if (!Enable(cargo)) return false;
		if (addedPersistence) ReleasePersistence(cargo);
		return cargo.Get() && !actor->GetDisabled();
	}

	static void RetryDeferred()
	{
		UInt32 world = SpawnedActorWorld();
		for (auto& d : s_deferred) {
			if (world != SpawnedActorWorld() || SaveLoadWindowOpen()) return;
			if (!d.id) continue;
			auto* form = LookupForm(d.id);
			if (!form) continue;
			auto* actor = form->IsActor() ? static_cast<Actor*>(form) : nullptr;
			if (!actor || actor == PlayerCharacter::GetSingleton() || actor->IsDeleted() || !actor->IsPersistent()
				|| (d.instance && d.instance != (std::uintptr_t)actor) || !CaptiveIdentity::Matches(actor, d.base)
				|| actor->GetDead() != ((d.flags & Deferred::Dead) != 0) || BodyOf(d.id) || CowboyLasso::InBoot(d.id)) {
				d = {};
				continue;
			}
			d.instance = (std::uintptr_t)actor;
			VehicleReference cargo(actor);
			if (d.flags & Deferred::EnableBody) {
				if (!actor->GetDisabled()) {
					d = {};
					continue;
				}
				if (!Enable(cargo)) continue;
				if (!cargo.Get() || d.id != cargo.id || !actor->GetDead() || BodyOf(d.id) || CowboyLasso::InBoot(d.id)) return;
				d.flags &= ~Deferred::EnableBody;
			}
			if ((d.flags & Deferred::Unpin) && (!actor->parentCell || !actor->parentCell->IsAttached())) continue;
			bool pin = (d.flags & Deferred::Unpin) != 0;
			d = {};
			if (pin) ReleasePersistence(cargo);
		}
	}

	static bool Unpack(UInt32 vehicle, const VehicleReference& cargo)
	{
		if (!Enable(cargo) || Contents(vehicle) != cargo.id) return false;
		if (auto* body = BodyIn(vehicle)) body->stored = false;
		else CowboyLasso::Stored(vehicle, cargo.id, false, CowboyLasso::BootPersistence(vehicle));
		return cargo.Get() && Contents(vehicle) == cargo.id;
	}

	void CancelStore(UInt32 vehicle)
	{
		if (auto* actor = Content(vehicle)) Unpack(vehicle, VehicleReference(actor));
	}

	static void CheckStored(Body& body)
	{
		auto* actor = Character(body.corpse);
		if (!CaptiveIdentity::Matches(actor, body.base)) {
			Clear(body, "replaced");
			return;
		}
		if (actor->GetDead() && body.vehicle) return;
		VehicleReference cargo(actor);
		if (RestoreOrphan(actor, body.addedPersistence) && cargo.Get() && body.corpse == cargo.id) {
			body.addedPersistence = false;
			Clear(body, "no longer cargo");
		}
	}

	static bool Arrived(const NiVector3& actual, const NiVector3& requested)
	{
		//ground snap may move the actor vertically
		float x = actual.x - requested.x, y = actual.y - requested.y;
		return x * x + y * y <= 16 * 16 && std::fabs(actual.z - requested.z) <= kStray;
	}

	bool Restore(UInt32 vehicle)
	{
		if (!CheckCargo(vehicle)) return false;
		if (!Occupied(vehicle)) return true;
		Actor* actor = Content(vehicle);
		auto* ref = Hull(vehicle);
		if (!ref || SaveLoadWindowOpen()) return false;
		BootBed::Frame boot;
		if (!actor || !BootBed::Find(ref, boot)) return Pending(vehicle);
		VehicleReference cargo(actor), car(ref);
		const NiVector3 at = boot.bed;
		MoveToRefRaw(actor, ref, at.x - ref->position.x, at.y - ref->position.y, at.z - ref->position.z);
		if (!car.Get() || ref->GetDisabled() || !cargo.Get() || Content(vehicle) != actor
			|| !actor->parentCell || !actor->parentCell->IsAttached() || !Arrived(actor->position, at)) return false;
		return Unpack(vehicle, cargo) && car.Get();
	}

	bool Escape(UInt32 vehicle, UInt32 captive)
	{
		if (Scrapping(vehicle) || CowboyLasso::BootCaptive(vehicle) != captive) return false;
		VehicleReference cargo(CowboyLasso::BootActor(vehicle, false));
		return cargo.id == captive && Unpack(vehicle, cargo);
	}

	static TESObjectCELL* CargoCell(TESObjectREFR* ref)
	{
		if (ref->parentCell) return ref->parentCell;
		//sdk getparentcell lives in the unlinked gameobjects.cpp
		auto* extra = static_cast<ExtraPersistentCell*>(ref->extraDataList.GetByType(kXData_ExtraPersistentCell));
		return extra ? extra->persistentCell : nullptr;
	}

	static bool SameSpace(TESObjectREFR* actor, TESObjectREFR* target)
	{
		auto* a = CargoCell(actor);
		auto* b = CargoCell(target);
		return a && b && (a == b || (a->worldSpace && a->worldSpace == b->worldSpace));
	}

	bool PrepareScrap(TESObjectREFR* vehicle, TESObjectREFR* releaseAt)
	{
		if (!vehicle || s_scrapping || SaveLoadWindowOpen()) return false;
		UInt32 id = vehicle->refID;
		auto* target = releaseAt ? releaseAt : vehicle;
		VehicleReference car(vehicle), destination(target);
		if (!CheckCargo(id) || !car.Get() || !destination.Get()) return false;
		if (!Occupied(id)) return true;
		auto* actor = Content(id);
		auto* player = PlayerCharacter::GetSingleton();
		auto* body = BodyIn(id);
		if (!actor || actor == player || (body && (body->out > 0 || CowboyLasso::BootCaptive(id)))) return false;
		if (!CowboyLasso::ProtectedActor(actor)) return true;
		VehicleReference cargo(actor);
		bool hidden = actor->GetDisabled();
		BootBed::Frame boot;
		bool remote = !releaseAt && (!target->parentCell || !target->parentCell->IsAttached());
		if (remote && (!SameSpace(actor, target) || !(Distance(actor->position, target->position) <= kStray))) return false;
		NiVector3 at = target->position;
		if (releaseAt) {
			float x = at.x - vehicle->position.x, y = at.y - vehicle->position.y;
			float distance = std::sqrt(x * x + y * y);
			if (!std::isfinite(distance) || distance < 1.0f) return false;
			at.x += x * 72.0f / distance;
			at.y += y * 72.0f / distance;
		} else if (!remote && BootBed::Find(vehicle, boot)) {
			at = BootBed::Offset(boot, -BootBed::kTail, 0, 0);
			at.z = vehicle->position.z;
		}
		if (remote && !hidden) {
			if (body) Clear(*body, "protected");
			else CowboyLasso::Forget(cargo.id);
			return car.Get() && cargo.Get() && !actor->GetDisabled() && !Occupied(id);
		}
		if (!Store(id) || !car.Get() || !cargo.Get() || Content(id) != actor) return false;
		if (!destination.Get()) {
			if (!hidden) CancelStore(id);
			return false;
		}
		if (!remote) MoveToRefRaw(actor, target, at.x - target->position.x, at.y - target->position.y, at.z - target->position.z);
		auto safe = [&]() {
			return car.Get() && cargo.Get() && Content(id) == actor
				&& destination.Get() && SameSpace(actor, target)
				&& (remote ? Distance(actor->position, target->position) <= kStray : Arrived(actor->position, at));
		};
		if (!safe() || !Unpack(id, cargo) || !safe()) {
			if (cargo.Get() && car.Get() && Content(id) == actor) {
				if (!hidden) CancelStore(id);
				else if (!actor->GetDisabled() && !Store(id)) Log("boot: could not restore cargo %08X after cancelled scrap", cargo.id);
			}
			return false;
		}
		if (body) Clear(*body, "protected");
		else CowboyLasso::Forget(cargo.id);
		return car.Get() && cargo.Get() && !actor->GetDisabled() && !Occupied(id);
	}

	void CancelScrap(TESObjectREFR* vehicle)
	{
		VehicleReference car(vehicle);
		if (Enable(car)) CancelStore(car.id);
	}

	static bool RemoveHull(const VehicleReference& car, TESObjectREFR* ref)
	{
		if (ref->IsActor()) return SafeDeleteSpawnedRef(ref);
		//records are still needed if disabling or dropping persistence fails
		bool pinned = ref->IsPersistent();
		if (pinned) ReleasePersistence(car);
		if (!car.Get()) return false;
		if (ref->GetDisabled() && !ref->IsPersistent() && !SaveLoadWindowOpen())
			DeleteTemporaryReference(ref);
		if (!car.CurrentWorld()) return false;
		auto* current = LookupForm(car.id);
		if (current && current != ref) return false;
		if (current && !ref->IsDeleted()) {
			if (pinned && !ref->IsPersistent() && !SaveLoadWindowOpen()) ThisCall<void>(kSetRefPersists, ref, true);
			return false;
		}
		ForgetVehicleRef(car.id);
		return true;
	}

	bool Scrap(TESObjectREFR* vehicle)
	{
		if (!vehicle || !vehicle->GetDisabled() || s_scrapping || SaveLoadWindowOpen()) return false;
		UInt32 id = vehicle->refID;
		Actor* actor = Content(id);
		if ((BodyIn(id) || CowboyLasso::BootCaptive(id))
			&& (!actor || !actor->GetDisabled() || actor == PlayerCharacter::GetSingleton() || CowboyLasso::ProtectedActor(actor))) return false;
		constexpr UInt32 kCreatedIndex = 0xFF;
		VehicleReference car(vehicle), cargo(actor);
		s_scrapping = id;
		bool removed;
		if ((id >> 24) == kCreatedIndex) removed = RemoveHull(car, vehicle);
		else {
			ForgetVehicleRef(id);
			removed = car.Get() && vehicle->GetDisabled();
		}
		s_scrapping = 0;
		if (!removed || !car.CurrentWorld()) return false;
		if (actor && cargo.Get() && Content(id) == actor) {
			if (auto* body = BodyIn(id)) Clear(*body, "scrapped");
			else {
				bool pin = CowboyLasso::BootPersistence(id);
				CowboyLasso::Stored(id, cargo.id, false, false);
				if (pin) ReleasePersistence(cargo);
				if (cargo.Get()) CowboyLasso::Forget(cargo.id);
			}
			if (cargo.Get() && actor->GetDisabled()) {
				if (CowboyLasso::ProtectedActor(actor)) Enable(cargo);
				else if ((cargo.id >> 24) == kCreatedIndex) {
					if (!SafeDeleteSpawnedRef(actor)) Enable(cargo);
				} else actor->UpdateDeleted(true);
			}
		}
		return car.CurrentWorld();
	}

	static bool Pelvis(Actor* corpse, NiVector3& out)
	{
		NiNode* root = corpse->GetRefNiNode();
		auto pelvis = root ? CdeclCall<NiAVObject*>(kAddr_GetObjectByName, root, "Bip01 Pelvis") : nullptr;
		if (!pelvis) return false;
		out = pelvis->m_transformWorld.translate;
		return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
	}

	static float Distance(const NiVector3& a, const NiVector3& b)
	{
		float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
		return std::sqrt(dx * dx + dy * dy + dz * dz);
	}

	//the player stands at the boot and looks into it
	static bool Aimed(TESObjectREFR* vehicle, BootBed::Frame& boot)
	{
		NiVector3 origin, direction;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		return player && BootBed::Find(vehicle, boot) && Distance(player->position, boot.bed) <= kStand
			&& CameraAimRay(origin, direction) && BootBed::Aimed(boot, origin, direction);
	}

	static void Lift(TESObjectREFR* vehicle, bool open)
	{
		if (!Boots::SetOpen(vehicle, open)) return;
		ContextActionAudio::Play(vehicle->refID,
			open ? ContextActionAudio::Cue::HatchOpen : ContextActionAudio::Cue::HatchClose);
	}

	bool Activate(TESObjectREFR* vehicle)
	{
		BootBed::Frame boot;
		Boots::Lid lid = Boots::LidState(vehicle);
		if (lid == Boots::Lid::None || VehicleInteractionAccess::NpcDrivesVehicle(vehicle->refID) || !Aimed(vehicle, boot))
			return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		Config* config = ProfileForVehicle(vehicle);
		if (!player || !config) return false;
		if (Racing::Active()) {
			CornerMessage("The boot stays shut during a race.");
			return true;
		}
		if (!InteractionKeyPresent(vehicle, *config, player, true)) {
			CornerMessage("The vehicle is locked. You need its key.");
			return true;
		}
		if (CowboyLasso::Carrying()) {
			VehicleReference car(vehicle);
			if (!CheckCargo(car.id) || !car.Get()) return true;
			if (lid == Boots::Lid::Shut) Lift(vehicle, true);
			else if (!boot.holdsBody) CornerMessage("It won't fit.");
			else if (Occupied(vehicle->refID)) CornerMessage("There is already a body in the boot.");
			else if (Boots::Reachable(vehicle)) CowboyLasso::StowCarriedInBoot(vehicle);
			return true;
		}
		if (lid == Boots::Lid::Open) {
			s_storage = 0;
			Lift(vehicle, false);
			return true;
		}
		if (lid == Boots::Lid::Shut) Lift(vehicle, true);
		if (!HasVehicleStorage(*config)) return true;
		if (lid == Boots::Lid::Shut) {
			s_storage = vehicle->refID;
			s_storageAge = 0;
		} else OpenVehicleStorage(vehicle, *config);
		return true;
	}

	void Prompt(TESObjectREFR* crosshair)
	{
		BootBed::Frame boot;
		Boots::Lid lid = Boots::LidState(crosshair);
		if (lid == Boots::Lid::None || VehicleInteractionAccess::NpcDrivesVehicle(crosshair->refID) || !Aimed(crosshair, boot))
			return;
		const char* verb = "Open";
		char prompt[96];
		if (lid != Boots::Lid::Shut) {
			if (CowboyLasso::Carrying()) {
				if (!boot.holdsBody) verb = "Captive Won't Fit in";
				else verb = Occupied(crosshair->refID) ? "No Room in" : "Put Captive in";
			} else {
				verb = lid == Boots::Lid::Open ? "Close" : "Search";
				if (Occupied(crosshair->refID) && Boots::Reachable(crosshair)) {
					char grab[48];
					Hints::ControlLabel(eCtrlID_Grab, grab, RideControls::PadUsedLast());
					sprintf_s(prompt, "%s (%s to take %s)", verb, grab, BodyIn(crosshair->refID) ? "body" : "captive");
					verb = prompt;
				}
			}
		}
		CowboyLassoShowPrompt(crosshair, verb, "Boot");
	}

	//the car whose open boot the player stands at and looks into, with a dead body lying in it
	static UInt32 BodyAimedAt(PlayerCharacter* player)
	{
		for (const Body& body : s_bodies) {
			if (!body.corpse || body.out > 0) continue;
			TESObjectREFR* vehicle = Hull(body.vehicle);
			BootBed::Frame boot;
			if (vehicle && Boots::Reachable(vehicle) && Aimed(vehicle, boot)) return body.vehicle;
		}
		return 0;
	}

	void InjectInput(OSInputGlobals* input)
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!input || !player || !ui || ui->currentMode != 1 || ui->pipBoyMode || ConsoleIsOpen() || HorseCareDriving()
			|| PlayerSeat::Rides()) {
			s_grabHeld = false;
			return;
		}
		bool grab = input->GetControlState(eCtrlID_Grab, kKeyState_Held) != 0;
		bool pressed = grab && !s_grabHeld;
		s_grabHeld = grab;
		if (!pressed || player->grabbedRef || CowboyLasso::Carrying()) return;
		if (UInt32 vehicle = BodyAimedAt(player)) {
			s_takeOut.store(vehicle, std::memory_order_relaxed);
			SuppressMappedControl(input, eCtrlID_Grab);
		}
	}

	//a dead body the player let go of: one dropped over an open boot goes in
	static void LetGo(UInt32 id)
	{
		Actor* corpse = Corpse(id);
		NiVector3 at;
		if (!corpse || BodyOf(id) || !Pelvis(corpse, at)) return;
		unsigned ids[256];
		unsigned count = Boots::Opened(ids, 256);
		TESObjectREFR* nearest = nullptr;
		float reach = kDropReach;
		bool holdsBody = false;
		for (unsigned i = 0; i < count; ++i) {
			TESObjectREFR* vehicle = Hull(ids[i]);
			BootBed::Frame boot;
			if (!vehicle || !Boots::Reachable(vehicle) || !BootBed::Find(vehicle, boot)) continue;
			float distance = Distance(at, boot.bed);
			if (distance > reach) continue;
			nearest = vehicle;
			reach = distance;
			holdsBody = boot.holdsBody;
		}
		if (!nearest) return;
		if (!holdsBody) {
			CornerMessage("It won't fit.");
			return;
		}
		VehicleReference car(nearest);
		if (!CheckCargo(car.id) || !car.Get()) return;
		if (Occupied(car.id)) {
			CornerMessage("There is already a body in the boot.");
			return;
		}
		Body* slot = nullptr;
		for (Body& body : s_bodies)
			if (!slot && !body.corpse) slot = &body;
		if (!slot) {
			CornerMessage("No more bodies can be stored in boots.");
			return;
		}
		auto* actor = Corpse(id);
		if (!actor) return;
		VehicleReference cargo(actor);
		UInt32 base = CaptiveIdentity::Base(actor);
		if (!CaptiveIdentity::Matches(actor, base)) return;
		bool pin = Pin(actor);
		if (!cargo.Get() || !actor->IsPersistent() || !car.Get() || slot->corpse || Occupied(car.id) || BodyOf(id)) {
			if (pin) ReleasePersistence(cargo);
			return;
		}
		*slot = Body();
		slot->base = base;
		slot->addedPersistence = pin;
		slot->vehicle = nearest->refID;
		slot->corpse = id;
		Log("boot: body %08X let go %.0f units from the bed of %08X", id, reach, nearest->refID);
	}

	static void Fetch(Body& body, Actor* corpse, TESObjectREFR* vehicle, NiVector3 bed)
	{
		UInt32 now = GetTickCount();
		if (now - body.fetched < kFetchInterval) return;
		body.fetched = now;
		VehicleReference cargo(corpse), car(vehicle);
		UInt32 corpseID = body.corpse, vehicleID = body.vehicle;
		SeatedCorpse::Release(corpseID, "fetched back to its car");
		Log("boot: body %08X fetched back to %08X", corpseID, vehicleID);
		if (cargo.Get() && car.Get() && body.vehicle == vehicleID && body.corpse == corpseID)
			MoveToRef(corpse, vehicle, bed.x - vehicle->position.x, bed.y - vehicle->position.y, bed.z - vehicle->position.z);
	}

	static void Storage(float dt)
	{
		if (!s_storage) return;
		TESObjectREFR* vehicle = Hull(s_storage);
		Config* config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		s_storageAge += dt;
		if (!config || s_storageAge >= kStorageGiveUp || Boots::LidState(vehicle) != Boots::Lid::Open) {
			s_storage = 0;
			return;
		}
		if (s_storageAge < kStorageDelay || !Boots::Reachable(vehicle)) return;
		s_storage = 0;
		OpenVehicleStorage(vehicle, *config);
	}

	void Update(float dt)
	{
		UInt32 world = SpawnedActorWorld();
		if (SaveLoadWindowOpen() || !std::isfinite(dt) || dt <= 0) return;
		if (UInt32 slammed = Boots::TakeSlam())
			ContextActionAudio::Play(slammed, ContextActionAudio::Cue::HatchClose);
		if (world != SpawnedActorWorld()) return;
		Storage(dt);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || world != SpawnedActorWorld()) return;
		TESObjectREFR* held = player->grabbedRef;
		UInt32 heldID = held && Corpse(held->refID) ? held->refID : 0;
		UInt32 dropped = s_carried != heldID ? s_carried : 0;
		s_carried = heldID;
		if (dropped) LetGo(dropped);
		UInt32 take = s_takeOut.exchange(0, std::memory_order_relaxed);
		bool checkStored = (s_storedCheck -= dt) <= 0;
		if (checkStored) {
			s_storedCheck = 1.0f;
			RetryDeferred();
		}
		for (Body& body : s_bodies) {
			if (world != SpawnedActorWorld() || SaveLoadWindowOpen()) return;
			if (!body.corpse || (body.stored && !checkStored) || Scrapping(body.vehicle)) continue;
			if (!body.vehicle && !body.stored) {
				Clear(body, "released on load");
				continue;
			}
			if (body.stored) {
				if (body.vehicle && !VehicleGarage::TracksCargo(body.vehicle) && !Pending(body.vehicle)) body.vehicle = 0;
				CheckStored(body);
				continue;
			}
			if (VehicleGarage::IsStored(body.vehicle)) continue;
			Actor* corpse = Corpse(body.corpse);
			TESObjectREFR* vehicle = Hull(body.vehicle);
			if (!vehicle && !LookupForm(body.vehicle)) continue;
			if (!vehicle || !CaptiveIdentity::Matches(corpse, body.base)) {
				Clear(body, "the body or the car is gone");
				continue;
			}
			if (heldID == body.corpse) {
				Clear(body, "lifted out by hand");
				continue;
			}
			BootBed::Frame boot;
			if (!BootBed::Find(vehicle, boot)) continue;
			NiVector3 at;
			if (!Pelvis(corpse, at) || (Distance(at, boot.bed) > kStray && !SeatedCorpse::Holding(body.corpse))) {
				Fetch(body, corpse, vehicle, boot.bed);
				continue;
			}
			if (take == body.vehicle && body.out <= 0 && Boots::Reachable(vehicle)) {
				body.out = kOutSeconds;
				CornerMessage("Body out of the boot.");
			} else if (body.out > 0 && (body.out -= dt) <= 0) {
				Clear(body, "set down behind the tail");
				continue;
			}
			//pelvis, chest and both shins: across the tub with the knees drawn up, or on the ground behind the tail
			float fore = body.out > 0 ? -BootBed::kTail : 0, up = body.out > 0 ? -kGround : 0;
			NiVector3 points[4] = {BootBed::Offset(boot, fore, -12, up), BootBed::Offset(boot, fore + 4, 18, up),
				BootBed::Offset(boot, fore - 20, -30, up), BootBed::Offset(boot, fore - 14, -42, up)};
			VehicleReference cargo(corpse), car(vehicle);
			bool laid = SeatedCorpse::Lay(corpse, vehicle, points, dt) == SeatFirePolicy::Corpse::Hold;
			if (body.corpse != cargo.id || body.vehicle != car.id || !car.Get() || !cargo.Get()) continue;
			if (laid != body.laid)
				Log("boot: body %08X %s in the boot of %08X", body.corpse, laid ? "held" : "not held", body.vehicle);
			body.laid = laid;
		}
	}

	void Forget(UInt32 refID)
	{
		if (!refID || Scrapping(refID)) return;
		if (s_storage == refID) s_storage = 0;
		for (Body& body : s_bodies)
			if (body.vehicle == refID || body.corpse == refID) {
				if (body.vehicle == refID && body.stored && !RestoreOrphan(Content(refID), false)) continue;
				if (body.vehicle == refID || body.corpse == refID) Clear(body, "forgotten");
			}
	}

	static Body s_beforeLoad[kBodies];
	static Deferred s_beforeDeferred[kDeferred];
	static bool s_loading;

	void BeginLoad()
	{
		if (s_loading) return;
		s_loading = true;
		for (unsigned i = 0; i < kDeferred; ++i) s_beforeDeferred[i] = s_deferred[i];
		for (unsigned i = 0; i < kBodies; ++i)
			s_beforeLoad[i] = s_bodies[i];
	}

	void OnPostLoad(bool succeeded)
	{
		if (!s_loading) return;
		s_loading = false;
		if (succeeded) return;
		Reset();
		for (unsigned i = 0; i < kDeferred; ++i) s_deferred[i] = s_beforeDeferred[i];
		for (unsigned i = 0; i < kBodies; ++i) {
			const Body& body = s_beforeLoad[i];
			s_bodies[i] = body;
			s_bodies[i].laid = false;
		}
	}

	void Reset()
	{
		for (auto& d : s_deferred) d = {};
		for (Body& body : s_bodies) body = Body();
		s_carried = s_storage = 0;
		s_storedCheck = 0;
		s_takeOut.store(0, std::memory_order_relaxed);
		s_grabHeld = false;
	}

	void Save(NVSESerializationInterface* ser)
	{
		unsigned count = 0;
		for (const Body& body : s_bodies)
			if (body.corpse) ++count;
		unsigned pending = 0;
		for (const auto& d : s_deferred)
			if (d.id) ++pending;
		if (!(count + pending) || !ser->OpenRecord('DRBB', pending ? 3 : 2)) return;
		ser->WriteRecord32(count + pending);
		for (const auto& d : s_deferred) {
			if (!d.id) continue;
			ser->WriteRecord32(0);
			ser->WriteRecord32(d.id);
			ser->WriteRecord32(d.base);
			ser->WriteRecord32(d.flags);
		}
		for (const Body& body : s_bodies)
			if (body.corpse) {
				ser->WriteRecord32(body.vehicle);
				ser->WriteRecord32(body.corpse);
				ser->WriteRecord32(body.base);
				ser->WriteRecord32((body.stored ? 1u : 0u) | (body.addedPersistence ? 2u : 0u) | (body.out > 0 ? 4u : 0u));
			}
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (version < 1 || version > 3 || length < sizeof(UInt32)) return;
		unsigned count = ser->ReadRecord32();
		if (count > (version == 3 ? kBodies + kDeferred : kBodies) || length != sizeof(UInt32) + count * (version == 1 ? 2 : 4) * sizeof(UInt32)) return;
		for (unsigned i = 0; i < count; ++i) {
			UInt32 savedVehicle = ser->ReadRecord32(), savedCorpse = ser->ReadRecord32(), vehicle = 0, corpse = 0;
			UInt32 savedBase = version >= 2 ? ser->ReadRecord32() : 0;
			UInt32 flags = version >= 2 ? ser->ReadRecord32() : 0;
			UInt32 base = 0;
			if (version == 1 && ser->ResolveRefID(savedCorpse, &corpse)) base = CaptiveIdentity::Base(Corpse(corpse, true));
			if (version == 1 ? !corpse : !CaptiveIdentity::Resolve(ser, savedCorpse, savedBase, corpse, base))
				continue;
			if (version == 3 && (flags & Deferred::Pending)) {
				if (savedVehicle || (flags & ~(Deferred::Pending | Deferred::Dead | Deferred::EnableBody | Deferred::Unpin))) continue;
				if ((flags & Deferred::EnableBody) && !(flags & Deferred::Dead)) continue;
				if (flags & (Deferred::EnableBody | Deferred::Unpin)) Defer(corpse, base, flags, nullptr);
				continue;
			}
			if (flags <= 3 && savedVehicle && ser->ResolveRefID(savedVehicle, &vehicle) && vehicle) {
				if (UInt32 migrated = OneBody::MigratedHullFor(vehicle)) vehicle = migrated;
			} else {
				if (!(flags & 3)) continue;
				vehicle = 0;
			}
			if (BodyOf(corpse)) continue;
			if (BodyIn(vehicle)) vehicle = 0;
			for (Body& body : s_bodies)
				if (!body.corpse) {
					body = Body();
					body.vehicle = vehicle;
					body.corpse = corpse;
					body.base = base;
					body.stored = (flags & 1) != 0 || (version == 1 && VehicleGarage::IsStored(vehicle));
					body.addedPersistence = (flags & 2) != 0;
					break;
				}
		}
	}
}
