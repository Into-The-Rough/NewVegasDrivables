#include "CameraSettings.h"
#pragma once
#include "CameraTransitionApi.h"
#include "CameraShakeApi.h"
#include "CameraPositionTraceApi.h"

#include "camera/CameraTransitionMotion.h"
#include "camera/CameraRotation.h"

class TESObjectREFR;

namespace Drivables
{

	extern bool s_forced3rd;
	extern bool s_was3rd;
	extern UInt32 s_bicycleCameraLogFrames;
	extern UInt32 s_bicycleCameraPrepareCount;
	extern UInt32 s_bicycleCameraConsumedPrepareCount;
	extern SInt32 s_bicycleCameraPOV;
	extern UInt32 s_povRestoreFrames;
	extern CameraRiderPrepareFn s_originalCameraRiderPrepare;
	extern CameraUpdateFn s_originalCameraUpdate;
	extern CallDetour s_cameraRiderPrepareDetour;
	extern CallDetour s_cameraUpdateDetour;

	struct CameraQuaternion
	{
		float w = 1, x = 0, y = 0, z = 0;
	};


	extern NiVector3 s_lastCameraPosition;
	extern bool s_lastCameraValid;
	extern NiMatrix33 s_lastCameraRotation;
	extern NiMatrix33 s_lastCameraWorldRotate;
	extern NiVector3 s_lastCameraWorld;

	bool InitCameraTransitionDiagnostics();
	void FlushCameraTrace(const char* reason);
	double __fastcall CameraRiderPrepareHook(PlayerCharacter* pc, void*);
	int __fastcall CameraUpdateHook(void* cameraNode, void*, void* updateData);
	bool CameraAimRay(NiVector3& origin, NiVector3& direction);
	bool CameraAimPoint(NiVector3& out);
	void RestoreCameraState(PlayerCharacter* pc, VehicleCamera::ExitReason reason);
	void BeginRideCamera(PlayerCharacter* pc, bool preservePov = false);
	//a camera tap or wheel notches on the player's ride: the chase view cycle, or the plain first and third toggle
	void StepRideView(PlayerCharacter* pc, bool tap, int wheel);
	void PinRideCamera();
	//the first-person skeleton stands at the actor: its Camera1st is carried to this eye for the one world update, the distance carried is returned
	float AlignFirstPersonArms(PlayerCharacter* pc, const NiVector3& eye);
}
