#pragma once
#include "../drivables/RoadsideFx.h"

namespace Drivables::RoadsideFx { void Warm() {} }
namespace Drivables::RoadsideSigns {
 static TESObjectREFR* recoveredOwner=nullptr;
 TESObjectREFR* ResolveContact(std::uintptr_t,std::uintptr_t,std::uintptr_t,unsigned,const float*) {return recoveredOwner;}
}

namespace Drivables
{
	struct DestructibleSpec { float breakEnergyKJ = .3f, impactWorkKJ = .05f; } propSpec;
	struct PropImpactResult {
		const DestructibleSpec* spec = nullptr;
		bool broke = false, accepted = false;
		float workKJ = 0;
	};
	static TESObjectREFR* propOwner = nullptr;
	static UInt8* propBody = nullptr;
	static unsigned propQueries = 0, propAttempts = 0, propBreaks = 0, propActor = 0, propGiveBacks = 0;
	static float propEnergy = 0;
	static bool propListed = true, propPending = false, propPreparing = false;
	static void (*onPropBreak)() = nullptr;
	static UInt32 VehicleFilterInfo(TESObjectREFR*, UInt8 layer) { return layer; }
	static bool ProbeRay(float,float,float,float,float,float,UInt32,float* fraction,
		UInt32* actor,TESObjectREFR** owner,int*,UInt8** body,NiVector3*,bool skip) {
		assert(!skip);
		++propQueries; *fraction = .5f; *actor = propActor; *owner = propOwner; *body = propBody;
		return propBody != nullptr;
	}
	static PropImpactResult DestroyRoadsideProp(TESObjectREFR*,float energy, const RoadsideFx::Impact* impact) {
		assert(impact && std::isfinite(impact->speed) && impact->speed >= 0);
		++propAttempts; propEnergy = energy;
		if (!propListed || propPending) return {};
		if (energy < propSpec.breakEnergyKJ) return {&propSpec, false, false, 0};
		++propBreaks; propPending = true;
		if (onPropBreak) onPropBreak();
		//a sign whose replacement is still loading is accepted without breaking yet
		return {&propSpec, !propPreparing, true, propSpec.impactWorkKJ};
	}
	//the native impulse divides by the captured inverse mass, the body takes it times its own
	static void HkApplySpeedChange(UInt8* worldObject, float massInv, float x, float y, float z)
	{
		assert(worldObject && massInv > 0 && std::isfinite(x) && std::isfinite(y) && std::isfinite(z));
		++propGiveBacks;
		auto body = (hkpRigidBody*)worldObject;
		float scale = HavokBody::kVelScale * 70 * s_hkImpScale / massInv * body->motion.bodyMassInv;
		body->motion.linVelocity.x += x * scale;
		body->motion.linVelocity.y += y * scale;
		body->motion.linVelocity.z += z * scale;
	}
}
