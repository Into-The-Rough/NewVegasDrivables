#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/HavokUnits.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HullTouchTrace.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::HullTouchTrace {
	constexpr unsigned kRing = 32, kShown = 6;
	constexpr float kDemand = 0.5f, kStallSpeed = 0.5f, kPeriod = 1.0f;

	struct Touch {
		float local[3], normal[3], gap, time;
		uint32_t layer;
	};

	static Touch s_ring[kRing];
	static unsigned s_count = 0, s_next = 0, s_fresh = 0;
	static uintptr_t s_body = 0;
	static float s_clock = 0, s_wait = kPeriod;

	static void Note(const hkpRigidBody* body, const Contact& c)
	{
		//the transform columns are the hull's forward, left and up
		const auto& t = body->motion.motionState.transform;
		float d[3] = {c.position[0] - t.translation.x, c.position[1] - t.translation.y,
			c.position[2] - t.translation.z};
		//the separating normal points from body b to body a
		float sign = c.oursIsA ? 1.0f : -1.0f;
		Touch& touch = s_ring[s_next];
		for (unsigned axis = 0; axis < 3; ++axis) {
			const float* a = t.rotation.cr[axis];
			touch.local[axis] = (a[0] * d[0] + a[1] * d[1] + a[2] * d[2]) * HavokUnits::kGameUnitsPerPosition;
			touch.normal[axis] = (a[0] * c.normal[0] + a[1] * c.normal[1] + a[2] * c.normal[2]) * sign;
		}
		touch.gap = c.gap * HavokUnits::kGameUnitsPerPosition;
		touch.layer = c.layer;
		touch.time = s_clock;
		s_next = (s_next + 1) % kRing;
		if (s_count < kRing) ++s_count;
		++s_fresh;
	}

	static void Report(const hkpRigidBody* body, float speed)
	{
		const auto& r = body->motion.motionState.transform.rotation;
		constexpr float kDegrees = 57.2957795f;
		float pitch = std::asin((std::fmax)(-1.0f, (std::fmin)(1.0f, r.cr[0][2]))) * kDegrees;
		float roll = std::atan2(r.cr[1][2], r.cr[2][2]) * kDegrees;
		float massInv = body->motion.bodyMassInv;
		float weight = massInv > 0 ? 9.81f / massInv : 0;
		float share[4], total = 0;
		for (int w = 0; w < 4; w++) {
			share[w] = weight > 0 ? s_hkSuspN[w] / weight : 0;
			total += share[w];
		}
		Log("hull touch: veh %08X held %u new %u speed %.2f pitch %.1f roll %.1f N %.0f/%.0f/%.0f/%.0f weight %.2f/%.2f/%.2f/%.2f sum %.2f",
			s_vehRefID, s_count, s_fresh, speed, pitch, roll, s_hkSuspN[0], s_hkSuspN[1], s_hkSuspN[2],
			s_hkSuspN[3], share[0], share[1], share[2], share[3], total);
		unsigned pick[kShown];
		const char* tag[kShown];
		unsigned picked = 0;
		auto chosen = [&](unsigned i) {
			for (unsigned k = 0; k < picked; ++k)
				if (pick[k] == i) return true;
			return false;
		};
		auto take = [&](unsigned i, const char* name) {
			if (picked < kShown && !chosen(i)) {
				pick[picked] = i;
				tag[picked++] = name;
			}
		};
		if (s_count) {
			unsigned rear = 0, front = 0, low = 0;
			for (unsigned i = 1; i < s_count; ++i) {
				if (s_ring[i].local[0] < s_ring[rear].local[0]) rear = i;
				if (s_ring[i].local[0] > s_ring[front].local[0]) front = i;
				if (s_ring[i].local[2] < s_ring[low].local[2]) low = i;
			}
			take(rear, "rear");
			take(front, "front");
			take(low, "low");
		}
		while (picked < kShown) {
			unsigned deep = kRing;
			for (unsigned i = 0; i < s_count; ++i)
				if (!chosen(i) && (deep == kRing || s_ring[i].gap < s_ring[deep].gap)) deep = i;
			if (deep == kRing) break;
			take(deep, "deep");
		}
		for (unsigned k = 0; k < picked; ++k) {
			const Touch& t = s_ring[pick[k]];
			Log("hull touch %s: x %.0f y %.0f z %.0f n %.2f/%.2f/%.2f gap %.1f layer %u age %.1f",
				tag[k], t.local[0], t.local[1], t.local[2], t.normal[0], t.normal[1], t.normal[2], t.gap,
				t.layer, s_clock - t.time);
		}
	}

	void Update(const hkpRigidBody* body, const Contact* fresh, float dt)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!body || s_cur != &s_playerSession || !s_driving || s_aiDriving || s_cur->passiveMotion
			|| !s_cfg.tracked) {
			s_body = 0;
			return;
		}
		if (reinterpret_cast<uintptr_t>(body) != s_body) {
			s_body = reinterpret_cast<uintptr_t>(body);
			s_count = s_next = s_fresh = 0;
			s_wait = kPeriod;
		}
		s_clock += dt;
		if (fresh) Note(body, *fresh);
		float speed = std::sqrt(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX
			+ s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY);
		if ((s_actions.throttle <= kDemand && s_actions.reverse <= kDemand) || !(speed < kStallSpeed)) {
			s_wait = kPeriod;
			s_fresh = 0;
			return;
		}
		s_wait -= dt;
		if (s_wait > 0) return;
		s_wait = kPeriod;
		Report(body, speed);
		s_fresh = 0;
	}
}
