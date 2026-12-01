#pragma once
#include "NavigationQueryMetrics.h"
#include "drivables/Log.h"
#include <chrono>

namespace Drivables::NavigationQueryMetrics {

	inline void Report(const Window& window, uint32_t vehicle, const char* profile, uint32_t bound)
	{
		if constexpr (!BuildMode::Developer) return;
		const auto& q = window.queries;
		const auto& ne = q.sweeps[0][Envelope];
		const auto& nx = q.sweeps[0][Exact];
		const auto& fe = q.sweeps[1][Envelope];
		const auto& fx = q.sweeps[1][Exact];
		auto utc = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		auto clock = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		::Log("patrol queries v1: ref=%08X profile=%s bound=%u utc_ms=%lld clock_ns=%lld first_ns=%lld last_ns=%lld "
			  "seconds=%.3f updates=%u controls_us=%.1f probes=%u probe_us=%.1f worst_us=%.1f worst_ns=%lld "
			  "worst_sweep_us=%.1f worst_probe_us=%.1f "
			  "near_envelope(count,total_us,max_us,blocker,lane)=%u,%.1f,%.1f,%08X,%u "
			  "near_exact=%u,%.1f,%.1f,%08X,%u far_envelope=%u,%.1f,%.1f,%08X,%u far_exact=%u,%.1f,%.1f,%08X,%u "
			  "refine(cleared,confirmed,invalid)=%u,%u,%u cache(kept,terrain,ground,expired,side,backtrack,drift,growth)=%u,%u,%u,%u,%u,%u,%u,%u "
			  "ground_retries=%u terrain_retries=%u skipped_sides=%u",
			vehicle, profile, bound, static_cast<long long>(utc), static_cast<long long>(clock),
			static_cast<long long>(window.firstNs), static_cast<long long>(window.lastNs), window.seconds, window.updates,
			window.controlsMicros, window.probes, window.probeMicros, window.maximum, static_cast<long long>(window.worstNs),
			window.worstSweepMicros, window.worstProbeMicros,
			ne.calls, ne.micros, ne.maximum, ne.blocker, ne.lane, nx.calls, nx.micros, nx.maximum, nx.blocker, nx.lane,
			fe.calls, fe.micros, fe.maximum, fe.blocker, fe.lane, fx.calls, fx.micros, fx.maximum, fx.blocker, fx.lane,
			q.refinement[Cleared], q.refinement[Confirmed], q.refinement[Invalid],
			q.cache[Kept], q.cache[Terrain], q.cache[Ground], q.cache[Expired], q.cache[Side], q.cache[Backtrack], q.cache[Drift], q.cache[Growth],
			q.groundRetries, q.terrainRetries, q.skippedSides);
	}
}
