#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "PlayerRidePersistence.h"
#include "OneBody.h"
#include "Log.h"

namespace Drivables::PlayerRidePersistence
{
	constexpr UInt32 kDrivingStateRecordVersion = 4;
	constexpr UInt32 kLegacyDrivingStateRecordSize = sizeof(UInt32) + sizeof(UInt8) * 2;
	constexpr UInt32 kDrivingStateRecordV2Size = kLegacyDrivingStateRecordSize + sizeof(float) * 3;
	constexpr UInt32 kDrivingStateRecordV3Size = kDrivingStateRecordV2Size + sizeof(UInt8) + sizeof(UInt32);
	constexpr UInt32 kLivingMountStateRecordSize = sizeof(UInt32) + sizeof(UInt8);
	static_assert(kDrivingStateRecordV2Size == 18);
	static_assert(kDrivingStateRecordV3Size == 23);
	static_assert(kLivingMountStateRecordSize == 5);
	static Resume s_pending;

	void SaveDriving(NVSESerializationInterface* ser, const DrivingSave& ride)
	{
		if (!ser->OpenRecord('DRVS', kDrivingStateRecordVersion)) return;
		ser->WriteRecord32(ride.vehicleID);
		ser->WriteRecord8(ride.controlFlags);
		ser->WriteRecord8(ride.wasThirdPerson ? 1 : 0);
		ser->WriteRecordData(&ride.playerRotation.x, sizeof(float));
		ser->WriteRecordData(&ride.playerRotation.y, sizeof(float));
		ser->WriteRecordData(&ride.playerRotation.z, sizeof(float));
		Log("saved driving state vehicle %08X", ride.vehicleID);
	}

	void SaveLivingMount(NVSESerializationInterface* ser, const LivingMountSave& mount)
	{
		if (!ser->OpenRecord('DRVM', 1)) return;
		ser->WriteRecord32(mount.vehicleID);
		ser->WriteRecord8(mount.lifeState);
		Log("saved living mount state %08X lifeState %u", mount.vehicleID,
			mount.lifeState);
	}

	void Load(NVSESerializationInterface* ser, UInt32 type, UInt32 version, UInt32 length)
	{
		if (type == 'DRVS' && version >= 1 && version <= kDrivingStateRecordVersion
			&& length >= kLegacyDrivingStateRecordSize) {
			UInt32 refID = ser->ReadRecord32();
			s_pending.controlFlags = ser->ReadRecord8();
			s_pending.wasThirdPerson = ser->ReadRecord8() != 0;
			if (version >= 2 && length >= kDrivingStateRecordV2Size) {
				ser->ReadRecordData(&s_pending.playerRotation.x, sizeof(float));
				ser->ReadRecordData(&s_pending.playerRotation.y, sizeof(float));
				ser->ReadRecordData(&s_pending.playerRotation.z, sizeof(float));
				s_pending.rotationValid = true;
			}
			if (version == 3 && length >= kDrivingStateRecordV3Size) {
				ser->ReadRecord8();
				ser->ReadRecord32();
			}
			UInt32 resolved;
			if (ser->ResolveRefID(refID, &resolved))
				s_pending.vehicleID = resolved;
			OneBody::MarkResumeHull(s_pending.vehicleID);
			Log("loaded driving state vehicle %08X resolved %08X", refID, s_pending.vehicleID);
		}
		else if (type == 'DRVM' && version == 1
			&& length >= kLivingMountStateRecordSize) {
			UInt32 refID = ser->ReadRecord32();
			UInt8 lifeState = ser->ReadRecord8();
			UInt32 resolved = 0;
			bool stateValid = lifeState == Actor::kLifeState_Alive
				|| lifeState == Actor::kLifeState_Unconscious
				|| lifeState == Actor::kLifeState_Restrained;
			if (stateValid && ser->ResolveRefID(refID, &resolved)) {
				s_pending.livingMountID = resolved;
				s_pending.lifeState = lifeState;
				s_pending.lifeStateValid = true;
				Log("loaded living mount state %08X resolved %08X lifeState %u",
					refID, resolved, lifeState);
			}
		}
	}

	void Clear()
	{
		s_pending.vehicleID = 0;
		s_pending.controlFlags = 0;
		s_pending.wasThirdPerson = false;
		s_pending.playerRotation = {};
		s_pending.rotationValid = false;
		s_pending.livingMountID = 0;
		s_pending.lifeState = 0;
		s_pending.lifeStateValid = false;
	}

	Resume Take()
	{
		Resume result = s_pending;
		Clear();
		return result;
	}
}
