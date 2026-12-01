#pragma once
#include <cstdint>

class NiAVObject;

namespace Drivables {
	struct Config;
}

namespace Drivables::DrivingCameraMotion {
	struct Frame;
}

namespace Drivables::CameraLookDiagnostics {
	enum class Stage {
		MotionBefore,
		MotionAfter,
		CameraBefore,
		ClearanceBefore,
		ClearanceAfter,
		CameraAfter
	};

	enum CameraFlags : uint32_t {
		Transition = 1,
		Shot = 2,
		HeadEye = 4,
		Clearance = 8,
		Vats = 16,
		Thermal = 32,
		Director = 64,
		RideTransition = 128,
		Mount = 256,
		LoopShot = 512,
		FlybyShot = 1024,
		MissileShot = 2048,
		BeamShot = 4096,
		Handoff = 8192
	};

	//off until the debug ini asks for it: recording costs little, writing the trace out is a visible hitch
	void SetEnabled(bool enabled);
	void Tick(uint32_t owner, bool paused);
	void Motion(const Config& config, const DrivingCameraMotion::Frame& frame, bool after);
	void Camera(Stage stage, const NiAVObject* camera, uint32_t flags = 0);
	void End();
}
