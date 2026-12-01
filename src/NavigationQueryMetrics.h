#pragma once
#include "BuildMode.h"
#include <cstdint>

namespace Drivables::NavigationQueryMetrics {
	enum Shape : uint32_t {
		Envelope,
		Exact,
		ShapeCount
	};

	struct Cost {
		uint32_t calls = 0, blocker = 0, lane = 0;
		float micros = 0, maximum = 0;

		void Record(float elapsed, uint32_t hit, uint32_t side)
		{
			++calls;
			micros += elapsed;
			if (calls == 1 || elapsed > maximum) {
				maximum = elapsed;
				blocker = hit;
				lane = side;
			}
		}

		void Add(const Cost& other)
		{
			if (other.calls && (!calls || other.maximum > maximum)) {
				maximum = other.maximum;
				blocker = other.blocker;
				lane = other.lane;
			}
			calls += other.calls;
			micros += other.micros;
		}
	};

	enum Cache : uint32_t {
		Kept,
		Terrain,
		Ground,
		Expired,
		Side,
		Backtrack,
		Drift,
		Growth,
		CacheCount
	};

	enum Refinement : uint32_t {
		Cleared,
		Confirmed,
		Invalid,
		RefinementCount
	};

	struct Sample {
		Cost sweeps[2][ShapeCount]; //near/far
		uint32_t cache[CacheCount] = {}, refinement[RefinementCount] = {};
		uint32_t groundRetries = 0, terrainRetries = 0, skippedSides = 0;

		void Add(const Sample& other)
		{
			for (uint32_t part = 0; part < 2; ++part)
				for (uint32_t shape = 0; shape < ShapeCount; ++shape) sweeps[part][shape].Add(other.sweeps[part][shape]);
			for (uint32_t i = 0; i < CacheCount; ++i) cache[i] += other.cache[i];
			for (uint32_t i = 0; i < RefinementCount; ++i) refinement[i] += other.refinement[i];
			groundRetries += other.groundRetries;
			terrainRetries += other.terrainRetries;
			skippedSides += other.skippedSides;
		}
	};

	struct Window {
		Sample queries;
		uint32_t updates = 0, probes = 0;
		float seconds = 0, controlsMicros = 0, probeMicros = 0, maximum = 0;
		int64_t firstNs = 0, lastNs = 0, worstNs = 0;
		float worstSweepMicros = 0, worstProbeMicros = 0;

		void Add(const Sample& sample, float dt, float controls, float probeTime, uint32_t probeCount, int64_t beganNs)
		{
			if constexpr (!BuildMode::Developer) return;
			if (!updates) firstNs = beganNs;
			if (!updates || controls > maximum) {
				maximum = controls;
				worstNs = beganNs;
				worstProbeMicros = probeTime;
				worstSweepMicros = 0;
				for (const auto& part : sample.sweeps)
					for (const auto& shape : part) worstSweepMicros += shape.micros;
			}
			lastNs = beganNs;
			++updates;
			seconds += dt;
			controlsMicros += controls;
			probeMicros += probeTime;
			probes += probeCount;
			queries.Add(sample);
		}

		bool Ready() const { return BuildMode::Developer && seconds >= 1; }
	};

}
