#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "HoodDamageRuntime.h"
#include "HoodDamageAccess.h"
#include "BonnetProfiles.h"
#include "VehicleAddonParts.h"
#include "BonnetFlight.h"
#include "BonnetDebris.h"
#include "DoorDamageRuntime.h"
#include "Config.h"
#include "SceneApi.h"
#include "HavokBodyApi.h"
#include "dynamics/HavokBody.h"
#include "audio/CueApi.h"
#include "Log.h"
#include <map>
#include <cmath>
#include "drivables/VehicleDirt.h"
#include "drivables/LiveryParts.h"

namespace Drivables
{
	static std::map<UInt32, UInt8> s_hoodStateMap;
	static std::map<UInt32, UInt32> s_bonnetLatchOpened;

	UInt8 VehicleHoodState(UInt32 refID)
	{
		auto found = s_hoodStateMap.find(refID);
		return found != s_hoodStateMap.end() ? found->second : 0;
	}

	UInt8* FindHoodBone(TESObjectREFR* veh)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root) return nullptr;
		const auto* bonnet = VehicleAddonParts::FindBonnetProfile(DoorProfileID(veh));
		const auto* config = ProfileForVehicle(veh);
		if (!bonnet && config && config->qualifiedForms) return nullptr;
		const char* name = bonnet ? bonnet->node : "Hood";
		NiFixedString key = NiFixedString::Intern(name);
		NiAVObject* o = ((NiAVObject*)root)->GetObjectByName(&key);
		return o && o->GetNiNode() ? (UInt8*)o : nullptr;
	}

	bool HoodDamageEnabled(TESObjectREFR* veh)
	{
		Config* profile = ProfileForVehicle(veh);
		return profile && profile->hoodDamage;
	}

	bool MissingHood(UInt32 refID)
	{
		auto state = s_hoodStateMap.find(refID);
		return state != s_hoodStateMap.end() && state->second == 2;
	}

	void ApplyHoodPose(TESObjectREFR* veh, UInt8 state, float angle)
	{
		UInt8* hood = FindHoodBone(veh);
		if (!hood) return;
		((NiAVObject*)hood)->m_transformLocal.scale = state == 2 ? 0.001f : 1.0f;
		float a = state == 1 ? -angle : 0;
		float ca = cosf(a), sa = sinf(a);
		float* m = ((NiAVObject*)hood)->m_transformLocal.rotate;
		m[0] = ca; m[1] = 0; m[2] = sa; m[3] = 0; m[4] = 1;
		m[5] = 0; m[6] = -sa; m[7] = 0; m[8] = ca;
		UpdateSceneObject(hood);
	}

	void TearHood(TESObjectREFR* veh, float velWX, float velWY)
	{
		if (!veh || !HoodDamageEnabled(veh)) return;
		if (ProfileForVehicle(veh)->qualifiedForms && !VehicleAddonParts::FindBonnetProfile(DoorProfileID(veh))) return;
		if (const auto* bonnet = VehicleAddonParts::FindBonnetProfile(DoorProfileID(veh))) {
			auto found = s_hoodStateMap.find(veh->refID);
			if (found != s_hoodStateMap.end() && found->second == 2) return;
			auto hood = (NiAVObject*)FindHoodBone(veh);
			if (!hood) return;
			NiTransform pose = hood->m_transformWorld;
			//the sdk transform copy omits scale
			pose.scale = hood->m_transformWorld.scale;
			const float* offset = bonnet->centerOffset;
			const NiMatrix33& m = pose.rotate;
			pose.translate.x += pose.scale * (m.cr[0][0]*offset[0] + m.cr[0][1]*offset[1] + m.cr[0][2]*offset[2]);
			pose.translate.y += pose.scale * (m.cr[1][0]*offset[0] + m.cr[1][1]*offset[1] + m.cr[1][2]*offset[2]);
			pose.translate.z += pose.scale * (m.cr[2][0]*offset[0] + m.cr[2][1]*offset[1] + m.cr[2][2]*offset[2]);
			NiVector3 velocity(0, 0, 0);
			NiVector3 angular(0, 0, 0);
			auto ride = HoodDamageAccess::RideFor(veh->refID);
			if (ride.driving) {
				UInt8* wrapper = nullptr;
				NiAVObject* root = nullptr;
				auto body = (hkpRigidBody*)HkResolveBody(veh, &wrapper, &root);
				if (body) {
					velocity = NiVector3(body->motion.linVelocity.x,
						body->motion.linVelocity.y, body->motion.linVelocity.z);
					angular = NiVector3(body->motion.angVelocity.x,
						body->motion.angVelocity.y, body->motion.angVelocity.z);
				}
			}
			auto car = (NiAVObject*)GetVehicleNode(veh);
			if (!car) return;
			const NiMatrix33& axes = car->WorldRotate();
			float units = HavokBody::kVelScale * s_hkImpScale;
			float forward = (velocity.x * axes.cr[0][0] + velocity.y * axes.cr[1][0]
				+ velocity.z * axes.cr[2][0]) / units;
			auto launch = BonnetFlight::ForSpeed(forward);
			launch.up *= bonnet->liftScale;
			velocity.x += axes.cr[0][0] * launch.forward * units;
			velocity.y += axes.cr[1][0] * launch.forward * units;
			velocity.z += (axes.cr[2][0] * launch.forward + launch.up) * units;
			//world-space angular velocity follows the car's hinge axis, not the flapping normal
			angular.x += axes.cr[0][1] * launch.tumble + axes.cr[0][0] * BonnetFlight::kRoll;
			angular.y += axes.cr[1][1] * launch.tumble + axes.cr[1][0] * BonnetFlight::kRoll;
			angular.z += axes.cr[2][1] * launch.tumble + axes.cr[2][0] * BonnetFlight::kRoll;
			UInt32 id = veh->refID;
			const UInt32 base = veh->baseForm->refID;
			UInt8 prior = found == s_hoodStateMap.end() ? 0 : found->second;
			char sound[96];
			strcpy_s(sound, ProfileForVehicle(veh)->sndHoodTear);
			s_hoodStateMap[id] = 2;
			NoteSeenVehicle(id);
			ApplyHoodPose(veh, 2, 0);
			TESForm* currentForm = LookupForm(id);
			auto currentState = s_hoodStateMap.find(id);
			if (currentForm != veh || currentForm->typeID != kFormType_TESObjectREFR
				|| !veh->baseForm || veh->baseForm->refID != base || GetVehicleNode(veh) != (UInt8*)car
				|| currentState == s_hoodStateMap.end() || currentState->second != 2) return;
			bool spawned = BonnetDebris::Spawn(veh, bonnet->propLow, pose, velocity, angular);
			if (!spawned) {
				TESForm* form = LookupForm(id);
				auto current = s_hoodStateMap.find(id);
				if (form == veh && form->typeID == kFormType_TESObjectREFR
					&& current != s_hoodStateMap.end() && current->second == 2) {
					s_hoodStateMap[id] = prior;
					ApplyHoodPose((TESObjectREFR*)form, prior, 0.15f);
				}
				HoodDamageAccess::ResetTearTimer(id);
				Log("bonnet: detach deferred for %08X", id);
				return;
			}
			PlayVehicleSound(sound);
			s_bonnetLatchOpened.erase(id);
			return;
		}
		UInt8& state = s_hoodStateMap[veh->refID];
		if (state == 2) return;
		state = 2;
		UInt8* hood = FindHoodBone(veh);
		float wx = veh->position.x, wy = veh->position.y, wz = veh->position.z + 80.0f;
		if (hood) {
			const NiVector3& w = ((NiAVObject*)hood)->WorldTranslate();
			wx = w.x; wy = w.y; wz = w.z + 6.0f;
		}
		ApplyHoodPose(veh, 2, 0);
		NoteSeenVehicle(veh->refID);
		UInt32 hoodFormID = HoodDamageAccess::LegacyPropFormID();
		TESForm* hf = hoodFormID ? LookupForm(hoodFormID) : nullptr;
		TESObjectREFR* ref = hf ? ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*,
			UInt32, UInt32, UInt32, float))kAddr_PlaceAtMe)(veh, hf, 1, 0, 0, 0) : nullptr;
		if (ref) {
			MoveToRefRaw(ref, nullptr, wx, wy, wz);
			VehicleDirt::Inherit(ref->refID, veh->refID);
			LiveryParts::Apply(ref, veh);
			UInt8* worldObj = nullptr;
			NiAVObject* rt = nullptr;
			UInt8* body = HkResolveBody(ref, &worldObj, &rt);
			if (body && worldObj) {
				((hkpRigidBody*)body)->UpdateMotion();
				float massInv = ((hkpRigidBody*)body)->motion.bodyMassInv;
				float mass = massInv > 0 ? 1.0f / massInv : 25.0f;
				float scale = mass * 0.0699219f * s_hkImpScale;
				__declspec(align(16)) float imp[4] = { velWX * 0.9f * scale,
					velWY * 0.9f * scale, 260.0f * scale, 0 };
				ThisCall<void>(kFunc_ApplyLinearImpulse, worldObj, &imp);
			}
			Log("hood: torn off %08X, prop %08X at %.0f/%.0f/%.0f vel %.0f/%.0f",
				veh->refID, ref->refID, wx, wy, wz, velWX, velWY);
		}
		else Log("hood: torn off %08X, prop form missing %08X", veh->refID, hoodFormID);
		Config* p = ProfileForVehicle(veh);
		PlayVehicleSound(p ? p->sndHoodTear : HoodDamageAccess::DefaultTearSound());
	}

	void ApplyHoodShot(TESObjectREFR* veh)
	{
		UInt8& state = s_hoodStateMap[veh->refID];
		if (state == 2) return;
		const auto* bonnet = VehicleAddonParts::FindBonnetProfile(DoorProfileID(veh));
		if (state == 0) {
			state = 1;
			if (bonnet && bonnet->latchGraceMs) s_bonnetLatchOpened[veh->refID] = GetTickCount();
			HoodDamageAccess::ResetTearTimer(veh->refID);
			NoteSeenVehicle(veh->refID);
			Log("hood: latch shot open on %08X", veh->refID);
			ApplyHoodPose(veh, 1, 0.15f);
		}
		else {
			auto opened = s_bonnetLatchOpened.find(veh->refID);
			if (bonnet && opened != s_bonnetLatchOpened.end()
				&& GetTickCount() - opened->second < bonnet->latchGraceMs) return;
			auto ride = HoodDamageAccess::RideFor(veh->refID);
			bool driven = ride.driving;
			TearHood(veh, driven ? ride.velocityX*70.0f : 0, driven ? ride.velocityY*70.0f : 0);
		}
	}

	bool HoodHitCheck(TESObjectREFR* veh, const NiVector3& pos)
	{
		if (!veh || !veh->baseForm || !HoodDamageEnabled(veh)) return false;
		//these panels need the incoming shot, not the shell's contact point
		if (VehicleAddonParts::FindBonnetProfile(DoorProfileID(veh))) return false;
		auto hood = (NiAVObject*)FindHoodBone(veh);
		if (!hood) return false;
		const NiVector3& w = hood->WorldTranslate();
		float dx = pos.x - w.x, dy = pos.y - w.y, dz = pos.z - w.z;
		if (dx*dx + dy*dy + dz*dz > 110.0f*110.0f || dz < -25.0f) return false;
		ApplyHoodShot(veh);
		return true;
	}

	namespace HoodDamage
	{
		void Forget(UInt32 refID)
		{
			s_hoodStateMap.erase(refID);
			s_bonnetLatchOpened.erase(refID);
		}

		template <typename T>
		static void TransferMap(std::map<UInt32, T>& values, UInt32 source, UInt32 destination)
		{
			auto found = values.find(source);
			if (found == values.end()) return;
			values[destination] = found->second;
			values.erase(found);
		}

		void Transfer(UInt32 source, UInt32 destination)
		{
			TransferMap(s_hoodStateMap, source, destination);
			TransferMap(s_bonnetLatchOpened, source, destination);
		}

		void ResetLatches() { s_bonnetLatchOpened.clear(); }

		UInt32 Clear(UInt32* refs, UInt32 capacity)
		{
			UInt32 count = 0;
			for (auto& entry : s_hoodStateMap)
				if (entry.second && count < capacity) refs[count++] = entry.first;
			s_hoodStateMap.clear();
			return count;
		}

		void Crash(State& state, TESObjectREFR* veh, UInt32 vehicleID,
			float appliedDamage, float velocityX, float velocityY)
		{
			if (HoodDamageEnabled(veh)) {
				UInt8& hs = s_hoodStateMap[vehicleID];
				if (appliedDamage > 60.0f && hs != 2 && FindHoodBone(veh))
					TearHood(veh, velocityX * 70.0f, velocityY * 70.0f);
				else if (appliedDamage > 20.0f && hs == 0 && FindHoodBone(veh)) {
					hs = 1;
					state.tearTimer = 0;
					Log("hood: latch popped by crash (dmg %.0f)", appliedDamage);
				}
			}
		}

		void Update(State& state, const Frame& frame)
		{
			TESObjectREFR* veh = frame.vehicle;
			float dt = frame.dt;
			if (HoodDamageEnabled(veh)) {
				auto hi = s_hoodStateMap.find(frame.vehicleID);
				if (hi != s_hoodStateMap.end() && hi->second == 1) {
					float spd = frame.speed;
					state.flutterPhase += dt * (6.0f + spd * 0.8f);
					float amp = 0.10f + fminf(spd * 0.012f, 0.35f);
					ApplyHoodPose(veh, 1, 0.12f + amp * 0.5f * (1.0f + sinf(state.flutterPhase)));
					if (spd > 12.0f) {
						state.tearTimer += dt;
						if (state.tearTimer > 3.5f) {
							state.tearTimer = 0;
							Log("bonnet: wind tear attempt %08X speed %.1f m/s", frame.vehicleID, spd);
							TearHood(veh, frame.velocityX * 70.0f, frame.velocityY * 70.0f);
						}
					}
					else state.tearTimer = fmaxf(0, state.tearTimer - dt * 0.5f);
				}
			}
		}
	}
}
