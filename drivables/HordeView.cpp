#include "nvse/GameAPI.h"
#include "internal/netimmerse.h"
#include "HordeView.h"
#include <cmath>
#include <cstdint>

namespace Drivables::HordeView {
	constexpr uint32_t kAllPlanes = 0x3F;
	constexpr float kTurnCosine = 0.9961947f;
	constexpr float kProjectionAngle = 0.0436332f;
	constexpr float kTravelLimit = 128.0f;
	constexpr float kAxisTolerance = 0.01f;
	constexpr float kBoundsPadding = 1.0f;
	static NiFrustumPlanes s_planes;
	static NiTransform s_previousTransform;
	static NiFrustum s_previousFrustum;
	static bool s_previous = false, s_valid = false;

	static bool Valid(const NiVector3& point)
	{
		return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
	}

	static bool Valid(const NiTransform& transform, const NiFrustum& frustum)
	{
		const auto& view = frustum.viewPort;
		if (!Valid(transform.translate) || !std::isfinite(transform.scale) || transform.scale <= 0 || !std::isfinite(view.l) || !std::isfinite(view.r) || !std::isfinite(view.t) || !std::isfinite(view.b) || !std::isfinite(frustum.dNear) || !std::isfinite(frustum.dFar) || view.l >= view.r || view.b >= view.t || frustum.dNear <= 0 || frustum.dFar <= frustum.dNear) return false;
		for (uint32_t a = 0; a < 3; ++a) {
			for (uint32_t b = a; b < 3; ++b) {
				float dot = 0;
				for (uint32_t row = 0; row < 3; ++row) dot += transform.rotate.cr[row][a] * transform.rotate.cr[row][b];
				if (!std::isfinite(dot) || std::fabs(dot - (a == b ? 1.0f : 0.0f)) > kAxisTolerance) return false;
			}
		}
		return true;
	}

	static bool Stable(const NiTransform& transform, const NiFrustum& frustum)
	{
		if (!s_previous) return false;
		float x = transform.translate.x - s_previousTransform.translate.x;
		float y = transform.translate.y - s_previousTransform.translate.y;
		float z = transform.translate.z - s_previousTransform.translate.z;
		if (x * x + y * y + z * z > kTravelLimit * kTravelLimit) return false;
		for (uint32_t axis = 0; axis < 3; ++axis) {
			float dot = 0;
			for (uint32_t row = 0; row < 3; ++row) dot += transform.rotate.cr[row][axis] * s_previousTransform.rotate.cr[row][axis];
			if (dot < kTurnCosine) return false;
		}
		const auto& view = frustum.viewPort;
		const auto& previous = s_previousFrustum.viewPort;
		if (frustum.ortho != s_previousFrustum.ortho || frustum.dNear != s_previousFrustum.dNear || frustum.dFar != s_previousFrustum.dFar) return false;
		if (frustum.ortho) return view.l == previous.l && view.r == previous.r && view.t == previous.t && view.b == previous.b;
		auto close = [](float a, float b) {
			return std::fabs(std::atan(a) - std::atan(b)) <= kProjectionAngle;
		};
		return close(view.l, previous.l) && close(view.r, previous.r) && close(view.t, previous.t) && close(view.b, previous.b);
	}

	void Capture()
	{
		s_valid = false;
		//0x524c90 reads the scene graph and 0x6629f0 returns its camera at +0xac
		auto* scene = *reinterpret_cast<SceneGraph**>(0x11DEB7C);
		NiCamera* camera = scene ? scene->camera : nullptr;
		if (!camera) {
			s_previous = false;
			return;
		}
		NiTransform transform(camera->m_transformWorld);
		NiFrustum frustum;
		frustum.viewPort.SetPS(camera->frustum.viewPort.PS());
		frustum.dNear = camera->frustum.dNear;
		frustum.dFar = camera->frustum.dFar;
		frustum.ortho = camera->frustum.ortho;
		if (!Valid(transform, frustum)) {
			s_previous = false;
			return;
		}
		bool stable = Stable(transform, frustum);
		s_previousTransform = transform;
		s_previousFrustum.viewPort.SetPS(frustum.viewPort.PS());
		s_previousFrustum.dNear = frustum.dNear;
		s_previousFrustum.dFar = frustum.dFar;
		s_previousFrustum.ortho = frustum.ortho;
		s_previous = true;
		if (!stable) return;
		//sdk set wrapper is in unlinked ni_types.cpp, native thiscall leaves the mask untouched
		reinterpret_cast<void(__thiscall*)(NiFrustumPlanes*, const NiFrustum*, const NiTransform*)>(0xA74E10)(&s_planes, &frustum, &transform);
		for (const auto& plane : s_planes.cullingPlanes) {
			if (!Valid(plane.nrm) || !std::isfinite(plane.offset)) return;
		}
		s_valid = true;
	}

	void Reset()
	{
		s_previous = false;
		s_valid = false;
	}

	bool Visible(const NiBound& bound, float margin)
	{
		if (!s_valid || !Valid(bound.center) || !std::isfinite(bound.radius) || bound.radius <= 0 || !std::isfinite(margin) || margin < 0) return true;
		NiBound padded(bound);
		padded.radius += margin + kBoundsPadding;
		if (!std::isfinite(padded.radius)) return true;
		NiFrustumPlanes planes = s_planes;
		planes.activePlanes = kAllPlanes;
		//native test ignores ecx, returns al, retn 8, and clears planes fully containing this bound
		return reinterpret_cast<bool(__stdcall*)(const NiBound*, NiFrustumPlanes*)>(0xC4A6E0)(&padded, &planes);
	}
}
