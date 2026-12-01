#ifndef BOARDING_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Config.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/VehicleImpactProfile.h"
#include "drivables/CoreState.h"
#include "drivables/OneBody.h"
#include "drivables/ParkedVehicles.h"
#include "drivables/PuncturedTyre.h"
#include "drivables/RestingVehicle.h"
#include "drivables/RiderAnim.h"
#include "drivables/Log.h"
#endif
#include "Boarding.h"
#include "dynamics/BoardingRock.h"
#include "drivables/DoorAnimation.h"
#include <cmath>
#include <cstring>

namespace Drivables::Boarding {
	constexpr unsigned kCapacity = 8;
	constexpr unsigned kAttempts = 7;
	static NiFixedString& LeanName()
	{
		static NiFixedString name = NiFixedString::Intern("##DrvLean");
		return name;
	}
	static NiFixedString& ChassisName()
	{
		static NiFixedString name = NiFixedString::Intern("Bip01");
		return name;
	}
	static NiFixedString* WheelNames()
	{
		static NiFixedString names[] = {NiFixedString::Intern("WheelFL"), NiFixedString::Intern("WheelFR"),
			NiFixedString::Intern("WheelRL"), NiFixedString::Intern("WheelRR"),
			NiFixedString::Intern("WheelR2L"), NiFixedString::Intern("WheelR2R")};
		return names;
	}

	struct WrittenNode {
		UInt32 identity = 0;
		NiTransform before, after;
	};

	struct Entry {
		UInt32 refID = 0, baseID = 0;
		BoardingRock::State spring;
		BoardingRock::Spring doorHeave, doorRoll;
		float doorRemaining = 0;
		float frequency = 1.8f;
		WrittenNode lean, wheels[6];
		unsigned count = 0;
		unsigned presented = 0;
		float smallestGain = 1;
		float peakTravel = 0, waitTime = 0;
		enum Direction {
			kChoose,
			kBoth,
			kRise,
			kSink
		} direction = kChoose;
		const char* blocked = "none";
		bool waiting = true;
		bool applied = false;

		void Clear()
		{
			refID = baseID = count = presented = 0;
			spring = {};
			doorHeave = doorRoll = {};
			doorRemaining = 0;
			smallestGain = 1;
			peakTravel = waitTime = 0;
			direction = kChoose;
			blocked = "none";
			waiting = true;
			applied = false;
		}
	};

	static Entry s_entries[kCapacity];
	struct Doors {
		UInt32 refID = 0, root = 0, nodes[4] = {};
		DoorAnimation::Closure closure;
	};
	static Doors s_doors[kCapacity];

	static void Copy(NiTransform& to, const NiTransform& from)
	{
		//the sdk assignment copies twelve floats and omits scale
		memcpy(&to, &from, sizeof(to));
	}

	static bool Finite(const NiTransform& t)
	{
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++)
				if (!std::isfinite(t.rotate.cr[r][c])) return false;
		return std::isfinite(t.translate.x) && std::isfinite(t.translate.y)
			&& std::isfinite(t.translate.z) && std::isfinite(t.scale) && t.scale > 0.001f;
	}

	static void Compose(const NiTransform& parent, const NiTransform& local, NiTransform& out)
	{
		//native transform product used by NiAVObject::UpdateWorldData; no sdk declaration
		ThisCall<NiTransform*>(0x62C250, const_cast<NiTransform*>(&parent), &out, &local);
	}

	static TESObjectREFR* Resolve(const Entry& entry)
	{
		TESForm* form = entry.refID ? LookupForm(entry.refID) : nullptr;
		TESObjectREFR* ref = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		return ref && ref->baseForm && ref->baseForm->refID == entry.baseID ? ref : nullptr;
	}

	static bool Eligible(const Config& c)
	{
		return c.oneBody && c.nodeWheels && UsesWheelWidthGuard(c)
			&& !c.bicycle && !c.motorcycle && !c.hoverBike && !c.boat && !c.fixedWing
			&& !c.livingMount && !c.deckPropulsion;
	}

	static Entry* Acquire(TESObjectREFR* vehicle)
	{
		if (!vehicle || !vehicle->baseForm || !OneBody::IsHull(vehicle->refID)) return nullptr;
		Config* config = ProfileForVehicle(vehicle);
		if (!config || !Eligible(*config) || !std::isfinite(config->mass) || config->mass <= 0
			|| !std::isfinite(config->dynamicsHalfTrack) || config->dynamicsHalfTrack <= 0) return nullptr;
		Entry* target = nullptr;
		for (auto& entry : s_entries) {
			if (entry.refID == vehicle->refID) {
				target = &entry;
				break;
			}
			if (!entry.refID && !target) target = &entry;
		}
		if (!target) return nullptr;
		target->refID = vehicle->refID;
		target->baseID = vehicle->baseForm->refID;
		target->frequency = config->rideFrequencyHz;
		return target;
	}

	void SeatChange(TESObjectREFR* vehicle, const NiVector3& seat, bool leaving)
	{
		Entry* target = Acquire(vehicle);
		if (!target) return;
		Config* config = ProfileForVehicle(vehicle);
		target->waiting = true;
		target->waitTime = 0;
		target->direction = Entry::kChoose;
		BoardingRock::SeatChange(target->spring, config->mass, seat.x, seat.y,
			(config->dynamicsFrontDistance + config->dynamicsRearDistance) * 0.5f,
			config->dynamicsHalfTrack, leaving);
		Log("boarding: %08X %s seat %.1f/%.1f vehicle mass %.0f", vehicle->refID,
			leaving ? "exit" : "enter", seat.x, seat.y, config->mass);
	}

	void DoorPose(TESObjectREFR* vehicle, float open, unsigned mask, unsigned present)
	{
		if (!vehicle || !std::isfinite(open)) return;
		auto root = vehicle->GetRefNiNode();
		if (!root) return;
		static NiFixedString names[] = {NiFixedString::Intern("DoorFL"), NiFixedString::Intern("DoorFR"),
			NiFixedString::Intern("DoorRL"), NiFixedString::Intern("DoorRR")};
		UInt32 nodes[4] = {};
		for (unsigned i = 0; i < 4; i++)
			if (mask & (1u << i)) {
				nodes[i] = (UInt32)root->GetObjectByName(&names[i]);
				if (!nodes[i]) present &= ~(1u << i);
			}
		mask &= present;
		Doors* doors = nullptr;
		for (auto& candidate : s_doors) {
			if (candidate.refID == vehicle->refID) {
				doors = &candidate;
				break;
			}
			if (!candidate.refID && !doors) doors = &candidate;
		}
		if (!doors) doors = &s_doors[0];
		if (doors->refID != vehicle->refID || doors->root != (UInt32)root) {
			*doors = {};
			doors->refID = vehicle->refID;
			doors->root = (UInt32)root;
		}
		//a side whose node was replaced starts its swing over, the sides not posed keep theirs
		for (unsigned i = 0; i < 4; i++)
			if ((mask & (1u << i)) && doors->nodes[i] != nodes[i]) {
				doors->closure.opened &= ~(1u << i);
				doors->nodes[i] = nodes[i];
			}
		unsigned closed = doors->closure.Update(open, mask, present);
		if (!doors->closure.opened) *doors = {};
		if (!closed) return;
		Entry* entry = Acquire(vehicle);
		if (!entry) return;
		auto config = ProfileForVehicle(vehicle);
		float weight = BoardingRock::Clamp(1200 / config->mass, 0.15f, 1.5f);
		unsigned count = 0;
		float side = 0;
		for (unsigned i = 0; i < 4; ++i)
			if (closed & (1u << i)) {
				++count;
				side += i & 1 ? 1.0f : -1.0f;
			}
		entry->doorHeave.velocity = BoardingRock::Clamp(entry->doorHeave.velocity - 80 * weight * count, -160, 160);
		entry->doorRoll.velocity = BoardingRock::Clamp(entry->doorRoll.velocity
				+ side * 72 * weight / config->dynamicsHalfTrack,
			-1.0f, 1.0f);
		entry->doorRemaining = 1.0f;
		Log("boarding: %08X door slam mask %u", vehicle->refID, closed);
	}

	static void RestoreNode(NiAVObject* node, WrittenNode& saved)
	{
		if (node && (UInt32)node == saved.identity
			&& !memcmp(&node->m_transformLocal, &saved.after, sizeof(saved.after)))
			Copy(node->m_transformLocal, saved.before);
	}

	void Restore()
	{
		for (auto& entry : s_entries) {
			if (!entry.applied) continue;
			entry.applied = false;
			TESObjectREFR* ref = Resolve(entry);
			auto root = ref ? ref->GetRefNiNode() : nullptr;
			auto lean = root ? root->GetObjectByName(&LeanName()) : nullptr;
			if (!lean || (UInt32)lean != entry.lean.identity) continue;
			RestoreNode(lean, entry.lean);
			for (unsigned w = 0; w < entry.count; w++)
				RestoreNode(lean->GetObjectByName(&WheelNames()[w]), entry.wheels[w]);
			UpdateSceneObject((UInt8*)lean);
		}
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		for (auto& entry : s_entries) {
			if (!entry.refID) continue;
			if (entry.waiting && entry.spring.remaining > 0) {
				auto bank = SessionForVehicle(entry.refID);
				bool transition = false;
				if (bank && (bank->transition.enteringCar || bank->transition.exitingCar)) {
					BankScope scope(bank);
					transition = CarAnim::SeatTransferPending(bank->carAnim, CurrentDriverActor());
				}
				if (transition) {
					entry.waitTime += dt;
					if (entry.waitTime >= 5) {
						Log("boarding: %08X cancelled, seat transfer timeout", entry.refID);
						entry.spring = {};
						entry.waiting = false;
					}
				} else entry.waiting = false;
			}
			if (!entry.waiting) BoardingRock::Update(entry.spring, dt, entry.frequency);
			if (entry.doorRemaining > 0) {
				entry.doorRemaining -= dt;
				if (entry.doorRemaining <= 0) entry.doorHeave = entry.doorRoll = {};
				else {
					BoardingRock::Step(entry.doorHeave, dt, 18.849556f);
					BoardingRock::Step(entry.doorRoll, dt, 18.849556f);
				}
			}
			if (entry.spring.remaining <= 0 && entry.doorRemaining <= 0) {
				Log("boarding: %08X settled, presented %u frames minimum gain %.3f peak travel %.3f last result %s",
					entry.refID, entry.presented, entry.smallestGain, entry.peakTravel, entry.blocked);
				entry.Clear();
			}
		}
	}

	static void Present(Entry& entry)
	{
		if (!entry.refID || entry.applied || ((entry.waiting || entry.spring.remaining <= 0) && entry.doorRemaining <= 0)) return;
		entry.blocked = "vehicle state";
		TESObjectREFR* vehicle = Resolve(entry);
		Config* c = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		if (!c || !Eligible(*c) || !vehicle->parentCell || vehicle->GetDisabled()
			|| vehicle->IsDeleted() || vehicle->IsDestroyed()
			|| OneBody::IsBumped(entry.refID) || IsUnoccupiedCoasting(entry.refID)) return;
		auto bank = SessionForVehicle(entry.refID);
		entry.blocked = "motion";
		if (bank && (bank->airborne || bank->rolloverPose.rollover || std::fabs(bank->planarMotion.speed) > 140)) return;
		entry.blocked = "body rig or slope";
		auto root = vehicle->GetRefNiNode();
		auto lean = root ? root->GetObjectByName(&LeanName()) : nullptr;
		auto chassis = lean ? lean->GetObjectByName(&ChassisName()) : nullptr;
		if (!lean || !chassis || chassis->m_parent != lean || lean->m_parent != root
			|| lean->m_collisionObject || !Finite(lean->m_transformWorld)
			|| !Finite(lean->m_transformLocal) || !Finite(root->m_transformWorld)
			|| (lean->m_flags & NiAVObject::kNiFlag_SaveExternalGeomData)
			|| root->WorldRotate().cr[2][2] < 0.95f) return;
		NiAVObject* wheels[6];
		NiTransform parentLocal[6], target[6], inverseLean;
		float rest[6], before[6], drop[6];
		float compressionRoom = BoardingRock::kTravel, droopRoom = BoardingRock::kTravel;
		entry.count = c->tandemRear ? 6 : 4;
		lean->m_transformWorld.GetInverse(inverseLean);
		entry.blocked = "wheel rig";
		for (unsigned w = 0; w < entry.count; w++) {
			wheels[w] = lean->GetObjectByName(&WheelNames()[w]);
			auto wheel = wheels[w];
			if (!wheel || !wheel->m_parent || wheel->m_collisionObject
				|| (wheel->m_flags & NiAVObject::kNiFlag_SaveExternalGeomData)
				|| !Finite(wheel->m_transformLocal) || !Finite(wheel->m_transformWorld)
				|| !Finite(wheel->m_parent->m_transformWorld)
				|| !PuncturedTyre::WheelRest(wheel, rest[w])) return;
			drop[w] = PuncturedTyre::CurrentDrop(wheel);
			before[w] = wheel->LocalTranslate().z + drop[w] - rest[w];
			float up = (w < 2 ? c->wheelTravelUpF : c->wheelTravelUpR) - before[w];
			float down = RestingVehicle::Droop(*c, w) + before[w];
			if (up < compressionRoom) compressionRoom = up;
			if (down < droopRoom) droopRoom = down;
			Compose(inverseLean, wheel->m_parent->m_transformWorld, parentLocal[w]);
		}
		if (entry.direction == Entry::kChoose) {
			entry.direction = Entry::kBoth;
			if (compressionRoom < BoardingRock::kTravel && compressionRoom < droopRoom)
				entry.direction = Entry::kRise;
			else if (droopRoom < BoardingRock::kTravel && droopRoom < compressionRoom)
				entry.direction = Entry::kSink;
		}
		float heave = (entry.waiting ? 0 : entry.spring.heave.position) + entry.doorHeave.position;
		if (entry.direction == Entry::kRise) heave = std::fabs(heave);
		else if (entry.direction == Entry::kSink) heave = -std::fabs(heave);
		NiTransform next, nextWorld;
		float gain = 1, peakTravel = 0;
		bool accepted = false;
		entry.blocked = "travel limits";
		for (unsigned attempt = 0; attempt < kAttempts; attempt++) {
			peakTravel = 0;
			float pitch = (entry.waiting ? 0 : entry.spring.pitch.position) * gain;
			float roll = ((entry.waiting ? 0 : entry.spring.roll.position) + entry.doorRoll.position) * gain;
			float cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(roll), sr = std::sin(roll);
			NiMatrix33 rotation(cp, 0, sp, sp * sr, cr, -cp * sr, -sp * cr, sr, cp * cr);
			Copy(next, lean->m_transformLocal);
			next.rotate.MultiplyMatrices(rotation);
			NiVector3 oldPivot(lean->LocalRotate().MultiplyVector(chassis->LocalTranslate().PS()));
			NiVector3 newPivot(next.rotate.MultiplyVector(chassis->LocalTranslate().PS()));
			next.translate.x += (oldPivot.x - newPivot.x) * next.scale;
			next.translate.y += (oldPivot.y - newPivot.y) * next.scale;
			next.translate.z += (oldPivot.z - newPivot.z) * next.scale;
			NiVector3 lift = WorldDeltaToLocal(root, {0, 0, heave * gain});
			next.translate.x += lift.x;
			next.translate.y += lift.y;
			next.translate.z += lift.z;
			Compose(root->m_transformWorld, next, nextWorld);
			if (!Finite(next) || !Finite(nextWorld)) break;
			float permitted = 1;
			for (unsigned w = 0; w < entry.count; w++) {
				NiTransform parent, inverseParent, moved;
				Compose(nextWorld, parentLocal[w], parent);
				parent.GetInverse(inverseParent);
				Compose(inverseParent, wheels[w]->m_transformWorld, target[w]);
				Compose(parent, wheels[w]->m_transformLocal, moved);
				NiVector3 d = {moved.translate.x - wheels[w]->WorldTranslate().x,
					moved.translate.y - wheels[w]->WorldTranslate().y, moved.translate.z - wheels[w]->WorldTranslate().z};
				float dx = target[w].translate.x - wheels[w]->LocalTranslate().x;
				float dy = target[w].translate.y - wheels[w]->LocalTranslate().y;
				float travel = target[w].translate.z + drop[w] - rest[w];
				float displacement = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
				if (displacement > peakTravel) peakTravel = displacement;
				float room = Finite(target[w]) ? BoardingRock::TravelGain(before[w], travel,
													 RestingVehicle::Droop(*c, w), w < 2 ? c->wheelTravelUpF : c->wheelTravelUpR,
													 std::sqrt(dx * dx + dy * dy), displacement)
											   : 0;
				if (room < permitted) permitted = room;
			}
			accepted = permitted >= 1;
			if (accepted) break;
			if (permitted <= 0) break;
			gain *= permitted * 0.98f;
		}
		if (!accepted) return;
		entry.lean.identity = (UInt32)lean;
		Copy(entry.lean.before, lean->m_transformLocal);
		Copy(entry.lean.after, next);
		Copy(lean->m_transformLocal, next);
		for (unsigned w = 0; w < entry.count; w++) {
			entry.wheels[w].identity = (UInt32)wheels[w];
			Copy(entry.wheels[w].before, wheels[w]->m_transformLocal);
			Copy(entry.wheels[w].after, target[w]);
			Copy(wheels[w]->m_transformLocal, target[w]);
		}
		entry.applied = true;
		entry.blocked = "presented";
		entry.presented++;
		if (peakTravel > entry.peakTravel) entry.peakTravel = peakTravel;
		if (gain < entry.smallestGain) entry.smallestGain = gain;
		UpdateSceneObject((UInt8*)lean);
		if (bank && bank->seatedRiderActive) {
			BankScope scope(bank);
			SyncSeatedRiderNode(vehicle);
		}
	}

	void Present()
	{
		for (auto& entry : s_entries) Present(entry);
	}
	void Reset()
	{
		Restore();
		for (auto& entry : s_entries) entry.Clear();
		for (auto& doors : s_doors) doors = {};
	}
}
