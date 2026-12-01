#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/Config.h"
#include "camera/DrivingCameraMotion.h"
#include "drivables/BeamStation.h"
#include <cmath>

namespace Drivables::BeamStation
{
	//the hold bites in about a third of a second and lets go over twice that
	constexpr float kEngageRate = 3.0f;
	constexpr float kReleaseRate = 1.5f;
	//the look point follows a lifted body closely but never snaps between the foot and the body
	constexpr float kAimTau = 0.12f;
	//the orbit follows the look angles through a short lag, so a flick does not throw the view
	constexpr float kOrbitTau = 0.18f;
	constexpr float kElevationMin = 0.25f;
	constexpr float kElevationMax = 1.2f;

	static float s_hold = 0;
	static bool s_viewValid = false;
	static bool s_aimValid = false;
	static float s_yaw = 0, s_elevation = 0;
	static NiVector3 s_position{ 0, 0, 0 }, s_target{ 0, 0, 0 };

	static float Wrap(float a)
	{
		while (a > 3.14159265f) a -= 6.2831853f;
		while (a < -3.14159265f) a += 6.2831853f;
		return a;
	}

	static float Smooth(float t) { return t * t * (3.0f - 2.0f * t); }

	static bool Finite(const NiVector3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

	void Update(float dt, bool held, TESObjectREFR* vehicle, const Config& config, const NiVector3* focus)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		s_hold += (held ? kEngageRate : -kReleaseRate) * dt;
		s_hold = s_hold < 0 ? 0 : s_hold > 1.0f ? 1.0f : s_hold;
		s_viewValid = false;
		if (!vehicle || s_hold <= 0) { s_aimValid = false; return; }
		const NiVector3& at = vehicle->position;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!Finite(at) || !pc) { s_aimValid = false; return; }
		//the ride camera keeps the player's angles as its look, so the view orbits the hull on
		//them: round on the yaw, a fraction of the pitch up and over, both through a lag. the ride
		//camera's idle recentre is held off while the view is up, it would drag the orbit back
		float yaw = pc->rotation.z, pitch = pc->rotation.x;
		if (!std::isfinite(yaw) || !std::isfinite(pitch)) { s_aimValid = false; return; }
		DrivingCameraMotion::HoldLook();
		float back = config.tractorBeamViewBack, height = config.tractorBeamViewHeight;
		float distance = sqrtf(back * back + height * height);
		float elevationTgt = atan2f(height, back) + pitch * config.tractorBeamViewPitchGain;
		elevationTgt = elevationTgt < kElevationMin ? kElevationMin : elevationTgt > kElevationMax ? kElevationMax : elevationTgt;
		if (s_aimValid) {
			float k = 1.0f - expf(-dt / kOrbitTau);
			s_yaw = Wrap(s_yaw + Wrap(yaw - s_yaw) * k);
			s_elevation += (elevationTgt - s_elevation) * k;
		}
		else { s_yaw = yaw; s_elevation = elevationTgt; }
		float reach = cosf(s_elevation) * distance;
		s_position = { at.x - sinf(s_yaw) * reach, at.y - cosf(s_yaw) * reach, at.z + sinf(s_elevation) * distance };
		NiVector3 aim = focus && Finite(*focus) ? *focus : NiVector3{ at.x, at.y, at.z - config.tractorBeamViewDrop };
		if (s_aimValid) {
			float k = 1.0f - expf(-dt / kAimTau);
			s_target = { s_target.x + (aim.x - s_target.x) * k, s_target.y + (aim.y - s_target.y) * k,
				s_target.z + (aim.z - s_target.z) * k };
		}
		else s_target = aim;
		s_aimValid = true;
		s_viewValid = true;
	}

	float Hold() { return s_hold; }

	bool CameraActive() { return s_viewValid && s_hold > 0.001f; }

	bool CameraView(NiVector3& position, NiVector3& target, float& blend)
	{
		if (!CameraActive()) return false;
		position = s_position;
		target = s_target;
		blend = Smooth(s_hold);
		return true;
	}

	void Release()
	{
		s_hold = 0;
		s_viewValid = s_aimValid = false;
	}

	void Reset() { Release(); }
}
