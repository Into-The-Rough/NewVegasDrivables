#pragma once

namespace Drivables::SeatedPoseTrace
{
	inline void Update(PlayerCharacter* player, bool active)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		static UInt32 vehicleID = 0, frames = 0;
		if (!active || !player || !s_playerSession.seatedRiderIdleActive) {
			vehicleID = frames = 0;
			return;
		}
		if (vehicleID != s_playerSession.vehRefID) {
			vehicleID = s_playerSession.vehRefID;
			frames = 0;
		}
		if (frames >= 600) return;
		++frames;
		if (frames != 120 && frames != 600) return;
		NiAVObject* root = player->GetRefNiNode();
		NiAVObject* frame = s_playerSession.seatedRiderVehicleFrame;
		if (!root || !frame || root != s_playerSession.seatedRiderSceneRoot) return;
		const auto* foot = player->ragDollController;
		Log("seated pose: vehicle %08X sample %u root held %u scale %.3f foot active/pending %u/%u offset %.3f",
			vehicleID, frames, s_playerSession.seatedRiderRootRefValid, root->m_transformWorld.scale,
			foot ? foot->footIKActive : 0, foot ? foot->footIKPendingEaseOut : 0,
			foot ? foot->footIKPelvisOffset : 0);
		static const char* const names[] = { "Bip01 NonAccum", "Bip01 Pelvis", "Bip01 Spine",
			"Bip01 Spine1", "Bip01 Spine2", "Bip01 Neck", "Bip01 Head",
			"Bip01 L Clavicle", "Bip01 L UpperArm", "Bip01 L Forearm", "Bip01 L Hand", "Bip01 L Finger1",
			"Bip01 R Clavicle", "Bip01 R UpperArm", "Bip01 R Forearm", "Bip01 R Hand", "Bip01 R Finger1" };
		for (const char* name : names) {
			NiFixedString key = NiFixedString::Intern(name);
			NiAVObject* bone = root->GetObjectByName(&key);
			if (!bone) continue;
			const auto& world = bone->WorldTranslate();
			const auto& origin = frame->WorldTranslate();
			NiVector3 at = WorldDeltaToLocal(frame,
				{ world.x - origin.x, world.y - origin.y, world.z - origin.z });
			const auto& local = bone->LocalTranslate();
			Log("seated pose: %s chassis %.3f/%.3f/%.3f local %.3f/%.3f/%.3f",
				name, at.x, at.y, at.z, local.x, local.y, local.z);
		}
	}
}
