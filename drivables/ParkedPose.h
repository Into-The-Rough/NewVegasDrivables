#pragma once

//include after the engine headers and CoreState.h

#include "dynamics/CanonicalPose.h"

namespace Drivables
{
	struct VehicleSessionState;

	//canonical parked-pose lifecycle behind bCanonicalParked. one finaliser for every
	//transition, fail-inert, legacy v2 records maintained as a projection of accepted poses
	bool CanonicalParkedEnabled();
	bool ParkedPoseBeginCapture(Actor* veh, VehicleSessionState* bank, const char* source);
	void ParkedPoseOnMountCommit(Actor* veh, VehicleSessionState* bank);
	bool ParkedPoseMountHandoff(UInt32 vehRefID, HavokBody::Rotation& outRotation);
	bool ParkedPoseClaim(Actor* veh);
	void ParkedPoseRightForMount(Actor* veh);
	void ParkedPoseUpdate(float dt);
	void ParkedPoseReset();
	const CanonicalPose::PoseV3* ParkedPoseFind(UInt32 refID);
}
