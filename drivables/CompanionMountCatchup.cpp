#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "CompanionMountCatchup.h"
#include "CompanionCatchupAccess.h"
#include "CompanionMounts.h"
#include "HorseMount.h"
#include "HorseWhistle.h"
#include "MountSeat.h"
#include "MountProxyPair.h"
#include "RideContinuation.h"
#include "ReferenceMoveApi.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "RideNavigationAccess.h"
#include "ActorAnimationApi.h"
#include "HavokBodyApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::CompanionMountCatchup
{
	static bool FindPoint(Actor* leader, NiVector3& point)
	{
		float heading = CompanionCatchupAccess::ReadDestination().heading;
		if (!std::isfinite(heading)) return false;
		float forwardX = sinf(heading), forwardY = cosf(heading);
		float side = (CompanionCatchupAccess::ReadDestination().slot & 1) ? 180.0f : -180.0f;
		UInt32 filter = VehicleFilterInfo(leader, LAYER_CAMERAPICK);
		GroundProbePolicy support;
		support.parkedSupport = true;
		support.axleZ = leader->position.z + 100.0f;
		for (unsigned attempt = 0; attempt < 3; ++attempt) {
			float back = 180.0f + (CompanionCatchupAccess::ReadDestination().slot / 2) * 140.0f + attempt * 100.0f;
			NiVector3 candidate = {
				leader->position.x - forwardX * back + forwardY * side,
				leader->position.y - forwardY * back - forwardX * side,
				leader->position.z
			};
			NiVector3 normal = {};
			SceneQueries::GroundRequest ground = {
				candidate, filter, leader, PlayerCharacter::GetSingleton(), &support
			};
			if (!SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
				ground,
				{ &candidate.z, nullptr, nullptr, nullptr, nullptr, &normal }) || !std::isfinite(candidate.z)
				|| normal.z < 0.7f || fabsf(candidate.z - leader->position.z) > 100.0f)
				continue;
			float fraction = 1.0f;
			bool complete = false;
			if (SceneQueries::ProbeRay(RideNavigationAccess::RayContext(),
				{ { leader->position.x, leader->position.y, leader->position.z + 70.0f },
					{ candidate.x, candidate.y, candidate.z + 70.0f }, filter, true },
				{ &fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &complete }) || !complete)
				continue;
			if (SceneQueries::ProbeRay(RideNavigationAccess::RayContext(),
				{ { candidate.x, candidate.y, candidate.z + 5.0f },
					{ candidate.x, candidate.y, candidate.z + 220.0f }, filter, true },
				{ &fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &complete }) || !complete)
				continue;
			candidate.z += 4.0f;
			point = candidate;
			return true;
		}
		return false;
	}

	static TESObjectREFR* Anchor(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		TESObjectREFR* ref = form && form->IsActor() ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() && ref->parentCell && ref->parentCell->IsAttached() ? ref : nullptr;
	}

	PairMove MovePair(const Config& config, UInt32 index, Actor* mount, UInt32 anchorID, const NiVector3& point,
		float heading)
	{
		Actor* npc = CompanionCatchupAccess::OwnedRider();
		TESObjectREFR* anchor = Anchor(anchorID);
		if (!mount || !npc || npc->IsDeleted() || npc->GetDisabled() || npc->GetDead() || !anchor
			|| HorseMount::AiMountClipActive(index) || HorseMount::AiDismountClipActive(index) || HorseMount::AiActionActive(index))
			return PairMove::Refused;
		UInt32 horseID = mount->refID, riderID = npc->refID;
		float seatForward = config.seatFwdOffset;
		float seatHeight = MountSeat::Height(config, false, HorseMount::AiSaddleHeight(index));
		if (config.mountLowSeat) MountProxyPair::Bind(npc, mount);
		CompanionCatchupAccess::Hold(mount);
		auto suspension = RideContinuation::Capture(mount);
		HorseMount::AiSuspend(index);
		if (!RideContinuation::Current(suspension)) return PairMove::Lost;
		CompanionCatchupAccess::PrepareMove(heading);
		//moveto dispatches package events, scene and process replacement is expected
		auto continuation = RideContinuation::Capture();
		MoveToRef(mount, anchor, point.x - anchor->position.x, point.y - anchor->position.y, point.z - anchor->position.z);
		if (!RideContinuation::Current(continuation)) return PairMove::Lost;
		Actor* rider = CompanionCatchupAccess::OwnedRider();
		auto ride = CompanionCatchupAccess::ReadRide();
		TESObjectREFR* destination = Anchor(anchorID);
		if (ride.driving && ride.horseID == horseID && rider && rider->refID == riderID
			&& !rider->IsDeleted() && !rider->GetDisabled() && !rider->GetDead() && destination) {
			MoveToRef(rider, destination,
				point.x + sinf(heading) * seatForward - destination->position.x,
				point.y + cosf(heading) * seatForward - destination->position.y,
				point.z + seatHeight - destination->position.z);
			if (!RideContinuation::Current(continuation)) return PairMove::Lost;
		}
		TESObjectREFR* moved = CompanionCatchupAccess::CurrentHorse();
		if (CompanionCatchupAccess::ReadRide().driving && moved && moved->refID == horseID && moved->IsActor())
			CompanionCatchupAccess::Hold((Actor*)moved);
		return PairMove::Moved;
	}

	bool PairReady(UInt32 index, Actor* mount)
	{
		auto continuation = RideContinuation::Capture(mount);
		bool ready = HorseMount::AiReady(index, CompanionCatchupAccess::OwnedRider(), mount);
		return ready && RideContinuation::Current(continuation);
	}

	bool Update(State& state, const Config& config, UInt32 index, Actor* npc, Actor* mount,
		bool ready, float dt)
	{
		CompanionMounts::FollowTarget target;
		bool following = npc && !npc->GetDead() && !npc->IsDeleted() && !npc->GetDisabled()
			&& !mount->IsDeleted() && !mount->GetDisabled()
			&& !npc->isInCombat && !npc->combatTarget && CompanionCatchupAccess::FollowingTarget(target);
		float dx = target.x - mount->position.x, dy = target.y - mount->position.y;
		float gap = sqrtf(dx * dx + dy * dy);
		bool held = HorseMount::AiMountClipActive(index)
			|| HorseMount::AiDismountClipActive(index) || HorseMount::AiActionActive(index);
		auto progress = CompanionCatchupAccess::ReadProgress();
		CompanionMountPolicy::CatchupReason reason = CompanionMountPolicy::StepCatchup(
			state, following, ready, held, gap, progress.speed, progress.recoveries, dt);
		if (!ready) CompanionCatchupAccess::Hold(mount);
		if (reason == CompanionMountPolicy::kNoCatchup) return !ready;
		const char* why = reason == CompanionMountPolicy::kSceneUnavailable ? "scene-unavailable"
			: reason == CompanionMountPolicy::kFellBehind ? "fell-behind" : "navigation-stalled";

		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		Actor* leader = ResolveWhistleHorse(CompanionCatchupAccess::ReadDestination().leaderID);
		bool destinationReady = player && leader && !player->GetDead() && !leader->GetDead()
			&& !leader->IsDeleted() && !leader->GetDisabled()
			&& HorseWhistlePlayerOutdoors(player) && player->parentCell->IsAttached()
			&& HorseWhistleSameSpace(player, leader) && leader->parentCell->IsAttached()
			&& leader->baseProcess && leader->baseProcess->processLevel == 0
			&& leader->GetRefNiNode() && std::isfinite(leader->position.x)
			&& std::isfinite(leader->position.y) && std::isfinite(leader->position.z);
		bhkCharacterController* controller = destinationReady
			? (bhkCharacterController*)GetCharCtrl(leader) : nullptr;
		NiVector3 point = {};
		if (!controller || controller->chrContext.hkState != hkpCharacterState::kState_OnGround
			|| !FindPoint(leader, point)) {
			Log("companion mount: catchup deferred rider %08X horse %08X %s gap %.0f, waiting for loaded grounded destination",
				npc->refID, mount->refID, why, gap);
			return !ready;
		}

		UInt32 horseID = mount->refID, riderID = npc->refID;
		if (MovePair(config, index, mount, leader->refID, point, CompanionCatchupAccess::ReadDestination().heading) != PairMove::Moved)
			return true;
		Log("companion mount: catchup rider %08X horse %08X %s gap %.0f to %.0f/%.0f/%.0f; awaiting stable pair",
			riderID, horseID, why, gap, point.x, point.y, point.z);
		return true;
	}
}
