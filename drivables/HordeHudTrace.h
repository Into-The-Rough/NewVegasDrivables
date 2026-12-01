#pragma once
#include <atomic>

namespace Drivables::HordeHudTrace
{
	enum Gate : unsigned { NoHook=1, NoGameplay=2, Loading=4, Menu=8, Console=16 };
	enum class Draw : unsigned { None, Entered, NoQueue, NoOverlay, NoDevice, NoRenderer, NoViewport, Failed, Submitted };
	struct Sample {
		unsigned queued=0, drawn=0, submitted=0, gates=0, width=0, height=0;
		Draw stage=Draw::None;
		unsigned meshes=0, emptyCounters=0, boundaryVertices=0, pickupVertices=0, counterVertices=0, counterAlpha=0;
	};
	inline std::atomic<unsigned> s_queued{0}, s_drawn{0}, s_submitted{0}, s_gates{0}, s_width{0}, s_height{0};
	inline std::atomic<Draw> s_stage{Draw::None};
	inline std::atomic<bool> s_active{false};
	inline std::atomic<unsigned> s_meshes{0}, s_emptyCounters{0}, s_boundaryVertices{0}, s_pickupVertices{0},
		s_counterVertices{0}, s_counterAlpha{0};

	inline void Geometry(unsigned boundary, unsigned pickups, unsigned counter, unsigned alpha)
	{
		s_boundaryVertices.store(boundary, std::memory_order_relaxed);
		s_pickupVertices.store(pickups, std::memory_order_relaxed);
		s_counterVertices.store(counter, std::memory_order_relaxed);
		s_counterAlpha.store(alpha, std::memory_order_relaxed);
		s_meshes.fetch_add(1, std::memory_order_relaxed);
		if (!counter) s_emptyCounters.fetch_add(1, std::memory_order_relaxed);
	}

	inline void Queue(bool active, unsigned gates)
	{
		s_active.store(active, std::memory_order_relaxed);
		if (!active) return;
		s_gates.store(gates, std::memory_order_relaxed);
		s_queued.fetch_add(1, std::memory_order_relaxed);
	}

	inline void Render(Draw stage, unsigned width=0, unsigned height=0)
	{
		if (!s_active.load(std::memory_order_relaxed)) return;
		s_stage.store(stage, std::memory_order_relaxed);
		if (stage == Draw::Entered) s_drawn.fetch_add(1, std::memory_order_relaxed);
		if (stage == Draw::Submitted) {
			s_submitted.fetch_add(1, std::memory_order_relaxed);
			s_width.store(width, std::memory_order_relaxed);
			s_height.store(height, std::memory_order_relaxed);
		}
	}

	inline bool Poll(float dt, bool active, Sample& sample)
	{
		//only the main loop polls; rendering publishes scalar counters without engine pointers.
		static bool previous=false;
		static float elapsed=0;
		static unsigned queued=0, drawn=0, submitted=0;
		elapsed += dt;
		bool report = active != previous || (active && elapsed >= 5);
		previous = active;
		if (!report) return false;
		elapsed = 0;
		unsigned q=s_queued.load(std::memory_order_relaxed), d=s_drawn.load(std::memory_order_relaxed),
			s=s_submitted.load(std::memory_order_relaxed);
		sample = {q-queued, d-drawn, s-submitted, s_gates.load(std::memory_order_relaxed),
			s_width.load(std::memory_order_relaxed), s_height.load(std::memory_order_relaxed), s_stage.load(std::memory_order_relaxed)};
		sample.meshes=s_meshes.exchange(0, std::memory_order_relaxed);
		sample.emptyCounters=s_emptyCounters.exchange(0, std::memory_order_relaxed);
		sample.boundaryVertices=s_boundaryVertices.load(std::memory_order_relaxed);
		sample.pickupVertices=s_pickupVertices.load(std::memory_order_relaxed);
		sample.counterVertices=s_counterVertices.load(std::memory_order_relaxed);
		sample.counterAlpha=s_counterAlpha.load(std::memory_order_relaxed);
		queued=q; drawn=d; submitted=s;
		return true;
	}
}
