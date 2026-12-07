#pragma once

#include "../dynamics/DynamicsCore.h"

namespace Drivables::SuspensionSprings
{
	struct State
	{
		float fSpringLen[4] = {};
		float fLastLen[4] = {};
		float fLastEff[4] = {};
		float fSuspF[4] = {};
		float fPlus[4] = {};
		float fGndZ[4] = {};
		float fWheelXl[4] = {};
		float suspensionAuthorityLength[4] = {};
		float suspensionAuthorityRawLength[4] = {};
		float suspensionAuthorityBodyGain[4] = { 1, 1, 1, 1 };
		float suspensionReachSupport[4] = {};
		float suspensionReachExcess[4] = {};
		bool suspensionAuthorityValid = false;
		bool fWheelGnd[4] = { true, true, true, true };
		bool wheelUnloaded[4] = {};
		float fWheelSupport[4] = { 1, 1, 1, 1 };
		float tandemWheelXl[4] = {};
		float tandemWheelSupport[4] = {};
		float fAnchorF = 0;
		float fAnchorR = 0;
		bool fCalibrated = false;
		DrivingDynamics::ContactReleaseGrace singleTrackRearContact;
		float thudCooldown = 0;
		float suspThudCool[4] = {};
		bool prevStopHit[4] = {};
	};
}
