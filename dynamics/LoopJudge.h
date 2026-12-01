#pragma once

#include "JumpJudge.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace LoopJudge
{
	constexpr float kUnitsPerMetre = 70.0f;
	constexpr float kPi = 3.14159265f;
	//body up of a car standing on level ground, and of one riding upside down on its wheels
	constexpr float kLevelUp = 0.9f;
	//the entry speed is read where the run-in is flat, before the loop's foot tips the car
	constexpr float kFlatUp = 0.99f;
	constexpr float kInvertedUp = -0.5f;
	//a loop turns the car nose over tail, more than half of it happens between the level ends
	constexpr float kMinPitch = kPi;
	//longest stretch with every wheel off the surface that still rides the loop rather than jumping it
	constexpr float kMaxGap = 0.5f;
	constexpr float kHangGap = 0.15f;
	constexpr float kWarpUnits = 3000.0f;

	enum Grade : uint8_t { kClean, kHungOn, kScraped };

	//rotation is the body-to-world matrix, columns forward, left, up, row major
	struct Frame
	{
		bool riding = false;
		float x = 0, y = 0, z = 0;
		const float* rotation = nullptr;
		float planarSpeed = 0;
		//any wheel carrying load
		bool supported = false;
		bool scraped = false;
		bool crashed = false;
		float dt = 0;
	};

	struct Result
	{
		float entrySpeed = 0;
		float topSpeed = 0;
		float height = 0;
		float pitch = 0;
		float longestGap = 0;
		bool scraped = false;
		Grade grade = kClean;
	};

	struct State
	{
		bool running = false;
		bool inverted = false;
		float pitch = 0;
		float gap = 0;
		float entryZ = 0, topZ = 0, topUp = 1;
		float flatSpeed = 0;
		float last[9] = {};
		bool haveLast = false;
		float lastX = 0, lastY = 0, lastZ = 0;
		Result result;
	};

	inline bool Finite(float value) { return std::isfinite(value); }

	inline void Reset(State& state)
	{
		state = State();
	}

	//true once a ridden loop is ready in out
	inline bool Advance(State& state, const Frame& f, Result& out)
	{
		if (!Finite(f.dt) || f.dt <= 0) return false;
		if (!f.riding || f.crashed || !f.rotation || !Finite(f.x) || !Finite(f.y) || !Finite(f.z)
			|| !Finite(f.rotation[8])) {
			Reset(state);
			return false;
		}
		if (state.haveLast) {
			float dx = f.x - state.lastX, dy = f.y - state.lastY, dz = f.z - state.lastZ;
			if (!(dx * dx + dy * dy + dz * dz < kWarpUnits * kWarpUnits)) Reset(state);
		}
		float up = f.rotation[8];
		float speed = Finite(f.planarSpeed) ? f.planarSpeed : 0;
		bool finished = false;
		if (f.supported && up > kLevelUp) {
			if (up > kFlatUp) state.flatSpeed = speed;
			Result& r = state.result;
			finished = state.running && state.inverted && std::fabs(state.pitch) >= kMinPitch;
			if (finished) {
				r.pitch = state.pitch;
				r.height = (state.topZ - state.entryZ) / kUnitsPerMetre;
				r.grade = r.scraped ? kScraped : r.longestGap >= kHangGap ? kHungOn : kClean;
				out = r;
			}
			state.running = true;
			state.inverted = false;
			state.pitch = 0;
			state.gap = 0;
			state.entryZ = state.topZ = f.z;
			state.topUp = up;
			state.result = Result();
			state.result.entrySpeed = state.flatSpeed;
		}
		else if (state.running) {
			Result& r = state.result;
			float step[3];
			if (state.haveLast && JumpJudge::RelativeRotation(state.last, f.rotation, step)) state.pitch += step[1];
			state.gap = f.supported ? 0 : state.gap + f.dt;
			if (state.gap > r.longestGap) r.longestGap = state.gap;
			r.scraped |= f.scraped;
			if (f.supported && up < kInvertedUp) state.inverted = true;
			if (f.z > state.topZ) state.topZ = f.z;
			if (up < state.topUp) {
				state.topUp = up;
				r.topSpeed = speed;
			}
			if (state.gap > kMaxGap) state.running = false;
		}
		std::memcpy(state.last, f.rotation, sizeof(state.last));
		state.haveLast = true;
		state.lastX = f.x; state.lastY = f.y; state.lastZ = f.z;
		return finished;
	}

	inline const char* GradeName(Grade grade)
	{
		switch (grade) {
		case kClean: return "Clean";
		case kHungOn: return "Hung on";
		default: return "Scraped through";
		}
	}

	inline void Describe(const Result& r, bool imperial, char* eyebrow, size_t eyebrowSize,
		char* title, size_t titleSize, char* body, size_t bodySize)
	{
		std::snprintf(eyebrow, eyebrowSize, "%s", GradeName(r.grade));
		float height = imperial ? r.height * 3.28084f : r.height;
		std::snprintf(title, titleSize, "Loop the loop, %.0f %s", height, imperial ? "ft" : "m");
		float scale = imperial ? 2.23694f : 3.6f;
		std::snprintf(body, bodySize, "%.0f %s in, %.0f over the top", r.entrySpeed * scale,
			imperial ? "mph" : "km/h", r.topSpeed * scale);
	}
}
