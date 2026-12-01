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
#include "drivables/LoopCamera.h"
#include "drivables/SupportRide.h"
#include "drivables/SceneQueries.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/Racing.h"
#include "drivables/RideContinuation.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::LoopCamera
{
	constexpr float kEnterUp = 0.5f;
	constexpr float kLeaveUp = 0.9f;
	constexpr UInt32 kLoopBase = 0x011C5D, kBigLoopBase = 0x011C60;
	constexpr float kEnterSpeed = 140, kStopSpeed = 70, kStopTime = 0.25f;
	//game units from the car to the camera, square to the loop
	constexpr float kSideDistance = 700.0f;
	//the body origin sits on the road, the shot frames the middle of the car
	constexpr float kCentreHeight = 60.0f;
	constexpr float kBlendIn = 3.0f;
	constexpr float kBlendOut = 2.5f;

	struct State
	{
		bool active = false;
		float weight = 0;
		UInt32 frame = 0, owner = 0;
		float stopped = 0;
		float side[2] = {};
		NiVector3 previous = NiVector3(0, 0, 0);
		NiVector3 position = NiVector3(0, 0, 0);
		NiVector3 target = NiVector3(0, 0, 0);
	};

	static State s_state;
	static UInt32 s_generation = 0;
	static bool s_busy = false;

	void Reset()
	{
		s_state = State();
		++s_generation;
	}

	static bool OnLoop(TESObjectREFR* vehicle, const NiVector3& origin, const NiVector3& up)
	{
		static UInt32 loop = 0, bigLoop = 0;
		static bool resolved = false;
		if (!resolved) {
			loop = Racing::ResolveForm("New Vegas Drivables.esm", kLoopBase);
			bigLoop = Racing::ResolveForm("New Vegas Drivables.esm", kBigLoopBase);
			resolved = true;
		}
		if (!loop && !bigLoop) return false;
		SceneQueries::Context query;
		query.driveBody = s_hkBody;
		query.frame = DrivablesFrame();
		NiVector3 from(origin.x + up.x * 60, origin.y + up.y * 60, origin.z + up.z * 60);
		NiVector3 to(origin.x - up.x * 120, origin.y - up.y * 120, origin.z - up.z * 120);
		TESObjectREFR* hit = nullptr;
		float fraction = 1;
		bool complete = false;
		if (!SceneQueries::ProbeRay(query, {from, to, VehicleFilterInfo(vehicle, LAYER_CAMERAPICK), true, vehicle->refID},
				{&fraction, nullptr, &hit, nullptr, nullptr, nullptr, &complete})
			|| !complete || !std::isfinite(fraction) || fraction < 0 || fraction > 1) return false;
		UInt32 base = hit && hit->baseForm ? hit->baseForm->refID : 0;
		return base && (base == loop || base == bigLoop);
	}

	void Update(TESObjectREFR* vehicle, float dt)
	{
		if (s_busy) return;
		if (!vehicle || !s_hkRoot || !s_playerSession.driving || vehicle->refID != s_playerSession.vehRefID
			|| s_playerSession.transition.phase || s_mountPhase || !std::isfinite(dt) || dt <= 0 || dt > 0.25f) {
			Reset();
			return;
		}
		UInt32 frame = DrivablesFrame(), owner = vehicle->refID;
		NiVector3 origin = vehicle->position;
		if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) {
			Reset();
			return;
		}
		if (s_state.owner != owner || frame - s_state.frame > 1) {
			Reset();
			s_state.owner = owner;
			s_state.frame = frame;
			s_state.previous = origin;
			return;
		}
		if (s_state.frame == frame) return;
		float dx = origin.x - s_state.previous.x, dy = origin.y - s_state.previous.y, dz = origin.z - s_state.previous.z;
		float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (!std::isfinite(distance) || distance > 1000) {
			Reset();
			return;
		}
		float speed = distance / dt;
		if (!std::isfinite(speed)) {
			Reset();
			return;
		}
		s_state.frame = frame;
		s_state.previous = origin;
		const float* m = &s_hkRoot->m_transformWorld.rotate.cr[0][0];
		NiVector3 up(m[2], m[5], m[8]), left(m[1], m[4], 0);
		if (!std::isfinite(up.x) || !std::isfinite(up.y) || !std::isfinite(up.z)
			|| !std::isfinite(left.x) || !std::isfinite(left.y)) {
			Reset();
			return;
		}
		float surfaceUp = 1;
		bool engaged = SupportRide::SurfaceUp(surfaceUp);
		bool enter = engaged && surfaceUp < kEnterUp && speed >= kEnterSpeed;
		bool track = false;
		if (enter || s_state.active) {
			s_busy = true;
			struct Scope {
				~Scope() { s_busy = false; }
			} scope;
			auto token = RideContinuation::CapturePlayer(vehicle);
			UInt32 generation = s_generation;
			track = OnLoop(vehicle, origin, up);
			if (generation != s_generation || !RideContinuation::CurrentPlayer(token)) {
				Reset();
				return;
			}
		}
		s_state.stopped = speed < kStopSpeed ? s_state.stopped + dt : 0;
		if (!s_state.active && enter && track) {
			//the car's left laid flat, a loop turns about it so it stays put all the way round
			float lx = left.x, ly = left.y, length = std::sqrt(lx * lx + ly * ly);
			if (length > 0.3f) {
				s_state.active = true;
				s_state.side[0] = lx / length;
				s_state.side[1] = ly / length;
				Log("evt: LOOP SHOT enter up %.2f side %.2f/%.2f", surfaceUp, s_state.side[0], s_state.side[1]);
			}
		} else if (s_state.active && (!engaged || !track || surfaceUp > kLeaveUp || s_state.stopped >= kStopTime)) {
			s_state.active = false;
			Log("evt: LOOP SHOT leave engaged %u track %u up %.2f speed %.1f", engaged ? 1u : 0u, track ? 1u : 0u, surfaceUp, speed);
		}
		float rate = (s_state.active ? kBlendIn : kBlendOut) * dt;
		if (rate > 1.0f) rate = 1.0f;
		s_state.weight += ((s_state.active ? 1.0f : 0) - s_state.weight) * rate;
		if (!s_state.active && s_state.weight < 0.01f) s_state.weight = 0;
		s_state.target = NiVector3(origin.x + up.x * kCentreHeight, origin.y + up.y * kCentreHeight,
			origin.z + up.z * kCentreHeight);
		s_state.position = NiVector3(s_state.target.x + s_state.side[0] * kSideDistance,
			s_state.target.y + s_state.side[1] * kSideDistance, s_state.target.z);
	}

	bool View(NiVector3& position, NiVector3& target, float& weight)
	{
		if (s_state.weight <= 0 || !s_playerSession.driving || s_state.owner != s_playerSession.vehRefID
			|| s_playerSession.transition.phase || s_mountPhase || DrivablesFrame() - s_state.frame > 1) return false;
		position = s_state.position;
		target = s_state.target;
		weight = s_state.weight;
		return true;
	}
}
