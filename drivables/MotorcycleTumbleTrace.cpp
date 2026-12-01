#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/SupportRide.h"
#include "drivables/MotorcycleTumbleTrace.h"
#include "dynamics/MotorcycleTumbleCapture.h"
#include "drivables/Log.h"

namespace Drivables::MotorcycleTumbleTrace {
	using namespace MotorcycleTumbleCapture;
	static Capture s_capture;
	static unsigned s_read = 0, s_episode = 0;

	void Observe(float dt, bool nearGround, bool clearAir, uint32_t event)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (s_capture.ready || s_cur != &s_playerSession || !s_driving || s_aiDriving
			|| s_cur->passiveMotion || s_mountPhase || !s_cfg.motorcycle || !s_cfg.bicycle
			|| s_cfg.hoverBike || !HkActive() || !s_hkBody) return;
		const auto& motion = ((hkpRigidBody*)s_hkBody)->motion;
		const auto& rotation = motion.motionState.transform.rotation;
		const auto& angular = motion.angVelocity;
		NiVector3 normal;
		SupportRide::QueryUp(normal);
		float forwardUp = rotation.cr[0][0] * normal.x + rotation.cr[0][1] * normal.y + rotation.cr[0][2] * normal.z;
		float bodyUp = rotation.cr[2][0] * normal.x + rotation.cr[2][1] * normal.y + rotation.cr[2][2] * normal.z;
		constexpr float degrees = 57.2957795f;
		Sample sample;
		sample.vehicle = s_vehRefID;
		sample.body = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(s_hkBody));
		sample.frame = DrivablesFrame();
		sample.dt = dt;
		sample.event = event;
		sample.pitch = std::atan2(rotation.cr[0][2], rotation.cr[2][2]) * degrees;
		sample.roadPitch = std::atan2(forwardUp, bodyUp) * degrees;
		sample.pitchRate = -(angular.x * rotation.cr[1][0] + angular.y * rotation.cr[1][1] + angular.z * rotation.cr[1][2]) * degrees;
		sample.visualPitch = s_fPitchApply;
		sample.up = s_hkFrame.upDot;
		sample.supportUp = SupportRide::Up(s_hkFrame.upDot);
		sample.tippedTime = s_hkRollover.tippedTime;
		sample.touchAge = s_hkLastTouchAge;
		sample.speed = s_dynamics.forward;
		sample.throttle = s_actions.throttle;
		sample.brake = s_actions.brake;
		sample.reverse = s_actions.reverse;
		sample.airInput = s_cur->motorcycleAirPitchInput;
		sample.airDelta = s_cur->motorcycleAirPitchDelta;
		HkBodyTouch touch;
		sample.flags = (s_airborne ? kAirborne : 0) | (clearAir ? kClearAir : 0)
			| (nearGround ? kNearGround : 0) | (SupportRide::Engaged() ? kSupport : 0)
			| (HkRecentBodyTouch(.05f, touch) ? kBodyTouch : 0)
			| (s_impactBailoutPending ? kRelease : 0) | (s_hkRollover.active ? kRollover : 0)
			| (s_balanceBailoutPending ? kBalanceRelease : 0);
		for (unsigned i = 0; i < 2; i++) {
			sample.support[i] = s_cur->springs.fWheelSupport[i * 2];
			sample.spring[i] = s_hkSuspN[i * 2];
		}
		sample.angular[0] = angular.x;
		sample.angular[1] = angular.y;
		sample.angular[2] = angular.z;
		sample.linear[0] = motion.linVelocity.x;
		sample.linear[1] = motion.linVelocity.y;
		sample.linear[2] = motion.linVelocity.z;
		s_capture.Offer(sample);
	}

	void Update(float dt)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		s_capture.Advance(dt);
		if (!s_capture.ready) return;
		if (!s_read) {
			++s_episode;
			Log("moto tumble %u: begin ref %08X body %08X reason %u samples %u; reasons tip=1 inverted=2 release=4 rollover=8; flags airborne=1 clearair=2 near=4 support=8 touch=16 release=32 rollover=64 balance-release=128; pitch/rate nose-up degrees, native v/w havok units/rad/s, air input/delta last applied", s_episode, s_capture.vehicle, s_capture.body, s_capture.reason, s_capture.count);
		}
		for (unsigned budget = 0; budget < 4 && s_read < s_capture.count; ++budget, ++s_read) {
			const auto& s = s_capture.At(s_read);
			Log("moto tumble %u: t %+.3f frame %u dt %.4f pitch %.1f road %.1f rate %.1f visual %.1f up %.3f/%.3f flags %u event %u dwell %.3f touchage %.3f speed %.2f controls %.2f/%.2f/%.2f air %.2f/%.4f support %.2f/%.2f spring %.0f/%.0f v %.3f/%.3f/%.3f w %.3f/%.3f/%.3f",
				s_episode, s.time - s_capture.triggerTime, s.frame, s.dt, s.pitch, s.roadPitch, s.pitchRate, s.visualPitch,
				s.up, s.supportUp, s.flags, s.event, s.tippedTime, s.touchAge, s.speed,
				s.throttle, s.brake, s.reverse, s.airInput, s.airDelta, s.support[0], s.support[1], s.spring[0], s.spring[1],
				s.linear[0], s.linear[1], s.linear[2], s.angular[0], s.angular[1], s.angular[2]);
		}
		if (s_read == s_capture.count) {
			Log("moto tumble %u: end", s_episode);
			s_read = 0;
			s_capture.Finish();
		}
	}
}
