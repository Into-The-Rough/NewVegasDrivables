#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "MountedMeleeState.h"
#include "RideContinuation.h"
#include "SceneQueries.h"
#include "SceneApi.h"
#include "HavokBodyApi.h"
#include "VehicleProfiles.h"
#include "Log.h"
#include <algorithm>
#include <cmath>

namespace Drivables::MountedMelee {
	constexpr uint32_t kCandidateCapacity = 256, kRayLimit = 3, kMaximumGridSize = 255;
	static SwingState s_swing;
	static uint32_t s_nextSerial = 0, s_revision = 0;
	static bool s_backward = false, s_updating = false;

	struct Guard {
		bool previous = s_updating;
		Guard() { s_updating = true; }
		~Guard() { s_updating = previous; }
	};

	struct Continuation {
		RideContinuation::Token player, mount;
		RideContinuation::PlayerToken ride;
		uint32_t revision;

		bool Current() const
		{
			return s_revision == revision && RideContinuation::CurrentPlayer(ride)
				&& RideContinuation::Current(player) && RideContinuation::Current(mount);
		}
	};

	static bool Finite(const Point& point)
	{
		return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
	}

	static Actor* ActorByID(uint32_t id)
	{
		TESForm* form = LookupForm(id);
		return form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
	}

	static TESObjectWEAP* Equipped(PlayerCharacter* player, uint32_t id)
	{
		if (!player || !player->baseProcess) return nullptr;
		ContChangesEntry* entry = player->baseProcess->GetWeaponInfo();
		TESForm* form = entry ? entry->type : nullptr;
		return form && form->refID == id && form->typeID == kFormType_TESObjectWEAP
			? static_cast<TESObjectWEAP*>(form) : nullptr;
	}

	bool Active()
	{
		return s_swing.stage != Stage::Idle;
	}

	void Reset(const PoseAdapter& pose)
	{
		const uint32_t serial = s_swing.serial;
		s_swing = {};
		++s_revision;
		Guard guard;
		if (serial && pose.release) pose.release(serial);
	}

	static bool QueryContext(TESObjectCELL* cell)
	{
		TES* tes = TES::GetSingleton();
		if (!tes || !cell || !cell->IsAttached()) return false;
		TESObjectCELL* queryCell = tes->currentInterior;
		if (!queryCell) {
			GridCellArray* grid = tes->gridCellArray;
			if (!grid || !grid->gridCells || !grid->gridSize || grid->gridSize > kMaximumGridSize) return false;
			uint32_t middle = grid->gridSize / 2;
			//0x458440 selects the center grid entry; 0x4ba490 indexes y + x * size
			queryCell = grid->gridCells[middle + middle * grid->gridSize];
		}
		if (!queryCell || !queryCell->IsAttached()) return false;
		//0x553ee0 can return no hit before casting when this cell has no havok world
		return ThisCall<void*>(0x4543C0, queryCell) != nullptr;
	}

	struct Candidate {
		uint32_t id = 0;
		Point point;
		float alignment = 0, distance = 0;
	};

	static bool Before(const Candidate& a, const Candidate& b)
	{
		return a.alignment > b.alignment
			|| (a.alignment == b.alignment && a.distance < b.distance);
	}

	static void Deliver(const Frame& frame, const Continuation& continuation)
	{
		const uint32_t serial = s_swing.serial, weaponID = s_swing.weaponID;
		PlayerCharacter* player = frame.player;
		TESObjectWEAP* weapon = Equipped(player, weaponID);
		if (!weapon || !continuation.Current()) return;
		//0x9a69c0 is cdecl(actor, weapon), returns reach in st0
		float reach = static_cast<float>(CdeclCall<double>(0x9A69C0, player, weapon));
		if (!continuation.Current()) return;
		if (!std::isfinite(reach) || reach <= 0 || reach > 4096) reach = 96;
		reach *= frame.reachMult;
		float aimLength = std::sqrt(frame.aimX * frame.aimX + frame.aimY * frame.aimY);
		if (!std::isfinite(reach) || !std::isfinite(aimLength) || aimLength < 0.001f) return;
		const float aimX = frame.aimX / aimLength, aimY = frame.aimY / aimLength;
		const float cone = std::cos(std::clamp(frame.coneDegrees, 0.0f, 180.0f) * 0.017453292f);
		TESObjectCELL* cell = player->parentCell;
		if (!QueryContext(cell) || !continuation.Current()) return;
		const uint32_t filter = VehicleFilterInfo(frame.mount, LAYER_CAMERAPICK);
		if (!continuation.Current()) return;
		uint32_t ids[kCandidateCapacity], count = 0;
		//0x96e290 returns process manager +0x80; 0x96a2d0 initializes its two-word tlist
		for (auto* node = ProcessManager::Get()->highActors.Head(); node; node = node->next)
			if (node->data && count < kCandidateCapacity) ids[count++] = node->data->refID;
		Candidate best[kRayLimit];
		unsigned bestCount = 0;
		for (uint32_t i = 0; i < count; ++i) {
			if (ids[i] == s_swing.riderRefID || ids[i] == s_swing.mountID) continue;
			Actor* actor = ActorByID(ids[i]);
			if (!actor || actor->GetDead() || actor->IsDeleted() || actor->parentCell != cell
				|| IsRegisteredVehicleActor(actor)) continue;
			Candidate candidate;
			candidate.id = ids[i];
			candidate.point = { actor->position.x, actor->position.y, actor->position.z + 60.0f };
			if (!Finite(candidate.point)) continue;
			float dx = candidate.point.x - frame.saddle.x, dy = candidate.point.y - frame.saddle.y;
			candidate.distance = std::sqrt(dx * dx + dy * dy);
			if (!std::isfinite(candidate.distance) || candidate.distance > reach
				|| std::fabs(candidate.point.z - frame.saddle.z) > reach + 80.0f) continue;
			candidate.alignment = candidate.distance < 1.0f ? 1.0f
				: (dx * aimX + dy * aimY) / candidate.distance;
			if (candidate.alignment < cone) continue;
			unsigned place = 0;
			while (place < bestCount && !Before(candidate, best[place])) ++place;
			if (place == kRayLimit) continue;
			if (bestCount < kRayLimit) ++bestCount;
			for (unsigned j = bestCount - 1; j > place; --j) best[j] = best[j - 1];
			best[place] = candidate;
		}
		if (!continuation.Current()) return;
		for (unsigned i = 0; i < bestCount; ++i) {
			if (player->parentCell != cell || !QueryContext(cell) || !continuation.Current()) return;
			float fraction = 1;
			UInt32 hitID = 0;
			bool complete = false;
			bool hit = SceneQueries::ProbeRay({},
				{ { frame.saddle.x, frame.saddle.y, frame.saddle.z },
					{ best[i].point.x, best[i].point.y, best[i].point.z }, filter, false },
				{ &fraction, &hitID, nullptr, nullptr, nullptr, nullptr, &complete });
			if (!continuation.Current()) return;
			if (!complete || !std::isfinite(fraction) || fraction < 0 || fraction > 1
				|| (hit && hitID != best[i].id)) continue;
			if (!Equipped(player, weaponID) || !continuation.Current()) return;
			Actor* target = ActorByID(best[i].id);
			if (!continuation.Current()) return;
			if (!target || target->GetDead() || target->IsDeleted() || target->parentCell != player->parentCell)
				continue;
			if (std::fabs(target->position.x - best[i].point.x) > 1.0f
				|| std::fabs(target->position.y - best[i].point.y) > 1.0f
				|| std::fabs(target->position.z + 60.0f - best[i].point.z) > 1.0f) continue;
			const uint32_t targetID = best[i].id;
			const float distance = best[i].distance;
			//0x899cb0 is thiscall(target, bool, projectile, char), retn 0x10; vanilla melee uses 0
			ThisCall(0x899CB0, player, target, uint8_t(0), static_cast<void*>(nullptr), uint8_t(0));
			if (!continuation.Current()) return;
			Log("mounted melee: hit serial %u target %08X distance %.0f reach %.0f",
				serial, targetID, distance, reach);
			return;
		}
		Log("mounted melee: missed serial %u candidates %u reach %.0f", serial, bestCount, reach);
	}

	static bool Left(const Frame& frame)
	{
		float delta = std::atan2(frame.aimX, frame.aimY) - frame.mount->rotation.z;
		delta = std::remainder(delta, 6.2831853f);
		return delta < -0.1745f;
	}

	static bool Start(const Frame& frame, const PoseAdapter& pose,
		const Continuation& continuation, uint32_t weaponID, bool left)
	{
		if (!Equipped(frame.player, weaponID) || !continuation.Current()) return false;
		const uint32_t serial = ++s_nextSerial ? s_nextSerial : ++s_nextSerial;
		const bool backward = !s_backward;
		s_swing = {};
		s_swing.stage = Stage::AwaitingPose;
		s_swing.serial = serial;
		s_swing.riderRefID = frame.player->refID;
		s_swing.mountID = frame.mount->refID;
		s_swing.weaponID = weaponID;
		s_swing.rideGeneration = continuation.ride.generation;
		bool admitted = pose.request(frame.player, serial, left, backward);
		if (!continuation.Current()) {
			if (s_revision == continuation.revision) Reset(pose);
			return false;
		}
		if (!admitted) {
			Reset(pose);
			return false;
		}
		s_backward = backward;
		Log("mounted melee: requested serial %u weapon %08X %s %s", serial,
			s_swing.weaponID, left ? "left" : "right", backward ? "backward" : "forward");
		return true;
	}

	void Update(const Frame& frame, const PoseAdapter& pose)
	{
		if (s_updating) return;
		Guard guard;
		if (!frame.eligible || frame.paused || !frame.player || !frame.mount || !frame.weapon
			|| !pose.request || !pose.read || !pose.release || !ValidTime(frame.dt)
			|| !Finite(frame.saddle) || !std::isfinite(frame.aimX) || !std::isfinite(frame.aimY)
			|| !std::isfinite(frame.reachMult) || frame.reachMult <= 0 || frame.reachMult > 4
			|| !std::isfinite(frame.coneDegrees) || frame.coneDegrees <= 0 || frame.coneDegrees > 180) {
			if (Active()) Reset(pose);
			return;
		}
		Continuation continuation { RideContinuation::Capture(frame.player),
			RideContinuation::Capture(frame.mount), RideContinuation::CapturePlayer(frame.mount), s_revision };
		const uint32_t weaponID = frame.weapon->refID;
		if (!continuation.Current() || frame.player->GetDead() || frame.mount->GetDead()
			|| !Equipped(frame.player, weaponID)) {
			if (Active()) Reset(pose);
			return;
		}
		if (Active() && (s_swing.riderRefID != frame.player->refID
			|| s_swing.mountID != frame.mount->refID || s_swing.weaponID != weaponID
			|| s_swing.rideGeneration != continuation.ride.generation)) {
			Reset(pose);
			return;
		}
		const bool left = Left(frame);
		if (!Active()) {
			if (frame.pressed) Start(frame, pose, continuation, weaponID, left);
			return;
		}
		PoseStatus status = pose.read(s_swing.serial);
		if (!continuation.Current()) {
			if (s_revision == continuation.revision) Reset(pose);
			return;
		}
		Tick tick = Advance(s_swing, status, frame.dt, frame.pressed, left, frame.bufferEnabled);
		if (tick.invalid) {
			Log("mounted melee: cancelled serial %u pose %u elapsed %.3f", s_swing.serial,
				static_cast<unsigned>(status.state), status.elapsed);
			Reset(pose);
			return;
		}
		if (tick.strike) {
			Deliver(frame, continuation);
			if (!continuation.Current()) {
				if (s_revision == continuation.revision) Reset(pose);
				return;
			}
		}
		if (tick.release) {
			pose.release(s_swing.serial);
			if (!continuation.Current()) {
				if (s_revision == continuation.revision) Reset(pose);
				return;
			}
		}
		if (tick.finished) {
			const bool buffered = s_swing.buffered, bufferedLeft = s_swing.bufferedLeft;
			s_swing = {};
			if (buffered) Start(frame, pose, continuation, weaponID, bufferedLeft);
		}
	}
}
