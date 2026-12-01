#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "FlightShellTypes.h"

namespace HoverBikeClearanceBounds
{
	using FlightShell::Vec3;
	constexpr unsigned kCapacity = 2;
	constexpr float kGridGu = 2;
	constexpr float kMaximumExtentGu = 4096;

	struct Sphere
	{
		Vec3 center;
		float radius = 0;
	};
	struct Pose
	{
		Vec3 position;
		float basis[9] = { 1,0,0, 0,1,0, 0,0,1 };
		float scale = 1;
	};
	struct Bounds
	{
		Vec3 min, max;
	};
	struct Occupant
	{
		std::uint32_t refID = 0;
		std::uint32_t visualGeneration = 0;
		Sphere sphere;
		bool poseReady = false;
	};
	struct Result
	{
		Bounds bounds;
		std::uint32_t version = 0;
		unsigned count = 0;
		bool valid = false;
	};
	struct State
	{
		Result result;
		std::uint64_t ownerIdentity = 0;
		std::uint32_t refs[kCapacity] = {};
		std::uint32_t visuals[kCapacity] = {};
		float scale = 0;
		float margin = 0;
		bool accumulated = false;
	};

	inline bool Finite(Vec3 value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}

	inline bool ValidSphere(const Sphere& sphere)
	{
		return Finite(sphere.center) && std::isfinite(sphere.radius) && sphere.radius > 0;
	}

	inline bool ToLocal(const Sphere& sphere, const Pose& pose, Bounds& bounds)
	{
		if (!ValidSphere(sphere) || !Finite(pose.position)
			|| !std::isfinite(pose.scale) || pose.scale <= 0.001f) return false;
		double axes[3][3];
		for (unsigned axis = 0; axis < 3; ++axis) {
			for (unsigned component = 0; component < 3; ++component) {
				float value = pose.basis[axis * 3 + component];
				if (!std::isfinite(value)) return false;
				axes[axis][component] = value;
			}
			for (unsigned other = 0; other <= axis; ++other) {
				double dot = 0;
				for (unsigned component = 0; component < 3; ++component)
					dot += axes[axis][component] * axes[other][component];
				if (std::fabs(dot - (axis == other ? 1.0 : 0.0)) > 0.005) return false;
			}
		}
		double inverse[3][3];
		for (unsigned axis = 0; axis < 3; ++axis) {
			const double* a = axes[(axis + 1) % 3];
			const double* b = axes[(axis + 2) % 3];
			inverse[axis][0] = a[1] * b[2] - a[2] * b[1];
			inverse[axis][1] = a[2] * b[0] - a[0] * b[2];
			inverse[axis][2] = a[0] * b[1] - a[1] * b[0];
		}
		double determinant = 0;
		for (unsigned component = 0; component < 3; ++component)
			determinant += axes[0][component] * inverse[0][component];
		if (determinant < 0.98) return false;
		const double delta[3] = { double(sphere.center.x) - pose.position.x,
			double(sphere.center.y) - pose.position.y, double(sphere.center.z) - pose.position.z };
		float lower[3], upper[3];
		for (unsigned axis = 0; axis < 3; ++axis) {
			double center = 0, lengthSquared = 0;
			for (unsigned component = 0; component < 3; ++component) {
				inverse[axis][component] /= determinant * pose.scale;
				center += inverse[axis][component] * delta[component];
				lengthSquared += inverse[axis][component] * inverse[axis][component];
			}
			//the inverse row norm also contains the sphere under small rotation drift
			double extent = sphere.radius * std::sqrt(lengthSquared) + 0.02;
			if (std::fabs(center) + extent > kMaximumExtentGu) return false;
			lower[axis] = float(center - extent);
			upper[axis] = float(center + extent);
		}
		bounds = { {lower[0], lower[1], lower[2]}, {upper[0], upper[1], upper[2]} };
		return true;
	}

	inline Bounds Union(const Bounds& a, const Bounds& b)
	{
		return { {(std::min)(a.min.x, b.min.x), (std::min)(a.min.y, b.min.y), (std::min)(a.min.z, b.min.z)},
			{(std::max)(a.max.x, b.max.x), (std::max)(a.max.y, b.max.y), (std::max)(a.max.z, b.max.z)} };
	}

	inline bool Same(const Bounds& a, const Bounds& b)
	{
		return a.min.x == b.min.x && a.min.y == b.min.y && a.min.z == b.min.z
			&& a.max.x == b.max.x && a.max.y == b.max.y && a.max.z == b.max.z;
	}

	inline void BumpVersion(Result& result)
	{
		if (!++result.version) ++result.version;
	}

	inline const Result& Update(State& state, std::uint64_t ownerIdentity, const Pose& pose,
		const Occupant* occupants, unsigned count, float animationMarginLocalGu)
	{
		bool identityChanged = state.ownerIdentity != ownerIdentity || state.result.count != count
			|| state.scale != pose.scale || state.margin != animationMarginLocalGu;
		bool valid = ownerIdentity && occupants && count && count <= kCapacity
			&& std::isfinite(animationMarginLocalGu) && animationMarginLocalGu >= 0
			&& animationMarginLocalGu < kMaximumExtentGu;
		Bounds combined;
		if (valid) for (unsigned i = 0; i < count; ++i) {
			const Occupant& occupant = occupants[i];
			identityChanged |= state.refs[i] != occupant.refID || state.visuals[i] != occupant.visualGeneration;
			state.refs[i] = occupant.refID;
			state.visuals[i] = occupant.visualGeneration;
			Bounds local;
			if (!occupant.refID || !occupant.visualGeneration || !occupant.poseReady
				|| !ToLocal(occupant.sphere, pose, local)) valid = false;
			else combined = i ? Union(combined, local) : local;
		}
		state.ownerIdentity = ownerIdentity;
		state.result.count = count;
		state.scale = pose.scale;
		state.margin = animationMarginLocalGu;
		if (identityChanged) state.accumulated = false;
		if (valid) {
			auto lower = [animationMarginLocalGu](float value) {
				return std::floor((value - animationMarginLocalGu) / kGridGu) * kGridGu;
			};
			auto upper = [animationMarginLocalGu](float value) {
				return std::ceil((value + animationMarginLocalGu) / kGridGu) * kGridGu;
			};
			combined = { {lower(combined.min.x), lower(combined.min.y), lower(combined.min.z)},
				{upper(combined.max.x), upper(combined.max.y), upper(combined.max.z)} };
			if (state.accumulated) combined = Union(state.result.bounds, combined);
			if (!state.accumulated || !Same(state.result.bounds, combined)) identityChanged = true;
			state.result.bounds = combined;
			state.accumulated = true;
		}
		if (identityChanged || valid != state.result.valid) BumpVersion(state.result);
		state.result.valid = valid;
		return state.result;
	}
}
