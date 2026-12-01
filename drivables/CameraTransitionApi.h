#pragma once
#include "Config.h"
#include "internal/Ni_types.h"
#include "camera/CameraTransitionMotion.h"

class TESObjectREFR;

namespace Drivables
{
	struct CameraTransitionState
	{
		static constexpr float kBicycleMountSeconds = .55f;
		UInt8 mode = 0;
		bool active = false;
		bool targetReady = false;
		bool seatPath = false;
		bool controlsHeld = false;
		bool hold = false;		//pin the view at the source, the mount approach turns the player under it
		//the source turns about the rider with the player's look so look input reaches the view in full
		bool carriesSource = false;
		bool sourceCarried = false;
		bool bicycleMount = false;
		UInt32 targetFrames = 0;
		UInt32 collisionFrame = UInt32(-1);
		float time = 0;
		float duration = 0.78f;
		NiVector3 sourcePosition = { 0, 0, 0 };
		NiVector3 seatPosition = { 0, 0, 0 };
		NiVector3 collisionRequested = { 0, 0, 0 };
		CameraTransitionMotion::CollisionCorrection<NiVector3> collision;
		NiMatrix33 sourceRotation;
		NiVector3 carriedPosition = {0, 0, 0};
		NiVector3 approachPosition = {0, 0, 0};
		NiMatrix33 carriedRotation;

		CameraTransitionState()
		{
			float* m = sourceRotation;
			float* c = carriedRotation;
			for (UInt32 i = 0; i < 9; i++) m[i] = c[i] = i % 4 ? 0.0f : 1.0f;
		}
	};

	extern CameraTransitionState s_cameraTransition;
	enum CameraTraceReason : UInt8
	{
		kCameraTraceMount = 1,
		kCameraTraceRecovery = 2,
		kCameraTraceJump = 3,
		kCameraTraceDismount = 4,
		kCameraTraceHorse = 5
	};
	bool BeginCameraTransition(UInt8 mode, TESObjectREFR* veh, const Config& cfg,
		bool sourceFirstPerson);
	void ArmCameraTrace(CameraTraceReason reason, bool traceHandoff = false);
	void TraceCameraHandoff(const char* stage);
}
