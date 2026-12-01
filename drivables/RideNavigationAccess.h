#pragma once
#include "SceneQueries.h"

namespace Drivables::RideNavigationAccess
{
	struct Vehicle
	{
		bool found = false;
		bool driving = false;
		float velocityX = 0, velocityY = 0, heading = 0;
		bool mountRight = false;
	};
	struct Powertrain
	{
		bool running;
		int gear;
		float engineOmega, clutch, rearWheelOmega;
	};
	//the body's turn and its steering and support state, read for chase telemetry
	struct Drive {
		float yawRate, differentialTargetYaw, differentialYawMoment, pitch, steerDegrees, stalled;
		float support[4];
		bool grounded[4];
	};
	Vehicle ReadVehicle(UInt32 id);
	bool VehicleAlive(TESObjectREFR* vehicle);
	SceneQueries::Context RayContext();
	SceneQueries::Context GroundContext();
	void VisitObstacles(void (*visit)(UInt32, void*), void* context);
	Powertrain ReadPowertrain();
	Drive ReadDrive();
}
