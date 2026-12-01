#pragma once
#include "Config.h"
#include "../dynamics/TumbleCore.h"

class TESObjectREFR;

namespace Drivables::RolloverPose
{
	constexpr float kRecoveryMotionRetain = 0.20f;
	struct State
	{
		bool rollover = false;
		float rolloverRoll = 0;
		float rolloverVel = 0;
		float rolloverTarget = 0;
		float rolloverTimer = 0;
		DrivingDynamics::TumbleAttitude tumble;
		float tumbleRest = 0;
		bool tumbleGrounded = false;
		float rolloverPitch = 0;
		float rolloverPitchVel = 0;
		float tripCooldown = 0;
		int rolloverWheel = -1;
		bool rolloverRecoveryArmed = false;
		bool rolloverRecovering = false;
		float rolloverRecoveryDraw = 1.0f;
	};
	struct Attitude
	{
		float pitch, roll, forcePitch, forceRoll;
		bool recovered = false;
	};
	struct Motion { float& forward; float& left; float& horizontalSpeed; };
	struct Frame
	{
		float dt, worldX, worldY;
		const bool (&groundHit)[4];
		bool flight, landingCandidate;
		float captureTime, reboundTime;
		bool reboundPending, passive, followerOwnsTumble;
	};
	void Advance(State& state, const Config& config, TESObjectREFR* vehicle,
		const Frame& frame, Motion motion, Attitude& attitude, float& controllerBounce);
	struct ContactMotion { float worldX, worldY, vertical, yawRate; };
	struct ContactResult
	{
		bool horizontal = false, bounce = false, yaw = false;
		float worldX = 0, worldY = 0, bounceHk = 0, yawRate = 0, clockwiseYaw = 0;
	};
	ContactResult Contacts(State& state, const Config& config, UInt32 hullID, float dt, float clip,
		const DrivingDynamics::SupportPose& pose, ContactMotion motion);
	void ClearAttitude(State& state, float& controllerBounce);
	void ArmRecovery(State& state, const Config& config);
	void SeedTrip(State& state, int wheel, float direction, float speed,
		float score, float startRoll, float pitch, float pitchVelocity,
		float& controllerBounce);
	void SeedAir(State& state, float pitch, float roll, float pitchRate,
		float rollRate, float direction, float& controllerBounce);
}
