#pragma once

struct NVSESerializationInterface;

namespace Drivables::PlayerRidePersistence
{
	struct Resume
	{
		UInt32 vehicleID = 0;
		UInt8 controlFlags = 0;
		bool wasThirdPerson = false;
		NiVector3 playerRotation = {};
		bool rotationValid = false;
		UInt32 livingMountID = 0;
		UInt8 lifeState = 0;
		bool lifeStateValid = false;
	};

	struct DrivingSave
	{
		UInt32 vehicleID;
		UInt8 controlFlags;
		bool wasThirdPerson;
		NiVector3 playerRotation;
	};

	struct LivingMountSave
	{
		UInt32 vehicleID;
		UInt8 lifeState;
	};

	void SaveDriving(NVSESerializationInterface* ser, const DrivingSave& ride);
	void SaveLivingMount(NVSESerializationInterface* ser, const LivingMountSave& mount);
	void Load(NVSESerializationInterface* ser, UInt32 type, UInt32 version, UInt32 length);
	Resume Take();
	void Clear();
}
