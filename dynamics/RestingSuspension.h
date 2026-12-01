#pragma once
#include "HavokBody.h"

namespace RestingSuspension
{
	struct Corner
	{
		float x = 0, y = 0, ground = 0, mass = 0, travel = 0;
	};
	struct Pose
	{
		float z = 0, forwardZ = 0, leftZ = 0;
		float force[4] = {}, compression[4] = {};
	};
	enum Failure { kOk, kInvalid, kDegenerate, kSlope, kForce, kBalance };
	struct Diagnostic { Failure reason = kInvalid; int wheel = -1; float value = 0, low = 0, high = 0; };
	inline const char* FailureName(Failure reason)
	{
		switch (reason) {
		case kOk: return "ok";
		case kDegenerate: return "unstable-support";
		case kSlope: return "slope";
		case kForce: return "force-range";
		case kBalance: return "force-moment-balance";
		default: return "invalid-input";
		}
	}

	inline float CornerMass(float mass, float front, float rear, float comX,
		float pitchTrim, bool frontAxle)
	{
		float value = mass * (frontAxle ? rear + comX : front - comX)
			/ (front + rear) * 0.5f;
		float shift = mass * 0.5f * pitchTrim * 0.02f;
		value += frontAxle ? shift : -shift;
		return value < mass * 0.1f ? mass * 0.1f : value;
	}

	//the legacy springs already include gravity preload. solve their zero-rate force
	//and both moments, not another mg/k sag applied on top of that preload.
	inline bool SolveCase(const Corner (&corners)[4], float mass, float comX, float comY,
		float frequency, float capG, unsigned mode, Pose& out, Diagnostic& diagnostic)
	{
		diagnostic = {};
		if (!std::isfinite(mass) || mass <= 0 || !std::isfinite(comX)
			|| !std::isfinite(comY) || !std::isfinite(frequency) || frequency <= 0
			|| !std::isfinite(capG) || capG < 1) return false;
		double omega = 6.2831853f * frequency;
		double a[3][4] = {};
		double origin = corners[0].ground;
		int states[4], linear = 0;
		float minimum[4], maximum[4];
		for (int w = 0; w < 4; w++) {
			const Corner& c = corners[w];
			if (!std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.ground)
				|| !std::isfinite(c.mass) || c.mass <= 0
				|| !std::isfinite(c.travel) || c.travel <= 0) return false;
			double v[3] = { 1, c.x, c.y };
			double k = c.mass * omega * omega / 70.0;
			float travel = c.travel > 3.5f ? c.travel : 3.5f;
			minimum[w] = float(c.mass * 9.81f - 2 * k * travel);
			if (minimum[w] < 0) minimum[w] = 0;
			maximum[w] = float(c.mass * 9.81f + k * travel);
			float cap = c.mass * 9.81f * capG;
			if (maximum[w] > cap) maximum[w] = cap;
			states[w] = mode % 3; mode /= 3;
			if (!states[w]) linear++;
			for (int r = 0; r < 3; r++) {
				if (!states[w]) {
					for (int col = 0; col < 3; col++) a[r][col] += k * v[r] * v[col];
					a[r][3] += v[r] * (c.mass * 9.81f + k * (c.ground - origin));
				}
				else a[r][3] += v[r] * (states[w] == 1 ? minimum[w] : maximum[w]);
			}
		}
		//fewer than three independent spring gradients cannot determine a stable stance
		if (linear < 3) { diagnostic.reason = kDegenerate; return false; }
		a[0][3] -= mass * 9.81f;
		a[1][3] -= mass * 9.81f * comX;
		a[2][3] -= mass * 9.81f * comY;
		for (int col = 0; col < 3; col++) {
			int pivot = col;
			for (int r = col + 1; r < 3; r++)
				if (std::fabs(a[r][col]) > std::fabs(a[pivot][col])) pivot = r;
			if (std::fabs(a[pivot][col]) < 1.e-8) { diagnostic.reason = kDegenerate; return false; }
			for (int j = col; j < 4; j++) {
				double swap = a[col][j]; a[col][j] = a[pivot][j]; a[pivot][j] = swap;
			}
			double divisor = a[col][col];
			for (int j = col; j < 4; j++) a[col][j] /= divisor;
			for (int r = 0; r < 3; r++) if (r != col) {
				double factor = a[r][col];
				for (int j = col; j < 4; j++) a[r][j] -= factor * a[col][j];
			}
		}
		Pose next;
		next.z = float(a[0][3] + origin);
		next.forwardZ = float(a[1][3]); next.leftZ = float(a[2][3]);
		if (!std::isfinite(next.z) || !std::isfinite(next.forwardZ)
			|| !std::isfinite(next.leftZ)
			|| next.forwardZ * next.forwardZ + next.leftZ * next.leftZ > 0.35f) {
			diagnostic.reason = kSlope; diagnostic.value = next.forwardZ * next.forwardZ + next.leftZ * next.leftZ;
			diagnostic.high = 0.35f; return false;
		}
		double force = 0, pitch = 0, roll = 0;
		for (int w = 0; w < 4; w++) {
			const Corner& c = corners[w];
			float compression = (c.ground - next.z - next.forwardZ * c.x - next.leftZ * c.y) / 70;
			float travel = c.travel / 70;
			if (travel < 0.05f) travel = 0.05f;
			float rawForce = c.mass * (9.81f + float(omega * omega) * compression);
			float tolerance = c.mass * 9.81f * 0.0001f;
			if ((!states[w] && (rawForce < minimum[w] - tolerance || rawForce > maximum[w] + tolerance))
				|| (states[w] == 1 && rawForce > minimum[w] + tolerance)
				|| (states[w] == 2 && rawForce < maximum[w] - tolerance)) {
				diagnostic = { kForce, w, rawForce, minimum[w], maximum[w] }; return false;
			}
			if (compression < -2 * travel) compression = -2 * travel;
			else if (compression > travel) compression = travel;
			HavokBody::SuspensionCornerForceInput input;
			input.cornerMass = c.mass; input.angularFrequency = float(omega);
			input.compressionM = compression; input.support = 1;
			auto result = HavokBody::SolveSuspensionCornerForce(input);
			if (!result.valid) return false;
			if (result.force > c.mass * 9.81f * capG) result.force = c.mass * 9.81f * capG;
			next.compression[w] = compression; next.force[w] = result.force;
			force += result.force;
			pitch += result.force * (c.x - comX); roll += result.force * (c.y - comY);
		}
		if (std::fabs(force - mass * 9.81f) > mass * 9.81f * 0.002f
			|| std::fabs(pitch) > mass * 9.81f * 0.1f
			|| std::fabs(roll) > mass * 9.81f * 0.1f) { diagnostic.reason = kBalance; return false; }
		diagnostic.reason = kOk;
		out = next;
		return true;
	}

	inline bool Solve(const Corner (&corners)[4], float mass, float comX, float comY,
		float frequency, float capG, Pose& out, Diagnostic* failure = nullptr)
	{
		Diagnostic diagnostic;
		if (SolveCase(corners, mass, comX, comY, frequency, capG, 0, out, diagnostic)) {
			if (failure) *failure = diagnostic;
			return true;
		}
		if (failure) *failure = diagnostic;
		if (diagnostic.reason == kInvalid || diagnostic.reason == kDegenerate) return false;
		//one unloaded or capped corner, with the other three determining height and attitude
		for (unsigned corner = 1; corner <= 27; corner *= 3)
			for (unsigned state = 1; state <= 2; state++)
				if (SolveCase(corners, mass, comX, comY, frequency, capG,
					corner * state, out, diagnostic)) {
					if (failure) *failure = diagnostic;
					return true;
				}
		return false;
	}

	inline bool Matrix(float heading, const Pose& pose, float (&m)[9])
	{
		float p = pose.forwardZ, r = pose.leftZ;
		if (!std::isfinite(heading) || !std::isfinite(p) || !std::isfinite(r)
			|| p * p + r * r > 0.35f) return false;
		float horizontal = std::sqrt(1 - p * p), along = -p * r / horizontal;
		float across = std::sqrt(1 - r * r - along * along);
		float s = std::sin(heading), c = std::cos(heading);
		m[0] = s * horizontal; m[3] = c * horizontal; m[6] = p;
		m[1] = s * along - c * across; m[4] = c * along + s * across; m[7] = r;
		m[2] = m[3] * m[7] - m[6] * m[4];
		m[5] = m[6] * m[1] - m[0] * m[7];
		m[8] = m[0] * m[4] - m[3] * m[1];
		return true;
	}
}
