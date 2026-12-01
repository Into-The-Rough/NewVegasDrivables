#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "HorseFastTravel.h"
#include "HorseArrival.h"
#include "HorseGateTransitPolicy.h"
#include "HorseOwnership.h"
#include "HorseTethers.h"
#include "HorseWhistle.h"
#include "HorseWhistleAccess.h"
#include "RideContinuation.h"
#include "SceneApi.h"
#include "SeatNodeEpoch.h"
#include "Log.h"
#include <cmath>
#include <cstdint>

namespace Drivables::HorseFastTravel {
	struct Request {
		uint32_t markerID = 0, worldID = 0;
		NiVector3 destination = {};
	};

	struct Pending {
		uint32_t horseID = 0, sourceWorldID = 0;
		unsigned generation = 0, attempts = 0;
		Request request;
		NiVector3 origin = {};
		float elapsed = 0, settle = 0, retry = 0;
	};

	static Pending s_pending;
	static Request s_seen;
	static bool s_busy = false;

	static unsigned Generation()
	{
		return RideContinuation::CapturePlayer(nullptr).generation;
	}

	static float DistanceSquared(const NiVector3& a, const NiVector3& b)
	{
		return HorseGateTransitPolicy::DistanceSquared(a, b);
	}

	static bool Same(const Request& a, const Request& b)
	{
		return a.markerID == b.markerID && a.worldID == b.worldID
			&& a.destination.x == b.destination.x && a.destination.y == b.destination.y
			&& a.destination.z == b.destination.z;
	}

	static Actor* Eligible(uint32_t id)
	{
		if (!id || HorseOwnership::ActiveHorseRefID() != id
			|| HorseOwnership::GetCommand(id) == HorseOwnership::kCommandWait
			|| HorseTethers::Contains(id) || HorseWhistleRidden(id)) return nullptr;
		Actor* horse = ResolveWhistleHorse(id);
		return horse && !horse->IsDeleted() && !horse->GetDisabled() && !horse->GetDead()
				&& !LivingMountHostile(horse)
			? horse
			: nullptr;
	}

	static bool OnFoot()
	{
		return !HorseWhistleDriving() && !HorseWhistleMounting();
	}

	static void Cancel(const char* reason)
	{
		if (s_pending.horseID) Log("horse fast travel: cancel %08X (%s)", s_pending.horseID, reason);
		s_pending = {};
	}

	static bool AtDestination(PlayerCharacter* player, const Pending& pending)
	{
		return HorseWhistlePlayerOutdoors(player)
			&& player->parentCell->worldSpace->refID == pending.request.worldID
			&& DistanceSquared(player->position, pending.request.destination) <= 1024.0f * 1024.0f;
	}

	static void Arrive(PlayerCharacter* player, Actor* horse, const NiVector3& point)
	{
		const Pending pending = s_pending;
		s_pending = {};
		const NiVector3 origin = player->position;
		const float heading = player->rotation.z;
		auto current = [&] {
			return Generation() == pending.generation && PlayerCharacter::GetSingleton() == player
				&& OnFoot() && !player->posRequest && AtDestination(player, pending)
				&& DistanceSquared(player->position, origin) < 1.0f && player->rotation.z == heading
				&& Eligible(pending.horseID) == horse;
		};
		if (HorseWhistleRefID() == pending.horseID) ClearHorseWhistle(true, "fast travel");
		if (!current()) return;
		SuspendHorseFollowForWhistle(pending.horseID);
		if (!current()) return;
		if (!horse->IsPersistent()) {
			ThisCall<void>(0x565480, horse, true);
			if (!current()) return;
		}
		//native moveto may replace the actor's process and dispatch other plugins' callbacks
		MoveToRefRaw(horse, player, point.x - origin.x, point.y - origin.y, point.z - origin.z);
		SeatNodeEpoch::Begin();
		if (!current()) return;
		if (!HorseWhistleSameSpace(player, horse) || DistanceSquared(horse->position, point) > 80.0f * 80.0f) {
			Log("horse fast travel: move %08X did not reach the stand", pending.horseID);
			return;
		}
		horse->SetStartingPosition();
		Log("horse fast travel: arrived %08X at %.0f/%.0f/%.0f", pending.horseID, point.x, point.y, point.z);
	}

	void Observe(PlayerCharacter* player, bool riding)
	{
		if (s_busy) return;
		s_busy = true;

		struct Guard {
			~Guard() { s_busy = false; }
		} guard;

		if (s_pending.horseID && s_pending.generation != Generation()) Cancel("session changed");
		PositionRequest* move = player ? player->posRequest : nullptr;
		if (move) {
			if (!move->fastTravelRef) {
				s_seen = {};
				Cancel("other player travel");
				return;
			}
			TESObjectREFR* marker = move->fastTravelRef;
			//0x93BEA0 resolves the map marker's linked arrival reference the same way
			TESObjectREFR* anchor = ThisCall<TESObjectREFR*>(0x569B80, marker);
			if (!anchor) anchor = marker;
			TESWorldSpace* world = ThisCall<TESWorldSpace*>(0x575D70, anchor);
			Request request = {marker->refID, world ? world->refID : 0, anchor->position};
			if (Same(request, s_seen)) return;
			s_seen = request;
			Cancel("new request");
			if (riding || !OnFoot() || !request.worldID || !HorseWhistlePlayerOutdoors(player)) return;
			uint32_t id = HorseOwnership::ActiveHorseRefID();
			if (!Eligible(id)) {
				Log("horse fast travel: leaving %08X (wait, tether, rider or unavailable)", id);
				return;
			}
			s_pending.horseID = id;
			s_pending.generation = Generation();
			s_pending.sourceWorldID = player->parentCell->worldSpace->refID;
			s_pending.origin = player->position;
			s_pending.request = request;
			Log("horse fast travel: queued %08X for marker %08X world %08X", id, request.markerID, request.worldID);
			return;
		}
		s_seen = {};
		if (!s_pending.horseID) return;
		if (!player || riding || !OnFoot() || !Eligible(s_pending.horseID)) {
			Cancel("horse or rider changed");
			return;
		}
		float dt = TimeGlobal::Get()->secondsPassed;
		if (!std::isfinite(dt) || dt <= 0) return;
		if (dt > 0.1f) dt = 0.1f;
		s_pending.elapsed += dt;
		if (s_pending.elapsed > 15.0f) {
			Cancel("arrival timed out");
			return;
		}
		if (!AtDestination(player, s_pending)
			|| (player->parentCell->worldSpace->refID == s_pending.sourceWorldID
				&& DistanceSquared(player->position, s_pending.origin) < 64.0f * 64.0f)
			|| !player->parentCell->IsAttached() || !player->GetRefNiNode()
			|| !player->baseProcess || player->baseProcess->processLevel != 0) {
			s_pending.settle = 0;
			return;
		}
		s_pending.settle += dt;
		if (s_pending.settle < 0.2f) return;
		s_pending.retry -= dt;
		if (s_pending.retry > 0) return;
		s_pending.retry = 0.5f;
		Actor* horse = Eligible(s_pending.horseID);
		NiVector3 point;
		float heading = 0;
		unsigned generation = s_pending.generation;
		bool found = HorseArrival::FindStand(player, horse, point, heading, true);
		if (generation != Generation() || PlayerCharacter::GetSingleton() != player) {
			Cancel("session changed during placement");
			return;
		}
		if (Eligible(s_pending.horseID) != horse || !OnFoot() || player->posRequest
			|| !AtDestination(player, s_pending)) {
			Cancel("arrival changed during placement");
			return;
		}
		if (found) Arrive(player, horse, point);
		else if (++s_pending.attempts >= 3) Cancel("no safe ground");
	}
}
