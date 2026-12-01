#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "Config.h"
#include "PuncturedTyre.h"
#include "RestingVehicleAccess.h"
#include "HorseCareAccess.h"
#include "HavokBodyApi.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "WheelClearanceQueries.h"
#include "Log.h"
#include "dynamics/TyreDeformation.h"
#include "dynamics/TruckStance.h"
#include <cmath>

namespace Drivables
{
	bool IsUnoccupiedCoasting(UInt32 vehRefID);
	namespace PuncturedTyre
	{
		constexpr int kParkedContactSlots = 64;
		constexpr float kParkedContactInterval = 0.2f;
		struct ParkedContact
		{
			UInt32 refID = 0;
			uintptr_t rigToken = 0;
			int wheel = 0;
			float flat = 0, target = 0, wait = 0;
			NiVector3 normal = { 0, 0, 1 };
		};
		static ParkedContact s_parkedContacts[kParkedContactSlots];
		static unsigned s_parkedContactCursor = 0;

		void ResetParked()
		{
			for (auto& entry : s_parkedContacts) entry = ParkedContact();
			s_parkedContactCursor = 0;
		}

		void ApplyParked(TESObjectREFR* vehicle, NiNode* rig, float flat, int wheel)
		{
			if (!vehicle || !rig || wheel < 0 || wheel >= 6 || AnySessionDriving(vehicle->refID)
				|| IsUnoccupiedCoasting(vehicle->refID)) return;
			ParkedContact* found = nullptr;
			ParkedContact* empty = nullptr;
			for (auto& entry : s_parkedContacts) {
				if (entry.refID == vehicle->refID && entry.wheel == wheel) { found = &entry; break; }
				if (!entry.refID && !empty) empty = &entry;
			}
			flat = TyreDeformation::Unit(flat);
			if (flat == 0) {
				if (found) *found = ParkedContact();
				Apply(rig, 0, 0, { 0, 0, 1 });
				return;
			}
			if (!found) found = empty;
			if (!found) { Apply(rig, flat, 0, { 0, 0, 1 }); return; }
			if (found->refID != vehicle->refID || found->rigToken != (uintptr_t)rig) {
				*found = ParkedContact();
				found->refID = vehicle->refID;
				found->rigToken = (uintptr_t)rig;
				found->wheel = wheel;
			}
			found->flat = flat;
			//the per-frame pass owns contact easing; the deflation job only advances flatness
			Blend(rig, flat, found->target, found->normal, 0);
		}

		void UpdateParked(float dt)
		{
			if (!std::isfinite(dt) || dt <= 0) return;
			bool queried = false;
			unsigned start = s_parkedContactCursor++ % kParkedContactSlots;
			for (unsigned i = 0; i < kParkedContactSlots; i++) {
				ParkedContact& entry = s_parkedContacts[(start + i) % kParkedContactSlots];
				if (!entry.refID) continue;
				unsigned mask = RestingVehicle::TyreMask(entry.refID);
				if (!(mask & (1 << entry.wheel))
					|| AnySessionDriving(entry.refID) || IsUnoccupiedCoasting(entry.refID)) {
					entry = ParkedContact();
					continue;
				}
				TESForm* form = LookupForm(entry.refID);
				TESObjectREFR* vehicle = form && form->typeID == kFormType_TESObjectREFR
					? (TESObjectREFR*)form : nullptr;
				NiNode* rig = vehicle && vehicle->parentCell
					? FindOnVehicle((NiAVObject*)GetVehicleNode(vehicle), entry.wheel) : nullptr;
				if (!rig || (uintptr_t)rig != entry.rigToken) {
					entry = ParkedContact();
					continue;
				}
				entry.wait -= dt;
				if (entry.wait <= 0 && !queried) {
					queried = true;
					entry.wait = kParkedContactInterval;
					NiVector3 point = rig->m_parent->m_transformWorld.translate;
					NiVector3 normal = { 0, 0, 0 };
					GroundProbePolicy policy;
					policy.visualWheelSupport = true;
					policy.axleZ = point.z;
					bool hit = std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z)
						&& SceneQueries::ProbeGroundSelected(RestingVehicle::QueryContext(),
						{ point, VehicleFilterInfo(vehicle, 37), vehicle,
							PlayerCharacter::GetSingleton(), &policy },
						{ &point.z, nullptr, nullptr, nullptr, nullptr, &normal });
					constexpr float kMinGroundNormalZ = 0.2f;
					entry.target = hit && normal.z > kMinGroundNormalZ
						? Contact(rig, entry.flat, point, normal) : 0;
					if (hit && normal.z > kMinGroundNormalZ) entry.normal = normal;
				}
				Blend(rig, entry.flat, entry.target, entry.normal, dt);
			}
		}
	}

	bool PuncturedTyre::SettleParked(TESObjectREFR* vehicle, const Config& c)
	{
		if (!vehicle) return false;
		NiAVObject* root = (NiAVObject*)GetVehicleNode(vehicle);
		if (!root || !FindTruckRig(root) || !c.oneBody || !c.tandemRear
			|| !UsesWheelWidthGuard(c)) return false;
		NiAVObject* wheels[6] = {};
		float rest[6], drop[6];
		TruckStance::Wheel input[6];
		UInt32 filter = VehicleFilterInfo(vehicle, 37);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		for (int w = 0; w < 6; w++) {
			wheels[w] = (NiAVObject*)FindWheelNode((UInt8*)root, kWheelNames6[w]);
			NiAVObject* wheel = wheels[w];
			if (!wheel || !wheel->m_parent || !WheelRest(wheel, rest[w])) return false;
			drop[w] = CurrentDrop(wheel);
			float radius = (w < 2 ? c.wheelRadF : c.wheelRadR) - drop[w];
			float width = w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR;
			WheelClearanceProbe probe;
			if (!MeasureWheelWidthClearance(wheel, vehicle, player, filter, radius, width, probe))
				return false;
			input[w].clearance = probe.clearance;
			input[w].travel = wheel->LocalTranslate().z + drop[w] - rest[w];
			input[w].axisZ = wheel->m_parent->WorldRotate().cr[2][2]
				* wheel->m_parent->m_transformWorld.scale;
			input[w].up = w < 2 ? c.wheelTravelUpF : c.wheelTravelUpR;
			input[w].down = w < 2 ? c.travelF : c.travelR;
		}
		TruckStance::Pose pose;
		if (!TruckStance::Solve(input, pose)) return false;
		//called only by the keyframed parked owner; publish one fully validated stance
		NiVector3 position = vehicle->position;
		position.z += pose.rootDelta;
		//setlocationonreference resets collision outside this bound; sdk setpos also resets collision
		constexpr float kWorldBound = 4096000.0f;
		if (!std::isfinite(position.x) || !std::isfinite(position.y)
			|| !std::isfinite(position.z) || fabsf(position.x) >= kWorldBound
			|| fabsf(position.y) >= kWorldBound) return false;
		UInt32 refID = vehicle->refID;
		for (int w = 0; w < 6; w++)
			wheels[w]->LocalTranslate().z = rest[w] + pose.travel[w] - drop[w];
		RestingVehicle::InvalidateTyreVisual(refID);
		//0x575830 takes a position pointer; 0x440460 copies it to local translation, both ret 4
		ThisCall<UInt32>(kAddr_SetLocationOnReference, vehicle, &position);
		ThisCall<void>(kAddr_NiNodeSetLocalTranslate, root, &position);
		UpdateSceneObject((UInt8*)root);
		Log("truck stance: %08X parked root delta %.2f wheel travel %.2f/%.2f/%.2f/%.2f/%.2f/%.2f",
			refID, pose.rootDelta, pose.travel[0], pose.travel[1], pose.travel[2],
			pose.travel[3], pose.travel[4], pose.travel[5]);
		return true;
	}

}
