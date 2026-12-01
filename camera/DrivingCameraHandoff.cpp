#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "CameraRotation.h"
#include "drivables/RideApi.h"
#include "drivables/Log.h"
#include "DrivingCameraClearance.h"
#include "DrivingCameraHandoff.h"
#include "DrivingCameraHandoffPolicy.h"
#include <cmath>

namespace Drivables::DrivingCameraHandoff {
	namespace Policy = DrivingCameraHandoffPolicy;
	constexpr float kMaximumMove = 1000;

	struct State {
		uint32_t owner = 0, frame = 0;
		bool pending = false, active = false;
		Policy::State motion;
		NiTransform source, output;
		NiVector3 anchor = NiVector3(0, 0, 0);
	};

	static Policy::Point PointOf(const NiVector3& value) { return {value.x, value.y, value.z}; }
	static NiVector3 VectorOf(Policy::Point value) { return NiVector3(value.x, value.y, value.z); }

	static State s_state;
	static uint32_t s_generation = 0;
	static bool s_busy = false;

	static bool Finite(const NiTransform& pose)
	{
		for (unsigned i = 0; i < 9; ++i)
			if (!std::isfinite(((const float*)pose.rotate)[i])) return false;
		return std::isfinite(pose.translate.x) && std::isfinite(pose.translate.y)
			&& std::isfinite(pose.translate.z) && std::isfinite(pose.scale) && pose.scale > 0.0001f;
	}

	static void Copy(NiTransform& to, const NiTransform& from)
	{
		to = from;
		//the sdk assignment copies 48 bytes, excluding scale
		to.scale = from.scale;
	}

	static bool World(NiAVObject* camera, NiTransform& pose)
	{
		Copy(pose, camera->m_transformLocal);
		if (camera->m_parent) {
			const auto& parent = camera->m_parent->m_transformWorld;
			if (!Finite(parent)) return false;
			pose.rotate = parent.rotate;
			pose.rotate.MultiplyMatrices(camera->m_transformLocal.rotate);
			pose.translate.SetPS((parent.rotate * camera->m_transformLocal.translate.PS())
					* _mm_set_ps1(parent.scale)
				+ parent.translate.PS());
			pose.scale *= parent.scale;
		}
		return Finite(pose);
	}

	static bool Publish(NiAVObject* camera, const NiTransform& pose)
	{
		NiTransform local;
		Copy(local, pose);
		if (camera->m_parent) {
			const auto& parent = camera->m_parent->m_transformWorld;
			if (!Finite(parent)) return false;
			NiTransform inverse;
			camera->m_parent->m_transformWorld.GetInverse(inverse);
			local.rotate = inverse.rotate;
			local.rotate.MultiplyMatrices(pose.rotate);
			local.translate.SetPS((inverse.rotate * pose.translate.PS())
					* _mm_set_ps1(inverse.scale)
				+ inverse.translate.PS());
			local.scale *= inverse.scale;
		}
		if (!Finite(local)) return false;
		Copy(camera->m_transformLocal, local);
		return true;
	}

	void Reset()
	{
		s_state.owner = 0;
		s_state.pending = s_state.active = false;
		++s_generation;
	}

	void Capture(NiAVObject* camera, PlayerCharacter* player, uint32_t owner, uint32_t frame)
	{
		if (s_busy) return;
		if (!camera || !player || !owner || owner != GetPlayerVehicle() || !Finite(camera->m_transformWorld)) {
			Reset();
			return;
		}
		Copy(s_state.source, camera->m_transformWorld);
		Copy(s_state.output, s_state.source);
		s_state.anchor = player->position;
		s_state.owner = owner;
		s_state.frame = frame;
		s_state.pending = true;
		s_state.active = false;
		s_state.motion = {};
	}

	bool Apply(NiAVObject* camera, PlayerCharacter* player, uint32_t owner, uint32_t frame, float dt)
	{
		if (s_busy || (!s_state.pending && !s_state.active)) return false;
		if (!camera || !player || !owner || owner != GetPlayerVehicle() || s_state.owner != owner
			|| frame - s_state.frame > 4 || !std::isfinite(dt) || dt <= 0 || dt > 0.2f) {
			Reset();
			return false;
		}
		if (s_state.active && s_state.frame == frame) return Publish(camera, s_state.output);
		NiTransform target;
		if (!World(camera, target)) {
			Reset();
			return false;
		}
		NiVector3 movement(player->position.x - s_state.anchor.x, player->position.y - s_state.anchor.y,
			player->position.z - s_state.anchor.z);
		float distance = std::sqrt(movement.x * movement.x + movement.y * movement.y + movement.z * movement.z);
		if (!std::isfinite(distance) || distance > kMaximumMove) {
			Reset();
			return false;
		}
		s_state.source.translate.x += movement.x;
		s_state.source.translate.y += movement.y;
		s_state.source.translate.z += movement.z;
		s_state.anchor = player->position;
		if (s_state.pending) {
			s_state.pending = false;
			s_state.active = true;
			Log("camera handoff: begin owner %08X duration %.2f", owner, Policy::kDuration);
		}
		s_busy = true;

		struct Scope {
			~Scope() { s_busy = false; }
		} scope;

		uint32_t generation = s_generation;
		bool refused = s_state.motion.refused;
		Policy::Point last = PointOf(s_state.output.translate);
		Policy::Point position = Policy::Advance(s_state.motion, dt, PointOf(s_state.source.translate), last,
			last + PointOf(movement), PointOf(target.translate), [player](Policy::Point from, Policy::Point to) {
				return DrivingCameraClearance::HandoffPath(player, VectorOf(from), VectorOf(to));
			});
		if (generation != s_generation || owner != GetPlayerVehicle() || player != PlayerCharacter::GetSingleton()) {
			Reset();
			return false;
		}
		if (!refused && s_state.motion.refused)
			Log("camera handoff: position path blocked owner %08X, %s chase placement", owner,
				s_state.motion.converge >= Policy::kConverge ? "taking" : "converging to");
		NiTransform pose;
		Copy(pose, target);
		BlendCameraRotation(s_state.source.rotate, target.rotate, Policy::Rotation(s_state.motion), pose.rotate);
		pose.translate = VectorOf(position);
		if (!Publish(camera, pose)) {
			Reset();
			return false;
		}
		Copy(s_state.output, pose);
		s_state.frame = frame;
		if (Policy::Done(s_state.motion)) {
			Log("camera handoff: complete owner %08X position %s", owner, s_state.motion.refused ? "converged" : "blended");
			Reset();
		}
		return true;
	}
}
