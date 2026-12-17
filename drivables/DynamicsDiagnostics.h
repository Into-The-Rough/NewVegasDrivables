#pragma once
#include "DriveActions.h"

namespace Drivables::DynamicsDiagnostics
{
	struct Motion
	{
		bool calibrated;
		float speed, verticalSpeed, yaw, roadFollow, terrainPitch, terrainRoll;
		const bool* grounded;
	};
	struct Presentation
	{
		bool boost;
		float boostCharge, loadFront, loadLeft, pitch, roll;
		const UInt8* surface;
		const SInt32* material;
		const bool* smoke;
		const bool* dust;
		const float* smokeScale;
		const float* dustScale;
	};
	struct Steering
	{
		float envelopeG, angle, cap, baseCap, alignAngle;
	};
	struct Frame
	{
		const Config& config;
		const DriveActions& actions;
		const DrivingDynamics::StabilityState& stability;
		Motion motion;
		Presentation presentation;
		Steering steering;
		UInt32 vehicle;
		const char* driver;
	};
	//one vehicle's second of havok load readings
	struct LoadWindow {
		float timer = 0, sum = 0, squares = 0, low = 0, high = 0;
		UInt32 samples = 0, gear = 0;
	};
	struct Forces
	{
		float velocityX, velocityY, commandedSpeed;
		float requestedX, actualX, requestedY, actualY;
	};
	const char* ShiftReasonName(UInt32 reason);
	void Reset(UInt32 baseFormID);
	void ResetTraceTimer();
	UInt32 BaseFormID();
	void NoteSuspensionStop();
	void NoteSuspensionThud();
	void Update(DrivingDynamics::State& dynamics, const Frame& frame, LoadWindow& load,
		float dt, float acceptedLong, float acceptedLat);
	void Trace(const Frame& frame, const Forces& forces, float dt);
}
