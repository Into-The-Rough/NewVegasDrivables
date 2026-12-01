#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace JumpJudge
{
	constexpr float kUnitsPerMetre = 70.0f;
	constexpr float kMinAirtime = 0.5f;
	constexpr float kSettleSeconds = 1.0f;
	constexpr float kMaxFlight = 30.0f;
	constexpr float kWarpUnits = 3000.0f;
	constexpr float kPi = 3.14159265f;
	//a rotation completes 60 degrees early, so a landed 300 counts as a full flip
	constexpr float kTurnAllowance = kPi / 3.0f;
	//closing speed in m/s at which a first hit ends the flight even before the wheels take the load
	constexpr float kSafeImpact = 10.0f;
	constexpr float kCrashUp = 0.5f;
	//body up against the landing surface normal, cosines of 10, 25 and 45 degrees
	constexpr float kPerfectUp = 0.985f;
	constexpr float kCleanUp = 0.906f;
	constexpr float kRoughUp = 0.707f;
	//seconds all wheels may leave the ground again during the settle before it counts as a bounce
	constexpr float kBounceSeconds = 0.15f;
	//a flight without rotation is only big air once it clears this span in metres
	constexpr float kBigAirDistance = 5.0f;
	constexpr float kBigAirHeight = 1.5f;
	constexpr float kBigAirDrop = 3.0f;

	enum Grade : uint8_t { kPerfect, kClean, kRough, kBarely, kWipeout };

	//rotation is the body-to-world matrix, columns forward, left, up, row major
	struct Frame
	{
		bool riding = false;
		bool takeoff = false;
		bool touchdown = false;
		//first contact before the landing commits, with its impact
		bool contact = false;
		float x = 0, y = 0, z = 0;
		const float* rotation = nullptr;
		float planarSpeed = 0;
		float impactSpeed = 0;
		//unit landing surface normal, null for level ground
		const float* groundNormal = nullptr;
		//every wheel off the ground
		bool airborne = false;
		//the hull touched something
		bool scraped = false;
		bool crashed = false;
		bool slowmo = false;
		float dt = 0;
	};

	struct Result
	{
		float airtime = 0;
		float distance = 0;
		float drop = 0;
		float height = 0;
		float takeoffSpeed = 0;
		float impactSpeed = 0;
		float pitch = 0, roll = 0, yaw = 0;
		float landingUp = 1;
		bool bounced = false;
		bool scraped = false;
		bool slowmo = false;
		Grade grade = kClean;
	};

	enum Phase : uint8_t { kGround, kFlight, kSettle };

	struct State
	{
		Phase phase = kGround;
		float clock = 0;
		float takeoffX = 0, takeoffY = 0, takeoffZ = 0, topZ = 0;
		float lastX = 0, lastY = 0, lastZ = 0;
		float bounceTime = 0;
		float last[9] = {};
		bool haveLast = false;
		Result result;
	};

	inline bool Finite(float value) { return std::isfinite(value); }

	//body-frame rotation vector of prev^T * now, x about forward, y about left, z about up
	inline bool RelativeRotation(const float* prev, const float* now, float out[3])
	{
		float r[9];
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++) {
				float sum = 0;
				for (int k = 0; k < 3; k++) sum += prev[k * 3 + i] * now[k * 3 + j];
				r[i * 3 + j] = sum;
			}
		float v[3] = { r[7] - r[5], r[2] - r[6], r[3] - r[1] };
		float s = 0.5f * std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
		float c = 0.5f * (r[0] + r[4] + r[8] - 1.0f);
		if (!Finite(s) || !Finite(c)) return false;
		float angle = std::atan2(s, c);
		float scale = s > 1e-6f ? angle / (2.0f * s) : 0.5f;
		for (int i = 0; i < 3; i++) out[i] = v[i] * scale;
		return Finite(out[0]) && Finite(out[1]) && Finite(out[2]);
	}

	inline unsigned Turns(float radians)
	{
		float a = std::fabs(radians);
		return Finite(a) ? (unsigned)((a + kTurnAllowance) / (2.0f * kPi)) : 0;
	}

	inline unsigned HalfTurns(float radians)
	{
		float a = std::fabs(radians);
		return Finite(a) ? (unsigned)((a + kTurnAllowance * 0.5f) / kPi) : 0;
	}

	inline bool Rotated(const Result& r)
	{
		return Turns(r.pitch) || Turns(r.roll) || HalfTurns(r.yaw);
	}

	//rotation tricks qualify on rotation, a plain flight on its span
	inline bool Qualifies(const Result& r)
	{
		return r.airtime >= kMinAirtime && (Rotated(r)
			|| (Finite(r.distance) && r.distance >= kBigAirDistance)
			|| (Finite(r.height) && r.height >= kBigAirHeight)
			|| (Finite(r.drop) && r.drop >= kBigAirDrop));
	}

	//how square the car met the ground it landed on, a bounce or a hull scrape costs a grade each
	inline Grade GradeLanding(float landingUp, bool bounced, bool scraped, bool crashed)
	{
		if (crashed) return kWipeout;
		int grade = !Finite(landingUp) || landingUp < kRoughUp ? kBarely
			: landingUp < kCleanUp ? kRough : landingUp < kPerfectUp ? kClean : kPerfect;
		grade += (bounced ? 1 : 0) + (scraped ? 1 : 0);
		return grade > kBarely ? kBarely : (Grade)grade;
	}

	//body up along the landing surface normal, rotation row major with columns forward, left, up
	inline float LandingUp(const float* rotation, const float* normal)
	{
		if (!normal) return rotation[8];
		float up = rotation[2] * normal[0] + rotation[5] * normal[1] + rotation[8] * normal[2];
		return Finite(up) ? up : rotation[8];
	}

	inline void Reset(State& state)
	{
		float clock = state.clock;
		state = State();
		state.clock = clock;
	}

	//true once a finished jump is ready in out
	inline bool Advance(State& state, const Frame& f, Result& out)
	{
		if (!Finite(f.dt) || f.dt <= 0) return false;
		state.clock += f.dt;
		if (!f.riding || !f.rotation || !Finite(f.x) || !Finite(f.y) || !Finite(f.z)) {
			//thrown off while the landing settles is the landing's verdict
			bool thrown = state.phase == kSettle && !f.riding;
			if (thrown) {
				state.result.grade = kWipeout;
				out = state.result;
			}
			Reset(state);
			return thrown;
		}
		bool warped = false;
		if (state.haveLast) {
			float dx = f.x - state.lastX, dy = f.y - state.lastY, dz = f.z - state.lastZ;
			warped = !(dx * dx + dy * dy + dz * dz < kWarpUnits * kWarpUnits);
		}
		if (warped) Reset(state);
		Result& r = state.result;
		if (state.phase == kFlight) {
			r.airtime += f.dt;
			if (f.z > state.topZ) state.topZ = f.z;
			if (f.slowmo) r.slowmo = true;
			float step[3];
			if (state.haveLast && RelativeRotation(state.last, f.rotation, step)) {
				r.roll += step[0];
				r.pitch += step[1];
				r.yaw += step[2];
			}
			if (r.airtime > kMaxFlight) Reset(state);
			//a hard first hit ends the flight even when the wheels never take the load
			else if (f.touchdown || (f.contact && Finite(f.impactSpeed) && std::fabs(f.impactSpeed) >= kSafeImpact)) {
				float dx = (f.x - state.takeoffX) / kUnitsPerMetre, dy = (f.y - state.takeoffY) / kUnitsPerMetre;
				r.distance = std::sqrt(dx * dx + dy * dy);
				r.drop = (state.takeoffZ - f.z) / kUnitsPerMetre;
				r.height = (state.topZ - state.takeoffZ) / kUnitsPerMetre;
				r.impactSpeed = Finite(f.impactSpeed) ? std::fabs(f.impactSpeed) : 0;
				r.landingUp = LandingUp(f.rotation, f.groundNormal);
				r.scraped = f.scraped;
				state.bounceTime = 0;
				state.phase = Qualifies(r) ? kSettle : kGround;
				state.clock = 0;
			}
		}
		else if (state.phase == kSettle) {
			if (f.crashed || f.rotation[8] < kCrashUp) {
				r.grade = kWipeout;
				out = r;
				Reset(state);
				return true;
			}
			r.scraped |= f.scraped;
			state.bounceTime = f.airborne ? state.bounceTime + f.dt : 0;
			if (state.bounceTime >= kBounceSeconds) r.bounced = true;
			if (state.clock >= kSettleSeconds) {
				r.grade = GradeLanding(r.landingUp, r.bounced, r.scraped, false);
				out = r;
				Reset(state);
				return true;
			}
		}
		if (f.takeoff && state.phase == kGround && !f.crashed) {
			state.phase = kFlight;
			state.result = Result();
			state.result.takeoffSpeed = Finite(f.planarSpeed) ? f.planarSpeed : 0;
			state.result.slowmo = f.slowmo;
			state.takeoffX = f.x; state.takeoffY = f.y; state.takeoffZ = state.topZ = f.z;
		}
		std::memcpy(state.last, f.rotation, sizeof(state.last));
		state.haveLast = true;
		state.lastX = f.x; state.lastY = f.y; state.lastZ = f.z;
		return false;
	}

	inline const char* GradeName(Grade grade)
	{
		switch (grade) {
		case kPerfect: return "Perfect!";
		case kClean: return "Clean landing";
		case kRough: return "Rough landing";
		case kBarely: return "Barely made it";
		default: return "Wipeout";
		}
	}

	inline const char* Multiple(unsigned count)
	{
		switch (count) {
		case 1: return "";
		case 2: return "Double ";
		case 3: return "Triple ";
		default: return "Multi ";
		}
	}

	//pitch about the left axis is positive nose down
	inline void TrickName(const Result& r, char* out, size_t size)
	{
		out[0] = 0;
		size_t used = 0;
		auto add = [&](const char* text) {
			if (used && used + 3 < size) { std::strcat(out, " + "); used += 3; }
			if (used + std::strlen(text) < size) { std::strcat(out, text); used += std::strlen(text); }
		};
		char part[48];
		if (unsigned flips = Turns(r.pitch)) {
			std::snprintf(part, sizeof(part), "%s%s", Multiple(flips), r.pitch > 0 ? "frontflip" : "backflip");
			if (part[0] >= 'a' && part[0] <= 'z') part[0] -= 32;
			add(part);
		}
		if (unsigned rolls = Turns(r.roll)) {
			std::snprintf(part, sizeof(part), "%s%s", Multiple(rolls), "barrel roll");
			if (part[0] >= 'a' && part[0] <= 'z') part[0] -= 32;
			add(part);
		}
		if (unsigned halves = HalfTurns(r.yaw)) {
			std::snprintf(part, sizeof(part), "%u", halves * 180);
			add(part);
		}
		if (!used) add("Big air");
	}

	inline void Describe(const Result& r, bool imperial, char* eyebrow, size_t eyebrowSize,
		char* title, size_t titleSize, char* body, size_t bodySize)
	{
		std::snprintf(eyebrow, eyebrowSize, "%s", GradeName(r.grade));
		char trick[64];
		TrickName(r, trick, sizeof(trick));
		float distance = imperial ? r.distance * 3.28084f : r.distance;
		std::snprintf(title, titleSize, "%s, %.0f %s", trick, distance, imperial ? "ft" : "m");
		float drop = imperial ? r.drop * 3.28084f : r.drop;
		float speed = imperial ? r.takeoffSpeed * 2.23694f : r.takeoffSpeed * 3.6f;
		if (std::fabs(drop) >= (imperial ? 3.0f : 1.0f))
			std::snprintf(body, bodySize, "%.1f s air, %.0f %s %s, %.0f %s takeoff", r.airtime,
				std::fabs(drop), imperial ? "ft" : "m", drop > 0 ? "drop" : "climb", speed, imperial ? "mph" : "km/h");
		else
			std::snprintf(body, bodySize, "%.1f s air, %.0f %s takeoff", r.airtime, speed, imperial ? "mph" : "km/h");
	}
}
