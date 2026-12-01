#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/SuspensionContactShadow.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/SceneApi.h"
#include "drivables/TravelStop.h"
#include "drivables/TrackBeltSupport.h"
#include "drivables/Log.h"
#include "dynamics/TravelStopCore.h"
#include <cmath>

namespace Drivables::TravelStop
{
	//m/s of fall or deg/s of roll a stop must change before the player's log hears about it
	constexpr float kTraceSpeed = 0.5f;
	constexpr float kTraceRoll = 2.0f;
	static unsigned s_traceBudget = 400;

	static void Corner(int w, float front, float rear, float half, float& ax, float& ay)
	{
		ax = w < 2 ? front : -rear;
		float axleHalf = SuspensionContactShadow::AxleHalfTrack(w, half,
			s_cfg.suspensionHalfTrackF, s_cfg.suspensionHalfTrackR);
		ay = (w & 1) ? -axleHalf : axleHalf;
	}

	static void CornerXY(const hkpMotion& motion, float ax, float ay, float& x, float& y)
	{
		const auto& rotation = motion.motionState.transform.rotation;
		const auto& origin = motion.motionState.transform.translation;
		float hx = ax / kGameUnitsPerHavok, hy = ay / kGameUnitsPerHavok;
		x = (origin.x + rotation.cr[0][0] * hx + rotation.cr[1][0] * hy) * kGameUnitsPerHavok;
		y = (origin.y + rotation.cr[0][1] * hx + rotation.cr[1][1] * hy) * kGameUnitsPerHavok;
	}

	static void StationXY(const hkpMotion& motion, const TrackBeltStops::Stop& stop, float scale, float& x, float& y)
	{
		const auto& rotation = motion.motionState.transform.rotation;
		float hz = stop.z * scale / kGameUnitsPerHavok;
		CornerXY(motion, stop.x * scale, stop.y * scale, x, y);
		x += rotation.cr[2][0] * hz * kGameUnitsPerHavok;
		y += rotation.cr[2][1] * hz * kGameUnitsPerHavok;
	}

	bool GroundNormal(float front, float rear, float half, float out[3])
	{
		if (!HkActive() || !s_hkBody) return false;
		const hkpMotion& motion = ((hkpRigidBody*)s_hkBody)->motion;
		float px[4], py[4], pz[4];
		for (int w = 0; w < 4; w++) {
			if (!s_fPhHit[w] || !std::isfinite(s_cur->springs.fGndZ[w])) return false;
			float ax, ay;
			Corner(w, front, rear, half, ax, ay);
			CornerXY(motion, ax, ay, px[w], py[w]);
			pz[w] = s_cur->springs.fGndZ[w];
		}
		TravelStopCore::Plane plane = TravelStopCore::FitPlane(px, py, pz);
		if (!plane.valid) return false;
		TravelStopCore::Normal(plane, out);
		return true;
	}

	//each wheel at full spring travel is a rigid contact on its probe hit, as is each belt station at its stop
	void Apply(TESObjectREFR* veh, float dt, float front, float rear, float half)
	{
		bool player = s_cur == &s_playerSession;
		if (!veh || !HkActive() || !s_hkBody || !s_hkRoot || !s_hkRef || !UsesTyreContact(s_cfg)
			|| UsesSuspensionContactAuthority(s_cfg) || !std::isfinite(dt) || dt <= 0) return;
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		hkpMotion& motion = body->motion;
		if (motion.type != hkpMotion::kMotionType_Box && motion.type != hkpMotion::kMotionType_Sphere)
			return;
		const float* m = &s_hkRoot->m_transformWorld.rotate.cr[0][0];
		const auto& rotation = motion.motionState.transform.rotation;
		const auto& com = motion.motionState.sweptTransform.centerOfMass1;
		float bodyZ = s_hkRef->position.z;
		bool live[4] = {};
		float gap[4] = {}, px[4] = {}, py[4] = {}, pz[4] = {};
		int count = 0;
		for (int w = 0; w < 4; w++) {
			if (!s_fPhHit[w] || !std::isfinite(s_cur->springs.fGndZ[w])) continue;
			float ax, ay;
			Corner(w, front, rear, half, ax, ay);
			float travel = TravelStopCore::StopTravel(w < 2 ? s_cfg.travelF : s_cfg.travelR);
			gap[w] = travel - (s_cur->springs.fGndZ[w] - (bodyZ + m[6] * ax + m[7] * ay));
			if (!TravelStopCore::Climbable(gap[w], w < 2 ? s_cfg.wheelRadF : s_cfg.wheelRadR)) continue;
			CornerXY(motion, ax, ay, px[w], py[w]);
			pz[w] = s_cur->springs.fGndZ[w];
			live[w] = true;
			++count;
		}
		const TrackBeltSupport::Ground* belt = nullptr;
		unsigned stations = TrackBeltSupport::Grounds(veh->refID, DrivablesFrame(), belt);
		bool beltLive[TrackBeltStops::kMax] = {};
		float beltGap[TrackBeltStops::kMax] = {}, beltX[TrackBeltStops::kMax] = {}, beltY[TrackBeltStops::kMax] = {};
		unsigned beltCount = 0;
		const float beltScale = std::isfinite(s_hkRoot->m_transformWorld.scale) && s_hkRoot->m_transformWorld.scale > 0
			? s_hkRoot->m_transformWorld.scale
			: 1.0f;
		for (unsigned i = 0; i < stations; i++) {
			const TrackBeltStops::Stop& stop = belt[i].stop;
			beltGap[i] = TrackBeltStops::Gap(stop, bodyZ + (m[6] * stop.x + m[7] * stop.y + m[8] * stop.z) * beltScale, belt[i].ground);
			if (!TrackBeltStops::Engages(stop, beltGap[i])) continue;
			StationXY(motion, stop, beltScale, beltX[i], beltY[i]);
			beltLive[i] = true;
			++beltCount;
		}
		if (!count && !beltCount) return;
		TravelStopCore::Plane plane;
		if (count == 4) plane = TravelStopCore::FitPlane(px, py, pz);
		float normal[3];
		float length = TravelStopCore::Normal(plane, normal);
		hkVector4 axis(normal[0], normal[1], normal[2], 0);
		hkVector4 point[4];
		float inverse[4] = {}, allowed[4] = {}, accumulated[4] = {};
		for (int w = 0; w < 4; w++) {
			if (!live[w]) continue;
			point[w] = hkVector4(px[w] / kGameUnitsPerHavok, py[w] / kGameUnitsPerHavok,
				pz[w] / kGameUnitsPerHavok, 0);
			float ignored = 0;
			//sphere motion reverses the angular term of the velocity, the inverse mass is sign free
			motion.GetProjectedPointVelocity(&point[w], &axis, &ignored, &inverse[w]);
			allowed[w] = TravelStopCore::AllowedApproach(gap[w] / length / kGameUnitsPerHavok, dt);
		}
		hkVector4 beltPoint[TrackBeltStops::kMax];
		float beltInverse[TrackBeltStops::kMax] = {}, beltAllowed[TrackBeltStops::kMax] = {};
		float beltImpulse[TrackBeltStops::kMax] = {};
		//a parked band grips its faces with the tyre grip the solver gave its side's driven patch
		bool held = beltCount && s_dynamics.parkingBrake && body->pWorld;
		hkVector4 beltTangent[TrackBeltStops::kMax][2];
		float beltGrip[TrackBeltStops::kMax] = {}, tangentInverse[TrackBeltStops::kMax][2] = {};
		float beltFriction[TrackBeltStops::kMax][2] = {}, fall[3] = {};
		//world+0x10 is the next step's gravity, a held station's rows act on the velocity the step integrates
		if (held) {
			const hkVector4& gravity = body->pWorld->gravity;
			fall[0] = dt * gravity.x;
			fall[1] = dt * gravity.y;
			fall[2] = dt * gravity.z;
		}
		for (unsigned i = 0; i < stations; i++) {
			if (!beltLive[i]) continue;
			const float* n = belt[i].normal;
			beltPoint[i] = hkVector4(beltX[i] / kGameUnitsPerHavok, beltY[i] / kGameUnitsPerHavok,
				belt[i].ground / kGameUnitsPerHavok, 0);
			hkVector4 face(n[0], n[1], n[2], 0);
			float ignored = 0;
			motion.GetProjectedPointVelocity(&beltPoint[i], &face, &ignored, &beltInverse[i]);
			beltAllowed[i] = TrackBeltStops::Allowed(beltGap[i] / kGameUnitsPerHavok, n, dt,
				TrackBeltStops::kRecovery / kGameUnitsPerHavok);
			if (!held) continue;
			float along[3] = {rotation.cr[0][0], rotation.cr[0][1], rotation.cr[0][2]};
			float into = along[0] * n[0] + along[1] * n[1] + along[2] * n[2];
			for (int k = 0; k < 3; k++) along[k] -= into * n[k];
			float length = sqrtf(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
			if (!(length > 1.0e-3f)) continue;
			for (int k = 0; k < 3; k++) along[k] /= length;
			beltTangent[i][0] = hkVector4(along[0], along[1], along[2], 0);
			beltTangent[i][1] = hkVector4(n[1] * along[2] - n[2] * along[1], n[2] * along[0] - n[0] * along[2],
				n[0] * along[1] - n[1] * along[0], 0);
			for (int k = 0; k < 2; k++)
				motion.GetProjectedPointVelocity(&beltPoint[i], &beltTangent[i][k], &ignored, &tangentInverse[i][k]);
			//patches 2 and 3 stand on the hull's +y and -y sides as Corner places them
			beltGrip[i] = s_dynamics.patch[belt[i].stop.y >= 0 ? 2 : 3].mu;
		}
		float vzBefore = motion.linVelocity.z;
		const float nose[3] = { rotation.cr[0][0], rotation.cr[0][1], rotation.cr[0][2] };
		float rollBefore = motion.angVelocity.x * nose[0] + motion.angVelocity.y * nose[1]
			+ motion.angVelocity.z * nose[2];
		bool stopped[4] = {};
		bool carrying = false;
		for (int pass = 0; pass < TrackBeltStops::kHeldPasses; pass++) {
			if (pass == TravelStopCore::kPasses && !carrying) break;
			for (int w = 0; w < 4; w++) {
				if (!live[w]) continue;
				const hkVector4& v = motion.linVelocity;
				const hkVector4& a = motion.angVelocity;
				float rx = point[w].x - com.x, ry = point[w].y - com.y, rz = point[w].z - com.z;
				float vx = v.x + a.y * rz - a.z * ry;
				float vy = v.y + a.z * rx - a.x * rz;
				float vz = v.z + a.x * ry - a.y * rx;
				float approach = -(vx * normal[0] + vy * normal[1] + vz * normal[2]);
				float delta = TravelStopCore::Step(approach, allowed[w], inverse[w], accumulated[w]);
				if (delta == 0) continue;
				hkVector4 impulse(normal[0] * delta, normal[1] * delta, normal[2] * delta, 0);
				motion.ApplyPointImpulse(&impulse, &point[w]);
				stopped[w] |= accumulated[w] > 0;
			}
			for (unsigned i = 0; i < stations; i++) {
				if (!beltLive[i]) continue;
				const float* n = belt[i].normal;
				const hkVector4& v = motion.linVelocity;
				const hkVector4& a = motion.angVelocity;
				float rx = beltPoint[i].x - com.x, ry = beltPoint[i].y - com.y, rz = beltPoint[i].z - com.z;
				float vx = v.x + a.y * rz - a.z * ry;
				float vy = v.y + a.z * rx - a.x * rz;
				float vz = v.z + a.x * ry - a.y * rx;
				if (held) {
					vx += fall[0];
					vy += fall[1];
					vz += fall[2];
				}
				float approach = -(vx * n[0] + vy * n[1] + vz * n[2]);
				float delta = TravelStopCore::Step(approach, beltAllowed[i], beltInverse[i], beltImpulse[i]);
				if (delta != 0) {
					hkVector4 impulse(n[0] * delta, n[1] * delta, n[2] * delta, 0);
					motion.ApplyPointImpulse(&impulse, &beltPoint[i]);
				}
				carrying |= held && beltImpulse[i] > 0;
				if (!(beltGrip[i] > 0)) continue;
				const hkVector4& t0 = beltTangent[i][0];
				const hkVector4& t1 = beltTangent[i][1];
				vx = v.x + a.y * rz - a.z * ry + fall[0];
				vy = v.y + a.z * rx - a.x * rz + fall[1];
				vz = v.z + a.x * ry - a.y * rx + fall[2];
				float slip[2] = {vx * t0.x + vy * t0.y + vz * t0.z, vx * t1.x + vy * t1.y + vz * t1.z};
				float change[2];
				TrackBeltStops::Grip(slip, tangentInverse[i], beltGrip[i] * beltImpulse[i], beltFriction[i], change);
				if (change[0] == 0 && change[1] == 0) continue;
				hkVector4 friction(t0.x * change[0] + t1.x * change[1], t0.y * change[0] + t1.y * change[1],
					t0.z * change[0] + t1.z * change[1], 0);
				motion.ApplyPointImpulse(&friction, &beltPoint[i]);
			}
		}
		float gripped[3] = {};
		for (unsigned i = 0; i < stations; i++) {
			if (!(beltGrip[i] > 0)) continue;
			const hkVector4& t0 = beltTangent[i][0];
			const hkVector4& t1 = beltTangent[i][1];
			gripped[0] += t0.x * beltFriction[i][0] + t1.x * beltFriction[i][1];
			gripped[1] += t0.y * beltFriction[i][0] + t1.y * beltFriction[i][1];
			gripped[2] += t0.z * beltFriction[i][0] + t1.z * beltFriction[i][1];
		}
		if (beltCount)
			TrackBeltSupport::Note(veh->refID, player, belt, beltGap, beltImpulse, stations, motion.bodyMassInv, dt,
				held, sqrtf(gripped[0] * gripped[0] + gripped[1] * gripped[1] + gripped[2] * gripped[2]));
		if (!player || !s_traceBudget) return;
		constexpr float toMetres = kGameUnitsPerHavok / 70.0f, toDegrees = 57.2958f;
		float taken = (motion.linVelocity.z - vzBefore) * toMetres;
		float rollAfter = motion.angVelocity.x * nose[0] + motion.angVelocity.y * nose[1]
			+ motion.angVelocity.z * nose[2];
		if (std::fabs(taken) < kTraceSpeed && std::fabs(rollAfter - rollBefore) * toDegrees < kTraceRoll)
			return;
		--s_traceBudget;
		Log("travel stop: %08X took %.2f m/s, roll rate %.0f>%.0f deg/s, roll %.0f deg, gap %.1f/%.1f/%.1f/%.1f, stopped %u%u%u%u, ground rise %.2f, dt %.4f",
			veh->refID, taken, rollBefore * toDegrees, rollAfter * toDegrees,
			asinf(rotation.cr[1][2] < -1 ? -1 : rotation.cr[1][2] > 1 ? 1 : rotation.cr[1][2]) * toDegrees,
			live[0] ? gap[0] : -99.0f, live[1] ? gap[1] : -99.0f, live[2] ? gap[2] : -99.0f, live[3] ? gap[3] : -99.0f,
			stopped[0] ? 1u : 0u, stopped[1] ? 1u : 0u, stopped[2] ? 1u : 0u, stopped[3] ? 1u : 0u,
			length > 1 ? sqrtf(length * length - 1) : 0.0f, dt);
	}
}
