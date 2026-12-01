#pragma once

#include <cmath>
#include <cstdint>
#include "FlightShellTypes.h"
#include "VertibirdGear.h"

namespace LandingFootprint
{
	using FlightShell::Vec3;
	constexpr unsigned kWheelCount = 4;
	constexpr float kRestGap = VertibirdGear::kRestGap;
	constexpr float kProbeHalfWidth = 6.0f;
	constexpr float kProbeHalfHeight = 1.0f;
	constexpr float kProbeRadiusHk = 0.05f;
	constexpr float kMaximumSlopeDegrees = 8.0f;
	constexpr float kMaximumUnevenGu = 10.0f;
	constexpr float kMaximumWheelSpreadGu = 28.0f;
	constexpr float kSurveySeconds = 0.12f;
	constexpr float kMaximumAge = 0.45f;
	constexpr float kSurveyHeightGu = 1900.0f;
	constexpr float kSurveyDepthGu = 2400.0f;
	constexpr float kProbeAboveGu = 128.0f;
	//wheel-bottom centroids measured from the deployed onebody mesh, root space
	constexpr Vec3 kWheels[kWheelCount] = {
		{ -331.914f, -0.160f, -25.998f },
		{ -7.102f, -203.854f, -29.130f },
		{ -5.614f, 203.223f, -23.862f },
		{ 221.407f, 2.968f, -25.996f }
	};
	//a search for level ground takes the centre, then rings of eight, each ring turned half a spoke from the last
	constexpr unsigned kSearchRings = 5;
	constexpr unsigned kSearchSpokes = 8;
	constexpr float kSearchStepGu = 300.0f;
	constexpr unsigned kSearchSites = 1 + kSearchRings * kSearchSpokes;
	enum Status : std::uint8_t { kUnknown, kSafe, kEdge, kSlope, kUneven, kObstructed };
	struct Pose
	{
		Vec3 position;
		float basis[9] = { 1,0,0, 0,1,0, 0,0,1 };
		float scale = 1;
	};
	struct Sample
	{
		bool valid = false;
		bool support = false;
		bool obstructed = false;
		float groundZ = 0;
		Vec3 normal = { 0,0,1 };
	};
	struct Result
	{
		Status status = kUnknown;
		std::uint8_t supportedWheels = 0;
		std::uint8_t supportMask = 0;
		float slopeDegrees = 0;
		float unevenGu = 0;
		float wheelSpreadGu = 0;
		float restOriginZ = 0;
		float gap = 0;
	};
	inline bool Finite(Vec3 v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}
	inline bool Valid(const Pose& pose)
	{
		if (!Finite(pose.position) || !std::isfinite(pose.scale) || pose.scale <= 0) return false;
		for (float value : pose.basis) if (!std::isfinite(value)) return false;
		return true;
	}
	inline Sample Classify(const FlightShell::CastResult& result, float startZ, float depth, float scale)
	{
		Sample out;
		out.valid = result.valid && std::isfinite(startZ) && std::isfinite(depth) && depth > 0
			&& std::isfinite(scale) && scale > 0 && Finite(result.supportNormal)
			&& std::isfinite(result.supportFraction) && result.supportFraction >= 0 && result.supportFraction <= 1
			&& std::isfinite(result.obstructionFraction) && result.obstructionFraction >= 0 && result.obstructionFraction <= 1
			&& (!result.trafficVeto || (std::isfinite(result.trafficFraction)
				&& result.trafficFraction >= 0 && result.trafficFraction <= 1));
		out.support = out.valid && result.hasSupport;
		out.normal = result.hasSupport ? result.supportNormal : Vec3{ 0,0,1 };
		//box getAabb includes its convex radius; remove the whole probe bottom
		out.groundZ = startZ - result.supportFraction * depth - kProbeHalfHeight * scale
			- kProbeRadiusHk * FlightShell::kGameUnitsPerHavokPos;
		out.obstructed = result.startOverlap
			|| (result.trafficVeto && result.trafficFraction <= result.supportFraction)
			|| (result.hasObstruction
				&& (result.supportFraction - result.obstructionFraction) * depth > 2.0f * scale);
		return out;
	}
	inline Vec3 SearchOffset(unsigned site)
	{
		if (!site || site >= kSearchSites) return {0, 0, 0};
		unsigned ring = 1 + (site - 1) / kSearchSpokes;
		float angle = ((site - 1) % kSearchSpokes + (ring % 2 ? 0.0f : 0.5f)) * 6.28318531f / kSearchSpokes;
		return {std::sin(angle) * ring * kSearchStepGu, std::cos(angle) * ring * kSearchStepGu, 0};
	}
	inline Vec3 WheelOffset(const Pose& pose, unsigned wheel)
	{
		const Vec3& p = kWheels[wheel];
		const float* m = pose.basis;
		return { (m[0] * p.x + m[3] * p.y + m[6] * p.z) * pose.scale,
			(m[1] * p.x + m[4] * p.y + m[7] * p.z) * pose.scale,
			(m[2] * p.x + m[5] * p.y + m[8] * p.z) * pose.scale };
	}
	inline bool Current(const Pose& measured, const Pose& now, float age)
	{
		if (!Valid(measured) || !Valid(now) || !std::isfinite(age) || age < 0
			|| age > kMaximumAge || std::fabs(measured.scale - now.scale) > 0.001f) return false;
		for (unsigned i = 0; i < kWheelCount; i++) {
			Vec3 a = WheelOffset(measured, i), b = WheelOffset(now, i);
			float dx = b.x + now.position.x - a.x - measured.position.x;
			float dy = b.y + now.position.y - a.y - measured.position.y;
			if (dx * dx + dy * dy > 24.0f * 24.0f * now.scale * now.scale
				|| std::fabs(a.z - b.z) > 4.0f * now.scale) return false;
		}
		//normal vertical flight keeps the datum; a warp does not
		return std::fabs(now.position.z - measured.position.z) <= 500.0f * now.scale;
	}
	inline Result Evaluate(const Pose& pose, const Sample (&samples)[kWheelCount])
	{
		Result out;
		if (!Valid(pose)) return out;
		Vec3 points[kWheelCount];
		float minRequired = 1.0e30f, maxRequired = -1.0e30f;
		bool blocked = false;
		float minNormalZ = 1;
		for (unsigned i = 0; i < kWheelCount; i++) {
			const Sample& sample = samples[i];
			if (!sample.valid || !std::isfinite(sample.groundZ) || !Finite(sample.normal)) return out;
			blocked |= sample.obstructed;
			if (!sample.support) continue;
			float nlen = std::sqrt(sample.normal.x * sample.normal.x
				+ sample.normal.y * sample.normal.y + sample.normal.z * sample.normal.z);
			if (nlen < 0.001f) return Result();
			float nz = sample.normal.z / nlen;
			if (nz < minNormalZ) minNormalZ = nz;
			out.supportedWheels++;
			out.supportMask |= static_cast<std::uint8_t>(1u << i);
			Vec3 offset = WheelOffset(pose, i);
			points[i] = { offset.x, offset.y, sample.groundZ - pose.position.z };
			float required = sample.groundZ - offset.z;
			if (!Finite(points[i]) || !std::isfinite(required)) return Result();
			if (required < minRequired) minRequired = required;
			if (required > maxRequired) maxRequired = required;
		}
		if (blocked) { out.status = kObstructed; return out; }
		if (out.supportedWheels != kWheelCount) { out.status = kEdge; return out; }
		//fit the two independent wheel baselines, then test every wheel against the plane
		Vec3 a = { points[3].x - points[0].x, points[3].y - points[0].y, points[3].z - points[0].z };
		Vec3 b = { points[2].x - points[1].x, points[2].y - points[1].y, points[2].z - points[1].z };
		float determinant = a.x * b.y - a.y * b.x;
		if (std::fabs(determinant) < pose.scale * pose.scale) return Result();
		float gx = (a.z * b.y - a.y * b.z) / determinant;
		float gy = (a.x * b.z - a.z * b.x) / determinant;
		float minResidual = 1.0e30f, maxResidual = -1.0e30f;
		for (const Vec3& point : points) {
			float residual = point.z - gx * point.x - gy * point.y;
			if (residual < minResidual) minResidual = residual;
			if (residual > maxResidual) maxResidual = residual;
		}
		float planeSlope = std::atan(std::sqrt(gx * gx + gy * gy));
		float normalSlope = std::acos(minNormalZ < -1 ? -1 : minNormalZ > 1 ? 1 : minNormalZ);
		out.slopeDegrees = (planeSlope > normalSlope ? planeSlope : normalSlope) * 57.2957795f;
		out.unevenGu = maxResidual - minResidual;
		out.wheelSpreadGu = maxRequired - minRequired;
		out.restOriginZ = maxRequired + (kRestGap - 29.130f) * pose.scale;
		out.gap = pose.position.z - out.restOriginZ + kRestGap * pose.scale;
		if (!std::isfinite(out.slopeDegrees) || !std::isfinite(out.unevenGu)
			|| !std::isfinite(out.wheelSpreadGu) || !std::isfinite(out.restOriginZ)
			|| !std::isfinite(out.gap)) return Result();
		out.status = out.slopeDegrees > kMaximumSlopeDegrees ? kSlope
			: out.unevenGu > kMaximumUnevenGu * pose.scale ? kUneven
			: out.wheelSpreadGu > kMaximumWheelSpreadGu * pose.scale ? kSlope : kSafe;
		return out;
	}
}
