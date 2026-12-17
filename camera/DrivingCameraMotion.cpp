#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameOSDepend.h"
#include "DrivingCameraMotion.h"
#include "ChaseOrbit.h"
#include "DrivingCameraHandoffPolicy.h"
#include "drivables/HorseBoarding.h"
#include "drivables/RideTransition.h"
#include "drivables/LivingMount.h"
#include "RideViews.h"
#include "DrivingFov.h"
#include "CameraLookDiagnostics.h"
#include "CameraMotionPolicy.h"
#include "CameraHeading.h"
#include "drivables/Config.h"
#include "drivables/CameraSettings.h"
#include "drivables/SceneApi.h"
#include "drivables/SceneQueries.h"
#include "drivables/DashboardAccess.h"
#include "drivables/MountInput.h"
#include "drivables/Plane.h"
#include "drivables/CamTrim.h"
#include "drivables/HorseLook.h"
#include "drivables/HorseAnimTrace.h"
#include "drivables/RideControls.h"
#include "drivables/HungParts.h"
#include "drivables/RideApi.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstdlib>

namespace Drivables::DrivingCameraMotion
{
	static State s_state;
	static bool s_holdLook = false;
	static float s_exitPhase = 0;
	static NiVector3 s_exitLanding;
	constexpr UInt32 kCameraProbeLayer = 37;
	constexpr UInt32 kCollisionGroupMask = 0xFFFF0000;
	using DrivingDynamics::Approach;
	//per second, the road's pitch carries no bounce so the view can hold a loop's turn rate
	constexpr float kRoadPitchFollow = 15.0f;

	static float WrapPi(float a)
	{
		while (a > 3.14159265f) a -= 6.2831853f;
		while (a < -3.14159265f) a += 6.2831853f;
		return a;
	}

	static LookRecentrePolicy::Tuning RecentreTuning(const Config& config)
	{
		return LookRecentrePolicy::Sanitise({ config.camRecentreDelay, config.camRecentreRate,
			config.camRecentreMaxRate * LookRecentrePolicy::kDegrees,
			config.camRecentreSpeedMin, config.camRecentreSpeedFull });
	}

	static LookRecentrePolicy::Stick StickTuning(const Config& config)
	{
		return LookRecentrePolicy::Sanitise(LookRecentrePolicy::Stick{ config.padLookDeadzone, config.padLookRelease });
	}

	static float LookStick()
	{
		const XINPUT_GAMEPAD_EX* pad = RideControls::RawPad();
		return LookRecentrePolicy::StickMagnitude(pad->sThumbRX / 32768.0f, pad->sThumbRY / 32768.0f);
	}

	bool LookHeld(const Config& config)
	{
		const LookRecentrePolicy::State& look = s_state.recentre;
		return LookRecentrePolicy::StickActive(look.stick, LookStick(), StickTuning(config))
			|| LookRecentrePolicy::Holding(look, RecentreTuning(config));
	}

	static float Remap(float v, float inA, float inB, float outA, float outB)
	{
		float t = (v - inA) / (inB - inA);
		if (t < 0) t = 0; else if (t > 1.0f) t = 1.0f;
		return outA + (outB - outA) * t;
	}

	const State& Read() { return s_state; }

	bool PilotView(const Config& config, float& yaw, float& pitch)
	{
		if (!config.fixedWing || !s_state.initialized || s_state.lookBack
			|| MountInput::MouseHeld(1) || Plane::AimHeld() || LookHeld(config)) return false;
		yaw = s_state.lastYaw + s_state.lookApplied;
		pitch = s_state.lastPitch;
		return std::isfinite(yaw) && std::isfinite(pitch);
	}

	float Update(const Config& config, const Frame& frame)
	{
		CameraLookDiagnostics::Motion(config, frame, false);
		State& state = s_state;
		bool bicycle = config.bicycle && !config.motorcycle && !config.deckPropulsion;
		bool initializing = !state.initialized;
		state.shoulderWritten = false;
		float dt = frame.dt;
		PlayerCharacter* pc = frame.player;

		float relAccel = 0;
		if (!frame.aiDriving) {
		float cameraMotionScale = CameraMotionPolicy::MotionScale(config.cameraMotion);
		float cameraRollScale = CameraMotionPolicy::RollScale(config.cameraMotion,
			config.cameraRollEnabled);
		float cameraImpactScale = CameraMotionPolicy::ImpactScale(config.cameraMotion,
			config.cameraImpactEffectsEnabled);
		bool lookKey = !frame.aiDriving && frame.lookBack;
		if (lookKey) {
			SetAngleZ(pc, pc->rotation.x, 0, frame.motion.heading + 3.14159265f);
			//planes read yaw deltas as pilot input, the half turn is not one
			if (config.fixedWing) state.lastYaw = pc->rotation.z;
		}
		else if (state.lookBack)
			SetAngleZ(pc, pc->rotation.x, 0, frame.motion.heading);
		//lookback writes absolute yaw so any baked look-in offset is already gone
		if (lookKey || state.lookBack) state.lookApplied = state.lookYaw = state.lookPitch = 0;
		if (!frame.aiDriving) state.lookBack = lookKey;
		float cornerFrac = fabsf(frame.motion.speed) / config.topSpeed;
		if (cornerFrac > 1.0f) cornerFrac = 1.0f;
		state.lookIn = Approach(state.lookIn, frame.motion.steer * config.camLookCorner
			* 0.0174533f * cornerFrac * cameraMotionScale, 3.0f, dt);
		float rollTgt = (frame.motion.steer * cornerFrac * config.camRollSteer
			+ frame.motion.roll * config.camRollBank) * cameraRollScale;
		bool planeLook = config.fixedWing && (Plane::AimHeld() || LookHeld(config));
		if(config.fixedWing&&!planeLook) rollTgt+=Plane::CameraRoll(frame.vehicleID)*cameraRollScale;
		if (rollTgt > config.camRollMax) rollTgt = config.camRollMax;
		else if (rollTgt < -config.camRollMax) rollTgt = -config.camRollMax;
		state.roll = Approach(state.roll, rollTgt, 4.0f, dt);
		//crash director, the chase camera freezes in place and tracks the tumbling vehicle
		//upDot flickers during a rolling tumble so entry and exit need dwell timers. a flown plane
		//banks and rolls on purpose, it only tumbles once a crash has taken it out of the pilot's hands
		bool tumbling = config.fixedWing ? Plane::Crashed(frame.vehicleID)
			: frame.motion.rollover || (frame.presentation.havokActive && frame.presentation.upDot < 0.5f
			&& (frame.presentation.rolledOver || !frame.presentation.clearAir));
		if (tumbling) { state.director.rollTimer += dt; state.director.calmTimer = 0; }
		else { state.director.calmTimer += dt; state.director.rollTimer = 0; }
		OSInputGlobals* camIn = OSInputGlobals::GetSingleton();
		bool aimHeld = camIn && (MountInput::MouseHeld(1) || (config.fixedWing && Plane::AimHeld()));
		bool aiming = aimHeld || planeLook;
		bool builtInWeaponArmed = config.weaponLow && !frame.weaponStowed
			&& DashboardAccess::Tier(frame.vehicleID, config) >= config.weaponTier;
		bool directorAllowed = CameraMotionPolicy::AllowsDirector(config.cameraMotion,
			config.cameraDirectorEnabled, config.camDirector,
			aiming || builtInWeaponArmed);
		bool dirEntered = false;
		if (!directorAllowed) {
			if (state.director.active)
				Log("evt: DIRECTOR exit aiming %u", aiming || builtInWeaponArmed ? 1u : 0u);
			state.director.active = false;
			state.director.weight = 0;
			state.director.rollTimer = 0;
		}
		else if (frame.presentation.transitionActive) {
			state.director.active = false;
			state.director.weight = 0;
		}
		else if (!state.director.active && state.director.rollTimer > 0.55f && frame.presentation.cameraValid
			&& state.director.weight < 0.05f) {
			state.director.active = true;
			dirEntered = true;
			Log("evt: DIRECTOR enter upDot %.2f rollT %.2f", frame.presentation.havokActive ? frame.presentation.upDot : 9.9f, state.director.rollTimer);
			state.director.hold = frame.presentation.cameraPosition;
		}
		if (state.director.active && state.director.calmTimer > 0.9f) {
			state.director.active = false;
			Log("evt: DIRECTOR exit shot %.2fs", state.director.shotTime);
		}
		if (directorAllowed)
			state.director.weight = Approach(state.director.weight, state.director.active ? 1.0f : 0,
				state.director.active ? 4.0f : 1.4f, dt);
		if (state.director.weight > 0) {
			TESObjectREFR* dirVeh = (frame.vehicleID ? frame.resolveVehicle(frame.vehicleID) : nullptr);
			float aimX = dirVeh ? dirVeh->position.x : pc->position.x;
			float aimY = dirVeh ? dirVeh->position.y : pc->position.y;
			float aimZ = (dirVeh ? dirVeh->position.z : pc->position.z) + 40.0f;
			if (dirEntered) {
				float hx = state.director.hold.x - aimX, hy = state.director.hold.y - aimY;
				state.director.radius = sqrtf(hx * hx + hy * hy);
				if (state.director.radius < 250.0f) state.director.radius = 250.0f;
				state.director.height = state.director.hold.z - (aimZ - 40.0f);
				if (state.director.height < 90.0f) state.director.height = 90.0f;
				state.director.orbitAngle = atan2f(hx, hy);
				state.director.orbitSign = frame.motion.speedAlpha < 0 ? -1.0f : 1.0f;
				state.director.shotTime = 0;
			}
			if (state.director.active && config.camDirectorOrbit > 0) {
				//swooping arc, slow orbit with a gentle dolly in over the shot
				state.director.shotTime += dt;
				float dolly = state.director.shotTime / 3.5f;
				if (dolly > 1.0f) dolly = 1.0f;
				float orbR = state.director.radius * (1.0f - 0.35f * dolly);
				state.director.orbitAngle += state.director.orbitSign * config.camDirectorOrbit * 0.0174533f * dt;
				state.director.hold.x = aimX + sinf(state.director.orbitAngle) * orbR;
				state.director.hold.y = aimY + cosf(state.director.orbitAngle) * orbR;
				state.director.hold.z = Approach(state.director.hold.z, aimZ - 40.0f + state.director.height, 2.0f, dt);
				UInt32 dfi = 0;
				//0x931ED0: thiscall(actor, out), returns out and pops one pointer
				((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(pc, &dfi);
				dfi = (dfi & kCollisionGroupMask) | kCameraProbeLayer;
				float dfrac = 1.0f;
				UInt32 dactor = 0;
				float dtop = state.director.hold.z + 120.0f;
				if (SceneQueries::ProbeRay({ frame.driveBody, 0, nullptr },
					{ { state.director.hold.x, state.director.hold.y, dtop },
					  { state.director.hold.x, state.director.hold.y, dtop - 520.0f }, dfi },
					{ &dfrac, &dactor }) && !dactor) {
					float dground = dtop - dfrac * 520.0f;
					if (state.director.hold.z < dground + 45.0f) state.director.hold.z = dground + 45.0f;
				}
			}
			float dirDX = aimX - state.director.hold.x;
			float dirDY = aimY - state.director.hold.y;
			float dirDZ = aimZ - state.director.hold.z;
			float dirLen = sqrtf(dirDX * dirDX + dirDY * dirDY + dirDZ * dirDZ);
			if (state.director.active && dirLen > config.camDirectorMaxDist) {
				//ramp out fully then re anchor nearer the car if it still tumbles
				state.director.active = false;
				state.director.rollTimer = 0;
			}
			if (dirLen > 1.0f) {
				float dirTgtYaw = atan2f(dirDX, dirDY);
				float dirTgtPitch = -asinf(dirDZ / dirLen);
				if (dirEntered) {
					state.director.yaw = dirTgtYaw;
					state.director.pitch = dirTgtPitch;
				}
				else {
					float dirYawDiff = dirTgtYaw - state.director.yaw;
					while (dirYawDiff > 3.14159265f) dirYawDiff -= 6.2831853f;
					while (dirYawDiff < -3.14159265f) dirYawDiff += 6.2831853f;
					state.director.yaw = Approach(state.director.yaw, state.director.yaw + dirYawDiff, 5.0f, dt);
					state.director.pitch = Approach(state.director.pitch, dirTgtPitch, 5.0f, dt);
				}
			}
		}
		//smoothed vehicle heading feeds player yaw each frame, the look offset rides on top
		//and springs back behind once look input idles unless camera motion is off. aim releases the follow
		if (!state.initialized) state.bodyHeadingValid = false;
		float bodyHeading = frame.motion.yaw;
		if (frame.motion.body && CameraHeading::Follow(frame.motion.body, state.bodyHeading,
			state.bodyHeadingValid, bodyHeading)) {
			state.bodyHeading = bodyHeading;
			state.bodyHeadingValid = true;
		}
		else state.bodyHeadingValid = false;
		if (!state.initialized) {
			state.initialized = true;
			state.smoothYaw = bodyHeading;
			state.previousYaw = bodyHeading;
			state.smoothPitch = bicycle
				? (-frame.motion.pitch * cameraMotionScale + RideViews::RestPitch(config)) * 0.01745329f
				: 0;
			state.previousPitch = state.smoothPitch;
			if (config.camMountBehind) SetAngleZ(pc, state.smoothPitch, 0, bodyHeading);
			state.lastYaw = pc->rotation.z;
			state.lastPitch = pc->rotation.x;
			state.lookYaw = state.lookPitch = 0;
			state.recentre = {};
		}
		if (!lookKey) {
			float cameraHeading = bodyHeading;
			if (frame.motion.flight && state.airTracking) {
				float velocityHeading = atan2f(frame.motion.velocityX, frame.motion.velocityY);
				float trajectoryDelta = velocityHeading - state.airYaw;
				while (trajectoryDelta > 3.14159265f) trajectoryDelta -= 6.2831853f;
				while (trajectoryDelta < -3.14159265f) trajectoryDelta += 6.2831853f;
				float trajectoryRate = 0.8f * dt;
				if (trajectoryRate > 1.0f) trajectoryRate = 1.0f;
				state.airYaw += trajectoryDelta * trajectoryRate;
				cameraHeading = state.airYaw;
			}
			float d = cameraHeading - state.smoothYaw;
			while (d > 3.14159265f) d -= 6.2831853f;
			while (d < -3.14159265f) d += 6.2831853f;
			state.horizontalLag = d * 57.29578f;
			float yawFollowRate = DrivingDynamics::Finite(config.camYawFollowRate)
				&& config.camYawFollowRate > 0
				? DrivingDynamics::Clamp(config.camYawFollowRate, 1.0f, 20.0f) : 4.0f;
			if (CameraMotionPolicy::SteadyChase(config.cameraMotion) && !frame.presentation.steadyHeading
				&& !config.fixedWing && !Drivables::IsVtolAircraft(config))
				yawFollowRate = CameraMotionPolicy::SteadyYawRate(yawFollowRate);
			float cr = yawFollowRate * dt; if (cr > 1.0f) cr = 1.0f;
			state.smoothYaw += d * cr;
			while (state.smoothYaw > 6.2831853f) state.smoothYaw -= 6.2831853f;
			while (state.smoothYaw < 0) state.smoothYaw += 6.2831853f;
			float pangDelta = state.smoothYaw - state.previousYaw;
			while (pangDelta > 3.14159265f) pangDelta -= 6.2831853f;
			while (pangDelta < -3.14159265f) pangDelta += 6.2831853f;
			state.previousYaw = state.smoothYaw;
			//a turret ride keeps the camera where the player left it while the hull turns under it
			if (!config.camHeadingFollow) pangDelta = 0;
			float pitchTgt = (-frame.motion.pitch * cameraMotionScale + RideViews::RestPitch(config)) * 0.01745329f;
			float xr = (frame.presentation.roadPitch ? kRoadPitchFollow : 1.0f) * dt;
			if (xr > 1.0f) xr = 1.0f;
			state.smoothPitch += (pitchTgt - state.smoothPitch) * xr;
			float pangDeltaX = state.smoothPitch - state.previousPitch;
			state.previousPitch = state.smoothPitch;
			LookRecentrePolicy::State& look = state.recentre;
			LookRecentrePolicy::Tuning recentre = RecentreTuning(config);
			float stick = LookStick();
			look.stick = LookRecentrePolicy::StickActive(look.stick, stick, StickTuning(config));
			bool mouseMoved = camIn && (camIn->currMouseMovementX || camIn->currMouseMovementY);
			//outside its look a plane reads the mouse as pilot input and holds the stored offset
			bool freeView = !config.fixedWing || planeLook;
			auto lookInput = aimHeld ? LookRecentrePolicy::Input::Aim
				: look.stick || s_holdLook ? LookRecentrePolicy::Input::Stick
				: freeView && mouseMoved ? LookRecentrePolicy::Input::Pointer : LookRecentrePolicy::Input::None;
			if (aimHeld || freeView) {
				state.lookYaw = WrapPi(pc->rotation.z - state.lookApplied + (aimHeld ? 0 : pangDelta) - state.smoothYaw);
				state.lookPitch = pc->rotation.x + (aimHeld ? 0 : pangDeltaX) - state.smoothPitch;
			}
			float lookAngle = sqrtf(state.lookYaw * state.lookYaw + state.lookPitch * state.lookPitch);
			if (config.fixedWing && PlaneAimView::Advance(state.aimView, aimHeld, look.stick || s_holdLook, dt, state.lookYaw, state.lookPitch)) lookInput = LookRecentrePolicy::Input::Aim;
			bool recentreAllowed = CameraMotionPolicy::AllowsAutoRecenter(config.cameraMotion) && config.camHeadingFollow;
			auto event = LookRecentrePolicy::Advance(look, recentre, lookInput, recentreAllowed,
				frame.motion.speed, dt, state.lookYaw, state.lookPitch);
			if (event == LookRecentrePolicy::Event::Started)
				Log("evt: RECENTRE start %.1f deg idle %.2fs stick %.2f speed %.0f", lookAngle * 57.29578f, look.idle, stick, frame.motion.speed);
			else if (event != LookRecentrePolicy::Event::None)
				Log("evt: RECENTRE end %s %.1f deg idle %.2fs stick %.2f", event == LookRecentrePolicy::Event::Settled ? "settled" : "cancelled",
					lookAngle * 57.29578f, look.idle, stick);
			if (!aimHeld) {
				float newYaw = state.smoothYaw + state.lookYaw;
				float newPitch = state.smoothPitch + state.lookPitch;
				SetAngleZ(pc, newPitch, 0, newYaw + state.lookIn);
				state.lookApplied = state.lookIn;
				state.lastYaw = newYaw;
				state.lastPitch = newPitch;
			}
			else { state.lastYaw = pc->rotation.z - state.lookApplied; state.lastPitch = pc->rotation.x; }
		}
		s_holdLook = false;
		float rawAccel = (state.accelerationValid && dt > 0.0001f) ? (frame.motion.speed - state.previousSpeed) / dt : 0;
		state.previousSpeed = frame.motion.speed;
		state.accelerationValid = true;
		state.acceleration = Approach(state.acceleration, rawAccel, 9.0f, dt);
		//throttle-forward positive regardless of gear, faded near standstill so the
		//sign flip crossing zero speed cannot pop the surge or stretch
		relAccel = frame.motion.speed < 0 ? -state.acceleration : state.acceleration;
		float lsFade = fabsf(frame.motion.speed) / 80.0f;
		if (lsFade > 1.0f) lsFade = 1.0f;
		relAccel *= lsFade * frame.motion.ownAcceleration;
		float diveTgt = -relAccel * config.camBrakeDive * state.swingScale
			* cameraMotionScale;
		if (diveTgt < 0) diveTgt = 0; else if (diveTgt > 45.0f) diveTgt = 45.0f;
		state.dive = Approach(state.dive, diveTgt, state.dive < diveTgt ? 8.0f : 4.0f, dt);
		{
			//speed and pitch set boom length; equal min and max settings force the distance
			//while the camera update can still shorten it for collision
			float camSpeed = fabsf(frame.motion.speed) / 70.0f;
			float highSpeed = Remap(camSpeed, config.camVelMin, config.camVelMax, 0, 1.0f);
			float boom = RideViews::Boom(config);
			float camBase = Remap(camSpeed, config.camVelMin, config.camVelMax, boom, boom + 25.0f * cameraMotionScale);
			float stretch = relAccel * config.camAccelStretch * cameraMotionScale;
			if (stretch > 60.0f) stretch = 60.0f; else if (stretch < -60.0f) stretch = -60.0f;
			//aircraft keep their authored boom, their views are built around the plane look and the far view
			bool orbitOwner = !frame.aiDriving && !config.fixedWing;
			float framedBoom = 0;
			bool framed = !frame.aiDriving && RideViews::FramedChase(config) && frame.resolveVehicle
				&& ChaseOrbit::FramedBoom(config, frame.resolveVehicle(frame.vehicleID), RideViews::Gap(config),
					fabsf(frame.motion.speed) / config.topSpeed * cameraMotionScale, DrivingFov::DollyScale(), framedBoom);
			float camTgt = framed ? framedBoom + stretch + CamTrim::Dist()
								  : camBase * (1.0f + config.camPullback * CameraMotionPolicy::PullbackScale(config.cameraMotion) * highSpeed)
					+ frame.motion.carPitch * 57.29578f * 17.0f * cameraMotionScale + stretch
					+ CamTrim::Dist();
			float cdr = 6.5f * dt;
			if (cdr > 1.0f) cdr = 1.0f;
			if (initializing && bicycle) state.distance = camTgt;
			state.distance += (camTgt - state.distance) * cdr;
			*(float*)(kSetting_ChaseCameraMax + 4) = state.distance;
			*(float*)(kSetting_VanityWheelMin + 4) = state.distance;
			//the engine aims the boom from its anchor at the zoom point, a short zoom lets seat and
			//shoulder offsets steer the whole boom, so the zoom point sits at the boom length
			*(float*)kEngine_ChaseZoom = state.distance;
			//a hopper's vertical presentation is its ride height average alone
			float hopperOffset = config.hopper
				? HopperRideHeight::Advance(state.hopperRide, frame.motion.hullZ, dt)
				: 0;
			if (!config.hopper) state.hopperRide = HopperRideHeight::State();
			if (orbitOwner) ChaseOrbit::Arm(config, framed ? frame.vehicleID : 0, framed ? frame.vehicleID : 0,
				(config.fixedWing && Plane::AimHeld()) || HungParts::FreeLook(frame.vehicleID), config.hopper && framed ? -hopperOffset : 0,
				frame.motion.airborne, dt);
			if (cameraMotionScale <= 0) state.shakeX = state.shakeZ = 0;
			//lateral lean, shake and vertical lag use camera-space shoulder offsets
			//rather than moving the player capsule away from its fixed safe height
			float swingFrac = fabsf(frame.motion.speed) / config.topSpeed;
			if (swingFrac > 1.0f) swingFrac = 1.0f;
			float lean = state.horizontalLag * config.lagHorizontal * state.swingScale
				* (1.0f + config.camSwingSpeed * swingFrac) * cameraMotionScale
				+ state.shakeX * 4.0f;
			if (lean > 40.0f) lean = 40.0f; else if (lean < -40.0f) lean = -40.0f;
			*(float*)(kSetting_OverShoulderPosX + 4) = lean;
			//final-pose sphere clearance owns collision after shoulder offsets
			state.clipLift = 0;
			float flightCameraLift = frame.presentation.flightLift;
			//framed hoppers carry the ride-height average in ChaseOrbit so pivot and aim move together
			float verticalFollow = config.hopper
				? (framed ? 0 : -hopperOffset)
				: -state.verticalLag * config.lagVertical * cameraMotionScale
					- frame.presentation.airLag * cameraMotionScale;
			//0x94ae40 rotates shoulder z with the view, the framed bicycle already has a hull/head pivot
			bool framedBicycle = framed && bicycle;
			float shoulder = framedBicycle ? 0 : config.camOffsetZ - frame.presentation.seatLift;
			*(float*)(kSetting_OverShoulderPosZ + 4) = shoulder + state.shakeZ
				+ state.landingKick * cameraImpactScale + verticalFollow
				+ state.clipLift - state.dive
				+ flightCameraLift + CamTrim::Height();
			state.seatLift = frame.presentation.seatLift;
			state.shoulderWritten = !framedBicycle;
		}
		//shake follows high-passed chassis acceleration with the same random-target
		//texture: rough ground shakes at any speed, smooth tarmac at top speed stays calm
		{
			float vertAccel = dt > 0.0001f ? (frame.motion.verticalSpeed - state.previousVerticalSpeed) / dt : 0;
			state.previousVerticalSpeed = frame.motion.verticalSpeed;
			float lpGain = 1.0f - powf(0.12f, dt);
			state.roadLong += (frame.motion.contactLong - state.roadLong) * lpGain;
			state.roadLateral += (frame.motion.contactLateral - state.roadLateral) * lpGain;
			state.roadVertical += (vertAccel - state.roadVertical) * lpGain;
			float hpLong = frame.motion.contactLong - state.roadLong;
			float hpLat = frame.motion.contactLateral - state.roadLateral;
			float hpVert = config.hopper ? 0 : vertAccel - state.roadVertical;
			float roughness = sqrtf(hpVert * hpVert
				+ 0.36f * (hpLong * hpLong + hpLat * hpLat));
			float shakeAmt = Remap(roughness, 3.0f, 12.0f, 0, 1.0f) * config.camRoadShake;
			float tremFrac = (fabsf(frame.motion.speed) / config.topSpeed - 0.55f) / 0.45f;
			if (tremFrac < 0) tremFrac = 0; else if (tremFrac > 1.0f) tremFrac = 1.0f;
			float trem = config.camSpeedShake * state.swingScale * tremFrac * tremFrac;
			if (trem > shakeAmt) shakeAmt = trem;
			shakeAmt *= CameraMotionPolicy::RoadShakeScale(config.cameraMotion,
				config.cameraRoadShakeEnabled);
			if (shakeAmt > 0 && !frame.motion.airborne) {
				state.shakeTimerZ -= dt;
				if (state.shakeTimerZ <= 0) { state.shakeTimerZ = 0.3f + (rand() % 100) * 0.002f; state.shakeTargetZ = 2.0f + (rand() % 100) * 0.07f; }
				state.shakeZ = Approach(state.shakeZ, state.shakeTargetZ * shakeAmt, 5.0f, dt);
				state.shakeTimerX -= dt;
				if (state.shakeTimerX <= 0) { state.shakeTimerX = 0.1f + (rand() % 100) * 0.002f; state.shakeTargetX = -0.3f + (rand() % 100) * 0.006f; }
				state.shakeX = Approach(state.shakeX, state.shakeTargetX * shakeAmt, 8.0f, dt);
			}
			else { state.shakeZ = Approach(state.shakeZ, 0, 5.0f, dt); state.shakeX = Approach(state.shakeX, 0, 5.0f, dt); }
			state.landingKick = Approach(state.landingKick, 0, 20.0f, dt);
			float verticalLagTarget = frame.motion.flight ? 0 : frame.motion.verticalVelocity * 2.6f;
			state.verticalLag = Approach(state.verticalLag, verticalLagTarget, 3.0f, dt);
		}
		}
		CameraLookDiagnostics::Motion(config, frame, true);
		return relAccel;
	}

	void FollowMount(PlayerCharacter* pc, const Config& config, float heading,
		float dt, bool freeLook, bool lookKey, bool viewSteer, bool viewAims)
	{
		if (auto* frame = HorseAnimTrace::Current()) {
			frame->steering.camera = 1;
			frame->steering.viewBefore = pc->rotation.z;
			frame->steering.viewSteer = viewSteer;
			frame->steering.freeLook = freeLook;
			frame->steering.lookBack = lookKey;
			frame->steering.viewCone = config.mountViewSteerCone;
		}
		State& state = s_state;
		float yawFollowRate = std::isfinite(config.camYawFollowRate)
			&& config.camYawFollowRate > 0
			? DrivingDynamics::Clamp(config.camYawFollowRate, 1.0f, 20.0f) : 4.0f;
		if (CameraMotionPolicy::SteadyChase(config.cameraMotion))
			yawFollowRate = CameraMotionPolicy::SteadyYawRate(yawFollowRate);
		if (!viewSteer) HorseLook::state.EndReturn();
		if (!state.initialized) {
			state.initialized = true;
			state.smoothYaw = heading;
			state.previousYaw = heading;
			state.mountLookHold = 0;
			state.lookBackBlend = 0;
			SetAngleZ(pc, pc->rotation.x, 0, heading);
		}
		else if (freeLook) {
			float yaw = pc->rotation.z, pitch = pc->rotation.x;
			HorseLook::state.View(yaw, pitch);
			state.smoothYaw = state.previousYaw = heading;
			state.mountLookHold = 0;
			state.lookBackBlend = 0;
			SetAngleZ(pc, pitch, 0, yaw);
		} else if (lookKey || state.lookBackBlend > 0.001f) {
			constexpr float kLookBackRate = 6.25f;
			float step = std::isfinite(dt) && dt > 0 ? kLookBackRate * dt : 1.0f;
			state.lookBackBlend = lookKey ? std::fmin(1.0f, state.lookBackBlend + step)
										  : std::fmax(0.0f, state.lookBackBlend - step);
			float eased = DrivingDynamics::Smooth(state.lookBackBlend);
			state.smoothYaw = state.previousYaw = heading;
			state.mountLookHold = 0;
			SetAngleZ(pc, pc->rotation.x, 0,
				LivingMount::WrapAngle(heading + 3.14159265f * eased));
		} else if (viewSteer && HorseLook::state.returning) {
			state.smoothYaw = state.previousYaw = heading;
			state.mountLookHold = 0;
			float pitch = pc->rotation.x;
			float yaw = HorseLook::state.Return(pc->rotation.z, state.lastYaw, pitch, state.lastPitch, dt);
			SetAngleZ(pc, pitch, 0, yaw);
		} else if (viewSteer) {
			//the view is the intent, so it only drifts back behind the horse while the
			//mouse rests. a hard turn leaves it trailing and the horse turns in frame
			bool looking = std::fabs(LivingMount::WrapAngle(pc->rotation.z - state.lastYaw)) > 0.0005f;
			state.mountLookHold = looking ? LivingMount::kViewHoldSeconds
				: state.mountLookHold > dt ? state.mountLookHold - dt : 0;
			state.smoothYaw = state.previousYaw = heading;
			SetAngleZ(pc, pc->rotation.x, 0, LivingMount::RecentreYaw(pc->rotation.z, heading, LivingMount::ViewRecentreRate(pc->rotation.z, heading, viewAims, state.mountLookHold, yawFollowRate), dt));
		} else {
			//with the keys steering, the view trails the heading at the profile's yaw
			//follow rate so the frame stays on the horse
			float d = heading - state.smoothYaw;
			while (d > 3.14159265f) d -= 6.2831853f;
			while (d < -3.14159265f) d += 6.2831853f;
			float cr = yawFollowRate * dt; if (cr > 1.0f) cr = 1.0f;
			state.smoothYaw = LivingMount::WrapAngle(state.smoothYaw + d * cr);
			float viewYaw = LivingMount::FollowYaw(
				pc->rotation.z, state.previousYaw, state.smoothYaw);
			state.previousYaw = state.smoothYaw;
			SetAngleZ(pc, pc->rotation.x, 0, viewYaw);
		}
		if (lookKey != state.lookBack)
			Log("mount: look-back %s", lookKey ? "on" : "off");
		state.lookBack = lookKey;
		state.lastYaw = pc->rotation.z;
		state.lastPitch = pc->rotation.x;
		if (auto* frame = HorseAnimTrace::Current()) {
			frame->steering.viewAfter = pc->rotation.z;
			frame->steering.lookHold = state.mountLookHold;
		}
	}

	//the rider is placed after the camera step, the shoulder height it wrote takes that placement's lift
	void SeatPlaced(float seatLift)
	{
		State& state = s_state;
		if (!state.shoulderWritten) return;
		*(float*)(kSetting_OverShoulderPosZ + 4) += state.seatLift - seatLift;
		state.seatLift = seatLift;
	}

	void MountBoom(const Config& config, float dt, float seatHeight, bool firstPerson, bool airborne, bool steppingOff)
	{
		State& state = s_state;
		float cameraStep = 6.5f * dt;
		if (cameraStep > 1.0f) cameraStep = 1.0f;
		//a horse has no hull to frame, its views step its own boom by the shared gaps around mid
		float viewDelta = RideViews::Cycles(config) ? RideViews::Gap(config) - config.camFrameGap : 0;
		float rideDist = config.camDistMin + viewDelta + CamTrim::Dist();
		//the low seat drops the camera anchor with the actor, the shoulder height pays
		//it back so the framing and every saved trim stay where the high seat had them
		float seatLift = config.mountLowSeat && !firstPerson ? config.seatZOffset - seatHeight : 0;
		float rideShoulderZ = config.camOffsetZ + CamTrim::Height() + seatLift;
		state.distance += (rideDist - state.distance) * cameraStep;
		unsigned ride = GetPlayerVehicle();
		float phase = steppingOff && !firstPerson ? RideTransition::HorseExitPhase(ride, s_exitLanding) : 0;
		s_exitPhase = LivingMount::Approach(s_exitPhase, phase, 1.5f * dt / HorseBoarding::kJogSeconds);
		float weight = firstPerson ? 0.f : DrivingCameraHandoffPolicy::Ease(s_exitPhase);
		float distance = state.distance, shoulderX = 0;
		if (weight > 0) BlendOnFootFraming(weight, distance, shoulderX, rideShoulderZ);
		*(float*)(kSetting_ChaseCameraMax + 4) = distance;
		*(float*)(kSetting_VanityWheelMin + 4) = distance;
		//the on-foot zoom would aim the boom and steer a drawn weapon's camera, the ride's own length does
		*(float*)kEngine_ChaseZoom = distance;
		*(float*)(kSetting_OverShoulderPosX + 4) = shoulderX;
		*(float*)(kSetting_OverShoulderPosZ + 4) = rideShoulderZ;
		if (!firstPerson) ChaseOrbit::Arm(config, 0, ride, false, 0, airborne, dt, steppingOff, weight, &s_exitLanding);
	}

	void InitializeMount(PlayerCharacter* pc, const Config& config, float heading)
	{
		s_exitPhase = 0;
		s_state.smoothYaw = s_state.previousYaw = heading;
		s_state.lastYaw = heading;
		//a horse steers toward the view, so its view starts on the heading whatever the mount look
		s_state.lastPitch = config.camMountBehind ? RideViews::RestPitch(config) * 0.01745329f : pc->rotation.x;
		SetAngleZ(pc, s_state.lastPitch, 0, heading);
		s_state.initialized = true;
	}

	void ResetFollow()
	{
		s_state.initialized = false;
		s_state.lookYaw = s_state.lookPitch = 0;
		s_state.recentre = {};
		s_state.aimView = {};
	}

	void ResetInitialization() { s_state.initialized = false; }

	void ResetLag()
	{
		s_state.horizontalLag = 0;
		s_state.verticalLag = 0;
		s_state.hopperRide = HopperRideHeight::State();
	}

	void ResetShake() { s_state.shakeZ = s_state.shakeX = 0; }

	void ResetAcceleration()
	{
		s_state.acceleration = 0;
		s_state.accelerationValid = false;
		s_state.dive = 0;
	}

	void ResetLook()
	{
		s_state.lookIn = s_state.lookApplied = s_state.roll = 0;
		s_state.aimView = {};
	}

	void HoldLook() { s_holdLook = true; }

	void ResetDirector()
	{
		s_state.director.active = false;
		s_state.director.weight = 0;
		s_state.director.rollTimer = s_state.director.calmTimer = 0;
	}

	void ResetRoadTexture()
	{
		s_state.roadLong = s_state.roadLateral = s_state.roadVertical = s_state.previousVerticalSpeed = 0;
	}

	void ClearLandingKick() { s_state.landingKick = 0; }
	void ResetClipLift() { s_state.clipLift = 0; }

	void EndFollow()
	{
		s_state.lookBack = false;
		s_state.initialized = false;
		ChaseOrbit::Disarm();
	}

	void SetSwingScale(const Config& config)
	{
		s_state.swingScale = 0.85f * powf(1200.0f / (config.mass > 1.0f ? config.mass : 1200.0f), 0.3f)
			* powf(config.topSpeed / 1878.0f, 0.25f);
		if (s_state.swingScale > 1.0f) s_state.swingScale = 1.0f;
		else if (s_state.swingScale < 0.35f) s_state.swingScale = 0.35f;
	}

	void SetDistance(float distance) { s_state.distance = distance; }

	void SetTrajectory(float yaw, bool tracking)
	{
		s_state.airYaw = yaw;
		s_state.airTracking = tracking;
	}

	void TrackFlight(float forwardSpeed, float horizontalSpeed,
		float velocityX, float velocityY, float yaw)
	{
		s_state.airTracking = forwardSpeed > 2.0f && horizontalSpeed > 4.0f;
		s_state.airYaw = s_state.airTracking ? atan2f(velocityX, velocityY) : yaw;
	}

	void StopTrajectory() { s_state.airTracking = false; }

	void AddLandingKick(float magnitude, float floor)
	{
		s_state.landingKick -= magnitude;
		if (s_state.landingKick < floor) s_state.landingKick = floor;
	}

	void WeaponImpulse()
	{
		s_state.landingKick -= 3.5f;
		s_state.shakeZ += 4.0f;
		s_state.shakeX += 2.0f;
	}

	void ImpactImpulse(const Config& config, float impactFrac, float hitSide)
	{
		s_state.landingKick -= 3.0f + impactFrac * 4.0f;
		if (s_state.landingKick < -8.0f) s_state.landingKick = -8.0f;
		float impactCameraScale = CameraMotionPolicy::ImpactScale(config.cameraMotion,
			config.cameraImpactEffectsEnabled);
		s_state.shakeZ -= (2.0f + impactFrac * 3.0f) * impactCameraScale;
		if (s_state.shakeZ < -6.0f) s_state.shakeZ = -6.0f;
		s_state.shakeX += hitSide * (1.0f + impactFrac * 2.0f) * impactCameraScale;
		if (s_state.shakeX < -4.0f) s_state.shakeX = -4.0f; else if (s_state.shakeX > 4.0f) s_state.shakeX = 4.0f;
		s_state.distance -= (12.0f + impactFrac * 20.0f) * impactCameraScale;
		float shortest = RideViews::Boom(config) - 40.0f;
		if (impactCameraScale > 0 && s_state.distance < shortest) s_state.distance = shortest;
	}
}
