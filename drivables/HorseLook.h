#pragma once
#include "LivingMount.h"
#include "camera/LookRecentrePolicy.h"

namespace Drivables::HorseLook
{
	constexpr unsigned kTapMilliseconds = 250;
	//radians the view may drift during a tap, a hand on the mouse still counts as a tap
	constexpr float kTapLookTolerance = 0.15f;

	//the release eases straight back to the reins with the look recentre spring
	inline LookRecentrePolicy::Tuning ReturnTuning()
	{
		LookRecentrePolicy::Tuning tuning;
		tuning.delay = 0;
		tuning.speedMin = 0;
		tuning.speedFull = 0;
		return tuning;
	}

	struct State
	{
		unsigned owner = 0;
		bool held = false;
		unsigned pressedAt = 0;
		bool tapPending = false, holdViewed = false, lookMoved = false, tapDropped = false;
		float holdYaw = 0, holdPitch = 0;
		bool returning = false;
		LookRecentrePolicy::State spring;

		void Capture(unsigned vehicle, bool down, unsigned now = 0, bool allowTap = false)
		{
			if (owner != vehicle || !vehicle) { *this = {}; owner = vehicle; }
			if (!vehicle) return;
			if (!allowTap) tapPending = false;
			if (down && !held) {
				pressedAt = now;
				holdViewed = lookMoved = false;
				tapPending = false;
				returning = false;
			}
			if (held && !down) {
				bool quick = allowTap && now - pressedAt < kTapMilliseconds;
				tapPending = quick && !lookMoved;
				tapDropped = quick && lookMoved;
				returning = holdViewed;
				spring = {};
			}
			held = down;
		}

		bool Detached() const { return held; }
		bool TakeTap() { bool tap = tapPending; tapPending = false; return tap; }
		bool TakeDrop()
		{
			bool drop = tapDropped;
			tapDropped = false;
			return drop;
		}

		void View(float& yaw, float& pitch)
		{
			if (!Detached()) return;
			if (!holdViewed) { holdYaw = yaw; holdPitch = pitch; holdViewed = true; }
			if (std::fabs(LivingMount::WrapAngle(yaw - holdYaw)) > kTapLookTolerance
				|| std::fabs(pitch - holdPitch) > kTapLookTolerance) lookMoved = true;
		}

		//the yaw the reins follow, the camera's except while a look holds or eases back
		float Intent(float cameraYaw) const
		{
			return (held && holdViewed) || returning ? holdYaw : cameraYaw;
		}

		//mouse travel during the return moves the reins and the camera together
		float Return(float cameraYaw, float lastYaw, float& cameraPitch, float lastPitch, float dt)
		{
			if (!returning) return cameraYaw;
			holdYaw = LivingMount::WrapAngle(holdYaw + LivingMount::WrapAngle(cameraYaw - lastYaw));
			holdPitch = LivingMount::Clamp(holdPitch + (cameraPitch - lastPitch), -1.35f, 1.35f);
			float yaw = LivingMount::WrapAngle(cameraYaw - holdYaw);
			float pitch = cameraPitch - holdPitch;
			LookRecentrePolicy::Tuning tuning = ReturnTuning();
			auto event = LookRecentrePolicy::Advance(spring, tuning, LookRecentrePolicy::Input::None, true,
				1.0f, dt, yaw, pitch);
			if (event == LookRecentrePolicy::Event::Settled
				|| (!spring.returning && std::fabs(yaw) <= LookRecentrePolicy::kStartOffset
					&& std::fabs(pitch) <= LookRecentrePolicy::kStartOffset)) {
				returning = false;
				cameraPitch = holdPitch;
				return holdYaw;
			}
			cameraPitch = holdPitch + pitch;
			return LivingMount::WrapAngle(holdYaw + yaw);
		}

		float Return(float cameraYaw, float lastYaw, float dt)
		{
			float pitch = holdPitch;
			return Return(cameraYaw, lastYaw, pitch, holdPitch, dt);
		}

		void EndReturn() { returning = false; }
	};

	extern State state;
	void CaptureInput();
}
