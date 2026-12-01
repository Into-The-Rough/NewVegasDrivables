#pragma once

class TESObjectREFR;
class hkpRigidBody;

namespace Drivables::SupportEnergyDiagnostics
{
	enum Part { kBetween, kOther, kSprings, kStops, kDrive, kAssist, kCount };
	struct Wheel {
		unsigned index = 0;
		float dt = 0, compression = 0, rawRate = 0, filteredRate = 0;
		float preload = 0, elastic = 0, damper = 0, force = 0, potential = 0;
		float gap = 0, recoveryAllowed = 0, lead = 0, allowed = 0;
		float before = 0, after = 0, impulse = 0, road = 0;
		float softness = 0, stiffness = 0, stopDamping = 0;
		float contactOffset = 0, refinedRise = 0, normal[3] = {};
		float tyreDeflection = 0;
	};
	void TraceWheel(const Wheel& wheel);
	void Begin(TESObjectREFR* vehicle, hkpRigidBody* body, float dt);
	void Observe(Part part);
	void Reset();
}
