#pragma once
#include "HopperRideHeight.h"
#include "LookRecentrePolicy.h"
#include "PlaneAimView.h"

class PlayerCharacter;
class TESObjectREFR;

namespace Drivables { struct Config; }

namespace Drivables::DrivingCameraMotion
{
	struct Director
	{
		bool active = false;
		float weight = 0, yaw = 0, pitch = 0, rollTimer = 0, calmTimer = 0;
		NiVector3 hold = {};
		float orbitAngle = 0, radius = 0, height = 0, shotTime = 0, orbitSign = 1;
	};

	struct State
	{
		float smoothYaw = 0, previousYaw = 0, smoothPitch = 0, previousPitch = 0;
		float lastYaw = 0, lastPitch = 0, mountLookHold = 0;
		bool initialized = false;
		//look offset from the smoothed heading and pitch
		float lookYaw = 0, lookPitch = 0;
		LookRecentrePolicy::State recentre;
		PlaneAimView::State aimView;
		float horizontalLag = 0, verticalLag = 0;
		float shakeZ = 0, shakeTargetZ = 0, shakeTimerZ = 0;
		float shakeX = 0, shakeTargetX = 0, shakeTimerX = 0;
		float acceleration = 0, previousSpeed = 0, dive = 0, swingScale = 1;
		bool accelerationValid = false;
		//the baked look-in offset is removed before follow maths and reapplied once
		float lookIn = 0, lookApplied = 0, roll = 0;
		Director director;
		float roadLong = 0, roadLateral = 0, roadVertical = 0, previousVerticalSpeed = 0;
		float landingKick = 0, distance = 0, clipLift = 0;
		//the seat lift inside the shoulder height this step wrote
		float seatLift = 0;
		bool shoulderWritten = false;
		bool lookBack = false;
		float lookBackBlend = 0;
		float airYaw = 0;
		bool airTracking = false;
		float bodyHeading = 0;
		bool bodyHeadingValid = false;
		HopperRideHeight::State hopperRide;
	};

	struct Motion
	{
		float heading = 0, speed = 0, steer = 0;
		float yaw = 0, pitch = 0, roll = 0, carPitch = 0, speedAlpha = 0;
		float velocityX = 0, velocityY = 0, verticalVelocity = 0, verticalSpeed = 0;
		float contactLong = 0, contactLateral = 0;
		bool rollover = false, airborne = false, flight = false;
		//row major body rotation, null when no body
		const float* body = nullptr;
		float hullZ = 0;
		//share of the speed's change the view reads as the driver's, a ramp's face takes the rest
		float ownAcceleration = 1.0f;
	};

	struct Presentation
	{
		float seatLift = 0, airLag = 0, flightLift = 0;
		bool havokActive = false;
		float upDot = 0;
		bool rolledOver = false, clearAir = false;
		bool transitionActive = false, cameraValid = false;
		NiVector3 cameraPosition = {};
		//pitch is the road surface's, which carries no suspension bounce
		bool roadPitch = false;
		//heading already comes from SteadyFrame's smoothed travel line
		bool steadyHeading = false;
	};

	struct Frame
	{
		PlayerCharacter* player;
		UInt32 vehicleID;
		float dt;
		bool aiDriving, weaponStowed;
		UInt8* driveBody;
		bool lookBack;
		TESObjectREFR* (*resolveVehicle)(UInt32);
		Motion motion;
		Presentation presentation;
	};

	const State& Read();
	float Update(const Config& config, const Frame& frame);
	void SeatPlaced(float seatLift);
	void FollowMount(PlayerCharacter* player, const Config& config, float heading,
		float dt, bool freeLook, bool lookKey, bool viewSteer, bool viewAims);
	void MountBoom(const Config& config, float dt, float seatHeight, bool firstPerson, bool airborne = false, bool steppingOff = false);
	void InitializeMount(PlayerCharacter* player, const Config& config, float heading);
	void ResetFollow();
	void ResetInitialization();
	void ResetLag();
	void ResetShake();
	void ResetAcceleration();
	void ResetLook();
	//holds the idle recentre off for the frame, for a view that drives itself from the look angles
	void HoldLook();
	//right stick past the dead zone, or inside the hold a stick look opens
	bool LookHeld(const Config& config);
	bool PilotView(const Config& config, float& yaw, float& pitch);
	void ResetDirector();
	void ResetRoadTexture();
	void ClearLandingKick();
	void ResetClipLift();
	void EndFollow();
	void SetSwingScale(const Config& config);
	void SetDistance(float distance);
	void SetTrajectory(float yaw, bool tracking);
	void TrackFlight(float forwardSpeed, float horizontalSpeed,
		float velocityX, float velocityY, float yaw);
	void StopTrajectory();
	void AddLandingKick(float magnitude, float floor);
	void WeaponImpulse();
	void ImpactImpulse(const Config& config, float fraction, float side);
}
