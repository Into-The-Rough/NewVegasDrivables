#ifndef OCCUPANT_SWAY_TEST
#include "nvse/GameForms.h"
#include "drivables/SceneApi.h"
#include "drivables/RiderArmIK.h"
#include "drivables/Log.h"
#include "drivables/Config.h"
#endif
#include "OccupantSway.h"
#include "dynamics/RiderIK.h"
#include <cstring>

namespace Drivables::OccupantSway
{
	bool Eligible(const Config& c)
	{
		return c.oneBody && UsesWheelWidthGuard(c) && !c.boat && !c.fixedWing
			&& !c.hoverBike && !c.livingMount && !c.deckPropulsion && !c.standingRider;
	}

	static NiFixedString* Names()
	{
		static NiFixedString names[] = { NiFixedString::Intern("Bip01 Spine1"),
			NiFixedString::Intern("Bip01 L UpperArm"), NiFixedString::Intern("Bip01 L Forearm"), NiFixedString::Intern("Bip01 L Hand"),
			NiFixedString::Intern("Bip01 R UpperArm"), NiFixedString::Intern("Bip01 R Forearm"), NiFixedString::Intern("Bip01 R Hand") };
		return names;
	}

	static bool Finite(const NiMatrix33& m)
	{
		for (unsigned r = 0; r < 3; r++) for (unsigned c = 0; c < 3; c++)
			if (!std::isfinite(m.cr[r][c])) return false;
		return true;
	}

	void Restore(State& state, NiNode* root)
	{
		if (!state.applied) return;
		state.applied = false;
		if (!root || (UInt32)root != state.root) return;
		for (unsigned i = 0; i < kBones; i++) {
			auto node = root->GetObjectByName(&Names()[i]);
			if (node && (UInt32)node == state.bones[i].identity
				&& !memcmp(&node->LocalRotate(), &state.bones[i].after, sizeof(NiMatrix33)))
				node->LocalRotate() = state.bones[i].before;
		}
		UpdateSceneObject((UInt8*)root);
	}

	bool Apply(State& state, NiNode* root, NiAVObject* vehicleFrame, bool driver, bool forwardY)
	{
		Restore(state, root);
		state.diagnostic = {};
		auto& diagnostic = state.diagnostic;
		diagnostic.result = Result::InvalidFrame;
		if (!root || !vehicleFrame || !Finite(vehicleFrame->WorldRotate())
			|| !std::isfinite(vehicleFrame->m_transformWorld.scale) || vehicleFrame->m_transformWorld.scale <= 0.001f) return false;
		float pitch = state.motion.pitch.position, roll = state.motion.roll.position;
		if (forwardY) { pitch = state.motion.roll.position; roll = state.motion.pitch.position; }
		diagnostic.result = std::isfinite(pitch) && std::isfinite(roll) ? Result::Negligible : Result::InvalidFrame;
		if (!std::isfinite(pitch) || !std::isfinite(roll)
			|| std::fabs(pitch) + std::fabs(roll) < 0.0001f) return false;
		NiAVObject* nodes[kBones] = {};
		diagnostic.result = Result::InvalidBone;
		unsigned count = driver ? kBones : 1;
		for (unsigned i = 0; i < count; i++) {
			auto node = nodes[i] = (i ? nodes[0] : root)->GetObjectByName(&Names()[i]);
			//biped ragdoll bones carry a passive bhkBlendCollisionObject while alive, so only reject external-geom nodes
			if (!node || !node->m_parent
				|| (node->m_flags & NiAVObject::kNiFlag_SaveExternalGeomData)
				|| !Finite(node->LocalRotate()) || !Finite(node->WorldRotate())
				|| !Finite(node->m_parent->WorldRotate())
				|| !std::isfinite(node->m_parent->m_transformWorld.scale) || node->m_parent->m_transformWorld.scale <= 0.001f) return false;
			state.bones[i].identity = (UInt32)node;
			state.bones[i].before = node->LocalRotate();
		}
		for (unsigned i = count; i < kBones; i++) state.bones[i].identity = 0;
		diagnostic.captured = true;
		TempNiRefObject held0(nodes[0]), held1(nodes[1]), held2(nodes[2]), held3(nodes[3]),
			held4(nodes[4]), held5(nodes[5]), held6(nodes[6]);
		NiVector3 hands[2], elbows[2], shoulders[2];
		NiMatrix33 handRotations[2];
		if (driver) for (unsigned side = 0; side < 2; side++) {
			unsigned arm = 1 + side * 3;
			hands[side] = nodes[arm + 2]->WorldTranslate();
			shoulders[side] = nodes[arm]->WorldTranslate();
			elbows[side] = nodes[arm + 1]->WorldTranslate();
			handRotations[side] = nodes[arm + 2]->WorldRotate();
		}
		static constexpr float kGains[4] = {1.0f, 0.65f, 0.35f, 0.15f};
		unsigned maxAttempts = forwardY ? 4u : 3u;
		for (unsigned attempt = 0; attempt < maxAttempts; attempt++) {
			float gain = kGains[attempt];
			diagnostic.attempts = attempt + 1;
			if (attempt) {
				for (unsigned i = 0; i < count; i++) nodes[i]->LocalRotate() = state.bones[i].before;
				UpdateSceneObject((UInt8*)nodes[0]);
			}
			float cp = std::cos(pitch * gain), sp = std::sin(pitch * gain);
			float cr = std::cos(roll * gain), sr = std::sin(roll * gain);
			NiMatrix33 delta(cp, 0, sp, sp * sr, cr, -cp * sr, -sp * cr, sr, cp * cr);
			NiTransform frameInverse, parentInverse;
			vehicleFrame->m_transformWorld.GetInverse(frameInverse);
			nodes[0]->m_parent->m_transformWorld.GetInverse(parentInverse);
			NiMatrix33 local;
			local = parentInverse.rotate;
			local.MultiplyMatrices(vehicleFrame->WorldRotate());
			local.MultiplyMatrices(delta);
			local.MultiplyMatrices(frameInverse.rotate);
			local.MultiplyMatrices(nodes[0]->WorldRotate());
			bool ok = Finite(local);
			diagnostic.result = Result::InvalidRotation;
			if (ok) {
				nodes[0]->LocalRotate() = local;
				UpdateSceneObject((UInt8*)nodes[0]);
			}
			if (driver) for (unsigned side = 0; side < 2 && ok; side++) {
				unsigned arm = 1 + side * 3;
				unsigned axis = forwardY ? 0 : 1;
				NiVector3 outward = { vehicleFrame->WorldRotate().cr[0][axis], vehicleFrame->WorldRotate().cr[1][axis], vehicleFrame->WorldRotate().cr[2][axis] };
				float miss = 0;
				bool solved = SolveRiderArm(nodes[arm], nodes[arm + 1], nodes[arm + 2], hands[side], elbows[side],
					outward, &handRotations[side], miss);
				ok = solved && miss <= 0.35f;
				if (solved && miss > diagnostic.miss) diagnostic.miss = miss;
				if (!ok) diagnostic.result = solved ? Result::HandReach : Result::ArmSolve;
				if (ok && forwardY) {
					auto vector = [](const NiVector3& v) { return RiderIK::Vec3{ v.x, v.y, v.z }; };
					ok = RiderIK::SameBend(vector(shoulders[side]), vector(elbows[side]), vector(hands[side]),
						vector(nodes[arm]->WorldTranslate()), vector(nodes[arm + 1]->WorldTranslate()),
						vector(nodes[arm + 2]->WorldTranslate()));
					if (!ok) diagnostic.result = Result::BendReversal;
				}
			}
			if (!ok) continue;
			state.root = (UInt32)root;
			for (unsigned i = 0; i < count; i++) state.bones[i].after = nodes[i]->LocalRotate();
			state.applied = true;
			diagnostic.result = Result::Applied;
			diagnostic.gain = gain;
			if (!state.logged) {
				Log("occupant sway: %s additive torso pose active", forwardY ? "horse rider" : driver ? "driver" : "passenger");
				state.logged = true;
			}
			return true;
		}
		for (unsigned i = 0; i < count; i++) nodes[i]->LocalRotate() = state.bones[i].before;
		UpdateSceneObject((UInt8*)nodes[0]);
		return false;
	}
}
