#ifndef SWEEPER_COLLECTION_TEST
#include "nvse/GameObjects.h"
#include "SweeperCollection.h"
#include "VehicleCargo.h"
#include "VehicleProfiles.h"
#include "VehicleServiceQuery.h"
#include "RideContinuation.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "HavokBodyApi.h"
#include "SpawnRetirement.h"
#include "HudApi.h"
#include "Log.h"
#endif
#include <cmath>

namespace Drivables::SweeperCollection
{
	constexpr unsigned kCandidates = 128, kCellVisits = 8192, kPickups = 4, kProbes = 16;
	constexpr float kRadius = 100, kCapacity = 100, kItemWeight = 2, kItemSize = 40;
	static UInt32 s_vehicle;
	static unsigned s_generation, s_collected, s_cursor;
	static bool s_busy, s_full;
	static float s_poll, s_feedback;

	void Reset()
	{
		++s_generation;
		s_vehicle = s_collected = s_cursor = 0;
		s_poll = s_feedback = 0;
		s_full = false;
	}

	static bool Near(const NiVector3& a, const NiVector3& b)
	{
		float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
		return x * x + y * y + z * z <= kRadius * kRadius;
	}

	static TESObjectREFR* Resolve(UInt32 id)
	{
		TESForm* form = LookupForm(id);
		if (!form || !form->GetIsReference()) return nullptr;
		auto* ref = static_cast<TESObjectREFR*>(form);
		return ref->IsDeleted() || ref->IsTaken() || ref->GetDisabled() ? nullptr : ref;
	}

	static unsigned Snapshot(TESObjectREFR* vehicle, const NiVector3& intake, UInt32 (&ids)[kCandidates])
	{
		TESObjectCELL* parent = vehicle->parentCell;
		if (!parent) return 0;
		TESObjectCELL* cells[5] = { parent };
		unsigned cellCount = 1, count = 0;
		if (parent->worldSpace) {
			for (unsigned corner = 0; corner < 4; ++corner) {
				NiVector3 point(intake.x + (corner & 1 ? kRadius : -kRadius),
					intake.y + (corner & 2 ? kRadius : -kRadius), intake.z);
				TESObjectCELL* cell = parent->worldSpace->GetCellAtPos(point.PS());
				bool seen = !cell;
				for (unsigned i = 0; i < cellCount; ++i) seen |= cells[i] == cell;
				if (!seen) cells[cellCount++] = cell;
			}
		}
		for (unsigned i = 0; i < cellCount && count < kCandidates; ++i) {
			TESObjectCELL* cell = cells[i];
			if (!cell->IsAttached()) continue;
			cell->RefLockEnter();
			unsigned visits = 0;
			for (auto iter = cell->objectList.Begin(); iter && visits++ < kCellVisits; ++iter) {
				TESObjectREFR* ref = iter.Get();
				if (!ref || !ref->baseForm || ref->baseForm->typeID != kFormType_TESObjectMISC
					|| ref->IsDeleted() || ref->IsTaken() || ref->GetDisabled()) continue;
				//the native scene getter does not dispatch; physics props can have stale refr positions
				NiNode* node = ref->GetNiNode_v();
				if (node && Near(node->m_transformWorld.translate, intake)) ids[count++] = ref->refID;
				if (count == kCandidates) break;
			}
			cell->RefLockLeave();
		}
		return count;
	}

	static bool Eligible(TESObjectREFR* ref, PlayerCharacter* player, const NiVector3& intake,
		NiVector3& position, SInt32& count, float& weight)
	{
		if (!ref || ref == player->grabbedRef || !ref->baseForm
			|| ref->baseForm->typeID != kFormType_TESObjectMISC
			|| ref->IsPersistentOrQuestItem() || ref->BaseIsQuestItem()) return false;
		auto* item = static_cast<TESObjectMISC*>(ref->baseForm);
		if (item->scriptable.script || !ref->IsOwnedByActor(player, true)) return false;
		weight = item->weight.weight;
		if (!std::isfinite(weight) || weight < 0 || weight > kItemWeight) return false;
		NiNode* node = ref->GetNiNode_v();
		if (!node || !Near(node->m_transformWorld.translate, intake)) return false;
		float scale = fabsf(node->m_transformWorld.scale);
		if (!std::isfinite(scale) || scale <= 0) return false;
		float largest = 0;
		for (unsigned axis = 0; axis < 3; ++axis) {
			float size = (item->bounds[axis + 3] - item->bounds[axis]) * scale;
			if (size < 0 || size > kItemSize) return false;
			largest = fmaxf(largest, size);
		}
		if (largest <= 0) return false;
		count = ref->extraDataList.GetCount();
		if (count <= 0) return false;
		position = node->m_transformWorld.translate;
		return true;
	}

	static bool ClearPath(TESObjectREFR* vehicle, TESObjectREFR* item,
		const NiVector3& intake, const NiVector3& position)
	{
		SceneQueries::Context context;
		UInt8* worldObject = nullptr;
		NiAVObject* root = nullptr;
		context.driveBody = HkResolveBody(vehicle, &worldObject, &root);
		SceneQueries::RayRequest request { intake, position, VehicleFilterInfo(vehicle, LAYER_CLUTTER) };
		float fraction = 1;
		bool complete = false;
		TESObjectREFR* hit = nullptr;
		bool blocked = SceneQueries::ProbeRay(context, request,
			{ &fraction, nullptr, &hit, nullptr, nullptr, nullptr, &complete });
		return complete && (!blocked || hit == item);
	}

	void Update(TESObjectREFR* vehicle, float dt, bool active)
	{
		if (s_busy) return;
		if (!vehicle || !active) {
			Reset();
			return;
		}
		if (s_vehicle != vehicle->refID) {
			Reset();
			s_vehicle = vehicle->refID;
		}
		if (!std::isfinite(dt) || dt <= 0) return;
		dt = fminf(dt, 0.2f);
		s_feedback = fmaxf(0, s_feedback - dt);
		s_poll -= dt;
		if (s_poll > 0) return;
		s_poll = 0.2f;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return;
		const auto ride = RideContinuation::Capture(player);
		const auto service = VehicleServiceQuery::Capture(vehicle);
		const unsigned generation = s_generation;
		const UInt32 world = SpawnedActorWorld();
		NiNode* root = reinterpret_cast<NiNode*>(GetVehicleNode(vehicle));
		if (!root) return;
		static NiFixedString brushName = NiFixedString::Intern("SweepBrush");
		NiAVObject* brush = root->GetObjectByName(&brushName);
		if (!brush) return;
		const NiVector3 intake = brush->m_transformWorld.translate;
		if (!std::isfinite(intake.x) || !std::isfinite(intake.y) || !std::isfinite(intake.z)) return;
		TESForm* vehicleBase = vehicle->baseForm;
		auto current = [&]() {
			if (!(generation == s_generation && world == SpawnedActorWorld()
				&& RideContinuation::Current(ride) && VehicleServiceQuery::Current(service)
				&& PlayerCharacter::GetSingleton() == player && vehicle->baseForm == vehicleBase
				&& GetVehicleNode(vehicle) == reinterpret_cast<UInt8*>(root))) return false;
			NiAVObject* liveBrush = root->GetObjectByName(&brushName);
			return liveBrush == brush && brush->m_transformWorld.translate.x == intake.x
				&& brush->m_transformWorld.translate.y == intake.y && brush->m_transformWorld.translate.z == intake.z;
		};
		Config* config = ProfileForVehicle(vehicle);
		if (!config || !std::isfinite(config->cargoLimit) || config->cargoLimit <= 0) return;
		const float limit = fminf(kCapacity, config->cargoLimit);
		//the sdk base-form getter is unlinked; this native reference getter is also used by 0x574b30
		if (!ThisCall<TESContainer*>(0x55D310, vehicle)) return;
		UInt32 ids[kCandidates];
		unsigned candidates = Snapshot(vehicle, intake, ids), picked = 0, probes = 0;
		if (!candidates && !s_full && !s_collected) return;
		bool noRoom = false;
		float stored = 0;
		if (!VehicleCargoWeight(vehicle, stored) || !current()) return;
		if (!std::isfinite(stored) || stored < 0) return;
		const unsigned first = candidates ? s_cursor % candidates : 0;
		for (unsigned i = 0; i < candidates && picked < kPickups && probes < kProbes && stored < limit; ++i) {
			unsigned index = (first + i) % candidates;
			s_cursor = index + 1;
			UInt32 id = ids[index];
			TESObjectREFR* ref = Resolve(id);
			NiVector3 position;
			SInt32 count = 0;
			float weight = 0;
			if (!Eligible(ref, player, intake, position, count, weight)) continue;
			if (double(stored) + double(weight) * count > limit + 0.001) {
				noRoom = true;
				continue;
			}
			TESForm* base = ref->baseForm;
			++probes;
			bool clear = ClearPath(vehicle, ref, intake, position);
			if (!current()) return;
			if (!clear) continue;
			if (!VehicleCargoWeight(vehicle, stored) || !current()) return;
			if (!std::isfinite(stored) || stored < 0) return;
			if (Resolve(id) != ref || ref->baseForm != base) continue;
			const NiVector3 probed = position;
			if (!Eligible(ref, player, intake, position, count, weight)
				|| position.x != probed.x || position.y != probed.y || position.z != probed.z) continue;
			if (double(stored) + double(weight) * count > limit + 0.001) { noRoom = true; continue; }
			//0x5512f0 transfers the complete stack, then retires its world reference in this order
			ThisCall(0x574B30, vehicle, ref, count, false, false);
			//pickup events can end the ride; finish only this consumed reference in the same world
			if (world != SpawnedActorWorld()) return;
			if (LookupForm(id) == ref && ref->baseForm == base) ThisCall(0x572230, ref);
			if (!current()) return;
			++picked;
			s_collected += count;
			if (!VehicleCargoWeight(vehicle, stored) || !current()) return;
			if (!std::isfinite(stored) || stored < 0) return;
		}
		bool full = stored >= limit || (noRoom && !picked);
		if (full && !s_full) {
			CornerMessage(stored >= limit ? "Sweeper storage full. Empty its cargo to keep collecting."
				: "Sweeper: not enough cargo space for nearby junk. Empty its storage.");
			Log("sweeper: cargo blocked ref=%08X weight=%.2f limit=%.2f", s_vehicle, stored, limit);
		} else if (s_collected && s_feedback == 0) {
			Log("sweeper: collected=%u ref=%08X weight=%.2f limit=%.2f", s_collected, s_vehicle, stored, limit);
			s_collected = 0;
			s_feedback = 1.25f;
		}
		s_full = full;
	}
}
