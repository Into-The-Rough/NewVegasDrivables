#include "nvse/GameObjects.h"
#include "drivables/HorseExitAnchor.h"
#include "drivables/HorseCareAccess.h"
#include "drivables/HorseGateTransit.h"
#include "drivables/HorseGateTransitPolicy.h"
#include "drivables/HorseLead.h"
#include "drivables/HorseTethers.h"
#include "drivables/Log.h"
#include "drivables/RideApi.h"
#include "drivables/SceneApi.h"
#include "drivables/SeatNodeEpoch.h"
#include "drivables/VehicleInteractionAccess.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/VehicleRefApi.h"
#include <cmath>
#include <cstdint>

namespace Drivables::HorseExitAnchor {
	namespace {
		constexpr float kRiderRange = 192.f, kWarpRange = 512.f;
		constexpr unsigned kWatchFrames = 6, kWatchMs = 350;

		struct Anchor {
			unsigned horse, player, base, space, cell, beginFrame, beginTime, footFrame, footTime;
			std::uint64_t generation;
			std::uintptr_t horseIdentity, playerIdentity;
			NiVector3 at, rotation, home;
			bool hadHome, onFoot;
		};

		Anchor s_anchor{};
		unsigned s_revision;

		bool Finite(const NiVector3& p)
		{
			return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
		}

		TESForm* Space(TESObjectCELL* cell)
		{
			return !cell ? nullptr : cell->IsInterior() ? static_cast<TESForm*>(cell)
														: static_cast<TESForm*>(cell->worldSpace);
		}

		unsigned CellAt(TESObjectCELL* cell, const NiVector3& at)
		{
			if (!cell) return 0;
			if (cell->IsInterior()) return cell->refID;
			auto* world = cell->worldSpace;
			auto* mapped = world ? world->GetCellAtPos(at.PS()) : nullptr;
			return mapped ? mapped->refID : 0;
		}

		bool OtherUse(unsigned id)
		{
			return HorseTethers::HasPending() || HorseTethers::Contains(id) || HorseGateTransit::Active() || HorseLead::Active(id);
		}

		bool Alive(Actor* actor)
		{
			return actor && !actor->IsDeleted() && !actor->GetDisabled() && !actor->GetDead();
		}

		bool Near(const NiVector3& a, const NiVector3& b)
		{
			return HorseGateTransitPolicy::DistanceSquared(a, b) <= kRiderRange * kRiderRange;
		}

		PlayerCharacter* Rider(const Anchor& a)
		{
			auto* p = PlayerCharacter::GetSingleton();
			if (reinterpret_cast<std::uintptr_t>(p) != a.playerIdentity || !Alive(p) || p->refID != a.player || p->posRequest
				|| !Near(p->position, a.at)) return nullptr;
			auto* space = Space(p->parentCell);
			return space && space->refID == a.space ? p : nullptr;
		}

		Actor* Horse(const Anchor& a)
		{
			auto* r = ResolveVehicleRef(a.horse);
			if (reinterpret_cast<std::uintptr_t>(r) != a.horseIdentity || !r || !r->IsActor()
				|| !r->baseForm || r->baseForm->refID != a.base) return nullptr;
			auto* h = static_cast<Actor*>(r);
			auto* space = Space(h->parentCell);
			if (!Alive(h) || !space || space->refID != a.space || !Finite(h->position)) return nullptr;
			if (a.hadHome && (h->startingWorldOrCell != space || !Near(h->startingPos, a.home))) return nullptr;
			return h;
		}
	}

	void Cancel()
	{
		s_anchor.horse = 0;
		++s_revision;
	}

	void Begin(Actor* horse, PlayerCharacter* player)
	{
		Cancel();
		if (!Alive(horse) || !Alive(player) || player != PlayerCharacter::GetSingleton() || player->posRequest
			|| !horse->refID || GetPlayerVehicle() != horse->refID || !horse->baseForm || OtherUse(horse->refID)
			|| !Finite(horse->position) || !Finite(player->position) || !Finite(horse->rotation)) return;
		auto* space = Space(player->parentCell);
		if (!space || Space(horse->parentCell) != space) return;
		auto at = horse->position;
		auto rotation = horse->rotation;
		bool homeValid = horse->startingWorldOrCell == space && Finite(horse->startingPos);
		if (!Near(at, player->position)) {
			//mountseat syncs this home while the player's mount owns the actor
			if (HorseGateTransitPolicy::DistanceSquared(at, player->position) < kWarpRange * kWarpRange
				|| !homeValid || !Near(horse->startingPos, player->position) || !std::isfinite(horse->startingZRot)) return;
			at = horse->startingPos;
			rotation.z = horse->startingZRot;
		}
		unsigned cell = CellAt(player->parentCell, at);
		if (!cell) return;
		s_anchor = {horse->refID, player->refID, horse->baseForm->refID, space->refID, cell, DrivablesFrame(),
			GetTickCount(), 0, 0, VehicleProfiles::LifetimeGeneration(), reinterpret_cast<std::uintptr_t>(horse),
			reinterpret_cast<std::uintptr_t>(player), at, rotation, horse->startingPos, homeValid, false};
	}

	void Check()
	{
		if (!s_anchor.horse) return;
		unsigned frame = DrivablesFrame(), now = GetTickCount();
		if (VehicleProfiles::LifetimeGeneration() != s_anchor.generation || OtherUse(s_anchor.horse)
			|| (!s_anchor.onFoot && (frame - s_anchor.beginFrame > kWatchFrames || (frame != s_anchor.beginFrame && now - s_anchor.beginTime > 2000)))
			|| (s_anchor.onFoot && (frame - s_anchor.footFrame > kWatchFrames || now - s_anchor.footTime > kWatchMs))) {
			Cancel();
			return;
		}
		unsigned ride = GetPlayerVehicle();
		if (ride) {
			if (s_anchor.onFoot || ride != s_anchor.horse) Cancel();
			return;
		}
		auto* player = Rider(s_anchor);
		auto* horse = Horse(s_anchor);
		if (!player || !horse || AnySessionDriving(s_anchor.horse)) {
			Cancel();
			return;
		}
		if (!s_anchor.onFoot) {
			s_anchor.footFrame = frame;
			s_anchor.footTime = now;
			s_anchor.onFoot = true;
		}
		float jumpSq = HorseGateTransitPolicy::DistanceSquared(horse->position, s_anchor.at);
		if (jumpSq <= kWarpRange * kWarpRange) return;
		auto a = s_anchor;
		Cancel();
		if (CellAt(player->parentCell, a.at) != a.cell) return;
		unsigned revision = s_revision;
		const auto pos = player->position;
		//moveto anchors interiors to the target cell and looks up exterior membership from the corrected xy
		MoveToRefRaw(horse, player, a.at.x - pos.x, a.at.y - pos.y, a.at.z - pos.z);
		SeatNodeEpoch::Begin();
		auto fresh = [&]() -> Actor* {
			if (s_revision != revision || VehicleProfiles::LifetimeGeneration() != a.generation || GetPlayerVehicle()
				|| AnySessionDriving(a.horse) || OtherUse(a.horse) || !Rider(a)) return nullptr;
			auto* h = Horse(a);
			if (!h || !h->parentCell || h->parentCell->refID != a.cell
				|| HorseGateTransitPolicy::DistanceSquared(h->position, a.at) > 1.f) return nullptr;
			return h;
		};
		auto* moved = fresh();
		if (moved && (moved->rotation.x != a.rotation.x || moved->rotation.y != a.rotation.y || moved->rotation.z != a.rotation.z)) {
			SetAngleZ(moved, a.rotation.x, a.rotation.y, a.rotation.z);
			moved = fresh();
		}
		Log("horse exit anchor: %s %08X after %.1fu jump, frame +%u, destination %08X %.2f/%.2f/%.2f",
			moved ? "restored" : "move unconfirmed", a.horse, std::sqrt(jumpSq), frame - a.beginFrame, a.cell, a.at.x, a.at.y, a.at.z);
	}
}
