#pragma once

#include <cmath>

namespace SupportFrameCore
{
	//widest angle between two wheel normals that still read as one surface
	constexpr float kClusterCos = 0.70f;
	//steepest face against the suspension axis a wheel stands on
	constexpr float kMinAlignment = 0.5f;
	//support tilt from world up the world-height helpers still read correctly
	constexpr float kWorldLevelUp = 0.90f;
	//droop past full travel a tyre keeps full and then no contact, as the vertical probes
	constexpr float kFullOvertravel = 18.0f;
	constexpr float kReleaseOvertravel = 70.0f;

	//one on ground that reads as level, fading to zero at the tilt the world-height helpers stop at
	inline float LevelBlend(float normalZ)
	{
		float blend = (normalZ - kWorldLevelUp) / 0.07f;
		return std::isfinite(blend) ? (blend < 0 ? 0 : blend > 1 ? 1
																 : blend)
									: 0;
	}

	inline float Dot(const float a[3], const float b[3])
	{
		return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	}

	inline void Cross(const float a[3], const float b[3], float out[3])
	{
		float x = a[1] * b[2] - a[2] * b[1];
		float y = a[2] * b[0] - a[0] * b[2];
		float z = a[0] * b[1] - a[1] * b[0];
		out[0] = x; out[1] = y; out[2] = z;
	}

	inline float Normalize(float v[3])
	{
		float length = std::sqrt(Dot(v, v));
		if (!std::isfinite(length) || length < 1.0e-6f) {
			v[0] = v[1] = v[2] = 0;
			return 0;
		}
		v[0] /= length; v[1] /= length; v[2] /= length;
		return length;
	}

	struct Contact
	{
		bool valid = false;
		float normal[3] = {};
	};

	struct Frame
	{
		bool valid = false;
		unsigned mask = 0;
		int count = 0;
		float up[3] = { 0, 0, 1 };
		float forward[3] = { 1, 0, 0 };
		float left[3] = { 0, 1, 0 };
	};

	//body forward laid into the support plane, body left when the nose points along the normal
	inline bool Basis(const float up[3], const float bodyForward[3], const float bodyLeft[3],
		float forward[3], float left[3])
	{
		constexpr float kMinProjected = 0.2f;
		float along = Dot(bodyForward, up);
		for (int i = 0; i < 3; i++) forward[i] = bodyForward[i] - up[i] * along;
		if (Normalize(forward) < kMinProjected) {
			float side = Dot(bodyLeft, up);
			for (int i = 0; i < 3; i++) left[i] = bodyLeft[i] - up[i] * side;
			if (Normalize(left) < kMinProjected) return false;
			Cross(left, up, forward);
			Normalize(forward);
		}
		Cross(up, forward, left);
		return Normalize(left) > 0.5f;
	}

	//the largest group of wheel normals that agree, ties go to the one nearest the body up
	inline Frame Build(const Contact (&contacts)[4], const float bodyForward[3],
		const float bodyLeft[3], const float bodyUp[3])
	{
		Frame frame;
		int best = -1, bestCount = 0;
		float bestAlignment = -2.0f;
		for (int i = 0; i < 4; i++) {
			if (!contacts[i].valid) continue;
			int count = 0;
			for (int j = 0; j < 4; j++)
				if (contacts[j].valid
					&& Dot(contacts[i].normal, contacts[j].normal) >= kClusterCos) count++;
			float alignment = Dot(contacts[i].normal, bodyUp);
			if (count > bestCount || (count == bestCount && alignment > bestAlignment)) {
				best = i;
				bestCount = count;
				bestAlignment = alignment;
			}
		}
		if (best < 0) return frame;
		float sum[3] = {};
		for (int j = 0; j < 4; j++) {
			if (!contacts[j].valid
				|| Dot(contacts[best].normal, contacts[j].normal) < kClusterCos) continue;
			frame.mask |= 1u << j;
			frame.count++;
			for (int i = 0; i < 3; i++) sum[i] += contacts[j].normal[i];
		}
		if (Normalize(sum) < 0.5f) return Frame();
		for (int i = 0; i < 3; i++) frame.up[i] = sum[i];
		if (!Basis(frame.up, bodyForward, bodyLeft, frame.forward, frame.left)) return Frame();
		frame.valid = true;
		return frame;
	}

	//axial spring force carried to the contact normal, grazing faces carry none
	inline float NormalForce(float axialForce, float alignment)
	{
		if (!std::isfinite(axialForce) || !std::isfinite(alignment) || axialForce <= 0
			|| alignment < kMinAlignment) return 0;
		return axialForce / alignment;
	}

	//share of a tyre on the surface, compression is along the axis and negative in droop
	inline float Support(float compression, float travel)
	{
		if (!std::isfinite(compression) || !std::isfinite(travel)) return 0;
		float beyond = -compression - travel;
		if (beyond <= kFullOvertravel) return 1.0f;
		if (beyond >= kReleaseOvertravel) return 0;
		float t = (beyond - kFullOvertravel) / (kReleaseOvertravel - kFullOvertravel);
		return 1.0f - t * t * (3.0f - 2.0f * t);
	}

	inline void TangentVelocity(const Frame& frame, const float velocity[3],
		float& forward, float& left)
	{
		forward = Dot(velocity, frame.forward);
		left = Dot(velocity, frame.left);
	}

	inline void TangentDelta(const Frame& frame, float dForward, float dLeft, float out[3])
	{
		for (int i = 0; i < 3; i++)
			out[i] = frame.forward[i] * dForward + frame.left[i] * dLeft;
	}

	//the hull vertices below its mid height, the corners that can touch the surface under the
	//car. corners stacked within kSkidStack across the plan are one, the lowest. past capacity the
	//corners spread over the plan, the farthest out first, so every end of the hull keeps a skid
	constexpr float kSkidStack = 10.0f;

	//air a skid keeps under its corner: up to the most it wants, never more than the corner has
	//left at full spring travel, so on level ground the springs always reach their own stop first
	inline float SkidMargin(float cornerHeight, float radius, float travel, float most, float least)
	{
		float spare = cornerHeight - radius - travel;
		if (!std::isfinite(spare)) return least;
		return spare > most ? most : spare < least ? least : spare;
	}

	inline int BottomPoints(const float (*points)[3], int count, float (*out)[3], int capacity)
	{
		if (count <= 0 || capacity <= 0) return 0;
		float low = points[0][2], high = points[0][2];
		for (int i = 1; i < count; i++) {
			if (points[i][2] < low) low = points[i][2];
			if (points[i][2] > high) high = points[i][2];
		}
		if (!std::isfinite(low) || !std::isfinite(high) || !(high > low)) return 0;
		float middle = (low + high) * 0.5f;
		constexpr int kMaxCandidates = 256;
		float candidate[kMaxCandidates][3];
		int found = 0;
		for (int i = 0; i < count && found < kMaxCandidates; i++) {
			const float* p = points[i];
			if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !(p[2] < middle)) continue;
			int same = -1;
			for (int k = 0; k < found && same < 0; k++) {
				float dx = candidate[k][0] - p[0], dy = candidate[k][1] - p[1];
				if (dx * dx + dy * dy < kSkidStack * kSkidStack) same = k;
			}
			if (same >= 0) {
				if (p[2] < candidate[same][2])
					for (int k = 0; k < 3; k++) candidate[same][k] = p[k];
				continue;
			}
			for (int k = 0; k < 3; k++) candidate[found][k] = p[k];
			found++;
		}
		if (found <= capacity) {
			for (int i = 0; i < found; i++)
				for (int k = 0; k < 3; k++) out[i][k] = candidate[i][k];
			return found;
		}
		float cx = 0, cy = 0;
		for (int i = 0; i < found; i++) { cx += candidate[i][0]; cy += candidate[i][1]; }
		cx /= found; cy /= found;
		float nearest[kMaxCandidates];
		for (int i = 0; i < found; i++) {
			float dx = candidate[i][0] - cx, dy = candidate[i][1] - cy;
			nearest[i] = dx * dx + dy * dy;
		}
		for (int chosen = 0; chosen < capacity; chosen++) {
			int best = 0;
			for (int i = 1; i < found; i++)
				if (nearest[i] > nearest[best]) best = i;
			for (int k = 0; k < 3; k++) out[chosen][k] = candidate[best][k];
			for (int i = 0; i < found; i++) {
				float dx = candidate[i][0] - candidate[best][0], dy = candidate[i][1] - candidate[best][1];
				float d = dx * dx + dy * dy;
				if (d < nearest[i]) nearest[i] = d;
			}
		}
		return capacity;
	}

	//angular impulse about the axis that changes the rate about it by delta, inverse
	//inertia row major in world axes
	inline bool AxisImpulse(const float inverseInertia[9], const float axis[3], float delta,
		float out[3])
	{
		float turned[3] = {
			inverseInertia[0] * axis[0] + inverseInertia[1] * axis[1] + inverseInertia[2] * axis[2],
			inverseInertia[3] * axis[0] + inverseInertia[4] * axis[1] + inverseInertia[5] * axis[2],
			inverseInertia[6] * axis[0] + inverseInertia[7] * axis[1] + inverseInertia[8] * axis[2] };
		float k = Dot(axis, turned);
		if (!std::isfinite(k) || k < 1.0e-12f || !std::isfinite(delta)) return false;
		float scale = delta / k;
		for (int i = 0; i < 3; i++) out[i] = axis[i] * scale;
		return true;
	}
}
