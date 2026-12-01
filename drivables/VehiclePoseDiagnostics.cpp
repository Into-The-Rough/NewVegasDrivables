#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "VehiclePoseDiagnostics.h"
#include "../dynamics/HoverDynamics.h"
#include "SceneApi.h"
#include "Log.h"

namespace Drivables::VehiclePoseDiagnostics
{
	static float peakRoll = 0;
	static float plopTimer = 0, plopMin = 0, plopMax = 0, plopStep = 0, plopPrev = 0;
	constexpr UInt8 kRigidBodyCollision = 1;

	void Observe(float dt, float rollDegrees, float preRailZ)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		float rdeg = fabsf(rollDegrees);
		if (rdeg > peakRoll) peakRoll = rdeg;
		if (plopTimer < 2.0f) {
			plopTimer += dt;
			float step = fabsf(preRailZ - plopPrev);
			if (plopTimer > 0.05f && step > plopStep) plopStep = step;
			if (preRailZ < plopMin) plopMin = preRailZ;
			if (preRailZ > plopMax) plopMax = preRailZ;
			if (plopTimer >= 2.0f)
				Log("evt: PLOP range %.1f maxstep %.2f", plopMax - plopMin, plopStep);
		}
		plopPrev = preRailZ;
	}

	void BeginMount()
	{
		plopTimer = 0;
		plopMin = 1000.0f;
		plopMax = -1000.0f;
		plopStep = 0;
		plopPrev = 0;
	}
	float PeakRoll() { return peakRoll; }
	void ClearPeakRoll() { peakRoll = 0; }

	void Trace(HoverPublicationState& state, TESObjectREFR* veh,
		bool hoverBike, const HoverDynamics::State& motion)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!veh || !hoverBike) return;
		if (state.publicationComplete) return;
		state.publicationFrames++;
		NiAVObject* root = (NiAVObject*)GetVehicleNode(veh);
		//cdecl char-name lookup preserves the controller palette before the node search
		NiAVObject* base = root ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)((UInt8*)root, "Base") : nullptr;
		NiAVObject* collisionNode = nullptr;
		if (root) {
			const char* names[] = { "Body", "HoverBikeBody", "Base", "RotControl" };
			for (int i = 0; i < 4 && !collisionNode; i++) {
				NiAVObject* candidate = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
					kAddr_GetObjectByName)((UInt8*)root, names[i]);
				if (candidate && candidate->m_collisionObject)
					collisionNode = candidate;
			}
			if (!collisionNode && root->m_collisionObject) collisionNode = root;
		}
		bhkNiCollisionObject* collision = collisionNode
			? collisionNode->m_collisionObject : nullptr;
		bhkWorldObject* wrapper = collision ? collision->worldObj : nullptr;
		hkpWorldObject* object = wrapper ? (hkpWorldObject*)wrapper->refObject : nullptr;
		if (!base || !collisionNode || !wrapper || !object || object->collisionType != kRigidBodyCollision) {
			if (!state.publicationMissingLogged) {
				state.publicationMissingLogged = true;
				Log("hoverglide: publish unavailable base %u node %u collision %u world %u body %u",
					base ? 1u : 0u, collisionNode ? 1u : 0u,
					collision ? 1u : 0u, wrapper ? 1u : 0u, object ? 1u : 0u);
			}
			if (state.publicationFrames >= 120) {
				state.publicationComplete = true;
				Log("hoverglide: publish timed out");
			}
			return;
		}
		hkVector4 bodyPosition;
		//virtual +0xd4 writes the caller vector, including transformed-body overrides
		((bhkRigidBody*)wrapper)->GetPosition(&bodyPosition);
		float hover = motion.height;
		float baseLocal = base->m_transformLocal.translate.z;
		float baseWorld = base->m_transformWorld.translate.z;
		float nodeWorld = collisionNode->m_transformWorld.translate.z;
		float bodyZ = bodyPosition.z * kGameUnitsPerHavok;
		if (!state.publicationValid) {
			state.publicationValid = true;
			state.publicationHover = hover;
			state.publicationBaseLocalZ = baseLocal;
			state.publicationBaseWorldZ = baseWorld;
			state.publicationNodeWorldZ = nodeWorld;
			state.publicationBodyZ = bodyZ;
			Log("hoverglide: publish baseline hover %.1f baseL %.1f baseW %.1f nodeW %.1f bodyZ %.1f",
				hover, baseLocal, baseWorld, nodeWorld, bodyZ);
			return;
		}
		float hoverDelta = hover - state.publicationHover;
		if (hoverDelta + 0.05f < state.publicationNext) return;
		Log("hoverglide: publish delta hover %.1f baseL %.1f baseW %.1f nodeW %.1f body %.1f",
			hoverDelta, baseLocal - state.publicationBaseLocalZ,
			baseWorld - state.publicationBaseWorldZ,
			nodeWorld - state.publicationNodeWorldZ,
			bodyZ - state.publicationBodyZ);
		state.publicationNext += 8.0f;
		if (state.publicationNext > 24.0f) {
			state.publicationComplete = true;
			Log("hoverglide: publish sampling complete");
		}
	}
}
