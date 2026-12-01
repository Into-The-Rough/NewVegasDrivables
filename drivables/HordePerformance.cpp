#include "HordePerformance.h"
#include "Log.h"
#include <windows.h>
#include <atomic>

namespace Drivables::HordePerformance {
	constexpr uint32_t kBins = 501;
	constexpr double kBinMs = 0.1;
	static int64_t s_previous = 0;
	static double s_ticksPerMs = 0;
	static uint32_t s_generation = 0, s_frames = 0, s_intervals = 0;
	static uint32_t s_histogram[kBins] = {}, s_over[4] = {};
	static double s_frameMs = 0, s_framePeak = 0, s_cpuMs = 0, s_cpuPeak = 0;

	struct Timing {
		uint32_t calls = 0;
		double total = 0, peak = 0;
	};

	constexpr uint32_t kSections = static_cast<uint32_t>(Section::Count);
	static Timing s_timings[kSections];
	static uint32_t s_depth[kSections] = {}, s_window = 0;
	static std::atomic<uint32_t> s_thread{0};
	static double s_intervalMs[kSections] = {}, s_peakStages[kSections] = {};
	static SRWLOCK s_physicsLock = SRWLOCK_INIT;
	static Timing s_physics;
	static uint32_t s_physicsGeneration = 0;
	static thread_local uint32_t s_physicsDepth = 0;
	constexpr uint32_t kUpdatePhases = static_cast<uint32_t>(UpdatePhase::Count);
	static_assert(kUpdatePhases <= 32);
	static Timing s_updates[kUpdatePhases];
	static uint32_t s_updateDepth = 0, s_updateSequence = 0, s_updatePeakSequence = 0;
	static double s_updatePeak = 0, s_updatePeakParts[kUpdatePhases] = {};
	static int64_t s_reportingTicks = 0;

	UpdateTrace::UpdateTrace()
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		auto thread = s_thread.load(std::memory_order_acquire);
		if (!thread || thread != GetCurrentThreadId()) return;
		m_entered = true;
		if (s_updateDepth++) return;
		m_generation = s_generation;
		m_reporting = s_reportingTicks;
		LARGE_INTEGER now;
		if (QueryPerformanceCounter(&now)) m_start = m_last = now.QuadPart;
	}

	void UpdateTrace::Accumulate(int64_t now)
	{
		int64_t elapsed = now - m_last, reporting = s_reportingTicks - m_reporting;
		if (elapsed < 0 || reporting < 0 || reporting > elapsed) {
			m_start = 0;
			return;
		}
		m_ticks[static_cast<uint32_t>(m_phase)] += elapsed - reporting;
		m_ticks[static_cast<uint32_t>(UpdatePhase::Telemetry)] += reporting;
		if (reporting) m_reached |= 1u << static_cast<uint32_t>(UpdatePhase::Telemetry);
		m_last = now;
		m_reporting = s_reportingTicks;
	}

	void UpdateTrace::Next(UpdatePhase phase)
	{
		if (!m_start || m_generation != s_generation) return;
		if (static_cast<uint32_t>(phase) >= kUpdatePhases) return;
		LARGE_INTEGER now;
		if (!QueryPerformanceCounter(&now)) {
			m_start = 0;
			return;
		}
		Accumulate(now.QuadPart);
		m_phase = phase;
		m_reached |= 1u << static_cast<uint32_t>(phase);
	}

	UpdateTrace::~UpdateTrace()
	{
		if (!m_entered) return;
		--s_updateDepth;
		if (!m_start || m_generation != s_generation) return;
		LARGE_INTEGER now;
		if (!QueryPerformanceCounter(&now)) return;
		Accumulate(now.QuadPart);
		if (!m_start) return;
		double total = (now.QuadPart - m_start) / s_ticksPerMs;
		bool peak = !s_updatePeakSequence || total > s_updatePeak;
		++s_updateSequence;
		if (peak) {
			s_updatePeak = total;
			s_updatePeakSequence = s_updateSequence;
		}
		for (uint32_t i = 0; i < kUpdatePhases; ++i) {
			double ms = m_ticks[i] / s_ticksPerMs;
			if (m_reached & (1u << i)) {
				auto& timing = s_updates[i];
				++timing.calls;
				timing.total += ms;
				if (ms > timing.peak) timing.peak = ms;
			}
			if (peak) s_updatePeakParts[i] = ms;
		}
	}

	static Timing ClosePhysicsWindow()
	{
		AcquireSRWLockExclusive(&s_physicsLock);
		Timing timing = s_physics;
		s_physics = {};
		++s_physicsGeneration;
		ReleaseSRWLockExclusive(&s_physicsLock);
		return timing;
	}

	Scope::Scope(Section section) : m_section(section)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		auto thread = s_thread.load(std::memory_order_acquire);
		if (!thread) return;
		if (section == Section::Physics) {
			AcquireSRWLockShared(&s_physicsLock);
			bool active = s_thread.load(std::memory_order_acquire) != 0;
			m_generation = s_physicsGeneration;
			ReleaseSRWLockShared(&s_physicsLock);
			if (!active) return;
			m_entered = true;
			if (s_physicsDepth++) return;
			LARGE_INTEGER now;
			if (QueryPerformanceCounter(&now)) m_start = now.QuadPart;
			return;
		}
		if (thread != GetCurrentThreadId()) return;
		m_entered = true;
		if (s_depth[static_cast<uint32_t>(section)]++) return;
		m_generation = s_generation;
		m_window = s_window;
		LARGE_INTEGER now;
		if (QueryPerformanceCounter(&now)) m_start = now.QuadPart;
	}

	Scope::~Scope()
	{
		if (!m_entered) return;
		if (m_section == Section::Physics) {
			--s_physicsDepth;
			if (!m_start) return;
			LARGE_INTEGER now;
			if (!QueryPerformanceCounter(&now) || now.QuadPart < m_start) return;
			AcquireSRWLockExclusive(&s_physicsLock);
			if (m_generation == s_physicsGeneration && s_thread.load(std::memory_order_acquire)) {
				double ms = (now.QuadPart - m_start) / s_ticksPerMs;
				++s_physics.calls;
				s_physics.total += ms;
				if (ms > s_physics.peak) s_physics.peak = ms;
			}
			ReleaseSRWLockExclusive(&s_physicsLock);
			return;
		}
		auto index = static_cast<uint32_t>(m_section);
		--s_depth[index];
		if (!m_start || m_generation != s_generation || m_window != s_window) return;
		LARGE_INTEGER now;
		if (!QueryPerformanceCounter(&now) || now.QuadPart < m_start) return;
		auto& timing = s_timings[index];
		double ms = (now.QuadPart - m_start) / s_ticksPerMs;
		++timing.calls;
		timing.total += ms;
		if (ms > timing.peak) timing.peak = ms;
		s_intervalMs[index] += ms;
	}

	static void ClearWindow()
	{
		++s_window;
		for (auto& timing : s_timings) timing = {};
		s_frames = s_intervals = 0;
		s_frameMs = s_framePeak = s_cpuMs = s_cpuPeak = 0;
		for (auto& count : s_histogram) count = 0;
		for (auto& count : s_over) count = 0;
		for (double& ms : s_peakStages) ms = 0;
		for (auto& timing : s_updates) timing = {};
		s_updatePeak = 0;
		s_updatePeakSequence = 0;
		for (double& ms : s_updatePeakParts) ms = 0;
	}

	void Pause()
	{
		if (s_thread.exchange(0, std::memory_order_release)) {
			++s_generation;
			AcquireSRWLockExclusive(&s_physicsLock);
			++s_physicsGeneration;
			ReleaseSRWLockExclusive(&s_physicsLock);
		}
		s_previous = 0;
		for (double& ms : s_intervalMs) ms = 0;
	}

	static bool s_watch = false;

	void Watch(bool wanted)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (wanted == s_watch) return;
		s_watch = wanted;
		Reset();
		Log("frame trace: %s", wanted ? "a race is on, the horde performance lines report it every 5 s" : "off");
	}

	void Reset()
	{
		++s_generation;
		s_updateSequence = 0;
		Pause();
		ClearWindow();
		ClosePhysicsWindow();
	}

	static double Percentile(uint32_t percent)
	{
		uint32_t wanted = (s_intervals * percent + 99) / 100;
		uint32_t count = 0;
		for (uint32_t bin = 0; bin < kBins; ++bin) {
			count += s_histogram[bin];
			if (count >= wanted) return bin == kBins - 1 ? s_framePeak : (bin + 1) * kBinMs;
		}
		return s_framePeak;
	}

	Frame::Frame(bool active)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!active && !s_watch) {
			Pause();
			return;
		}
		if (!s_ticksPerMs) {
			LARGE_INTEGER frequency;
			if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) return;
			s_ticksPerMs = frequency.QuadPart / 1000.0;
		}
		LARGE_INTEGER now;
		if (!QueryPerformanceCounter(&now)) return;
		m_start = now.QuadPart;
		m_generation = s_generation;
		s_thread.store(GetCurrentThreadId(), std::memory_order_release);
		if (s_previous && m_start >= s_previous) {
			double ms = (m_start - s_previous) / s_ticksPerMs;
			s_frameMs += ms;
			if (ms > s_framePeak) {
				s_framePeak = ms;
				for (uint32_t i = 0; i < kSections; ++i) s_peakStages[i] = s_intervalMs[i];
			}
			uint32_t bin = ms >= (kBins - 1) * kBinMs ? kBins - 1 : uint32_t(ms / kBinMs);
			++s_histogram[bin];
			++s_intervals;
			constexpr double limits[] = {1000.0 / 75, 1000.0 / 60, 20, 1000.0 / 30};
			for (uint32_t i = 0; i < 4; ++i)
				if (ms > limits[i]) ++s_over[i];
		}
		s_previous = m_start;
		for (double& ms : s_intervalMs) ms = 0;
	}

	Frame::~Frame()
	{
		if (!m_start || m_generation != s_generation) return;
		LARGE_INTEGER now;
		if (!QueryPerformanceCounter(&now) || now.QuadPart < m_start) return;
		double ms = (now.QuadPart - m_start) / s_ticksPerMs;
		s_cpuMs += ms;
		if (ms > s_cpuPeak) s_cpuPeak = ms;
		++s_frames;
		if (s_frameMs < 5000 || !s_intervals) return;
		int64_t reportStart = now.QuadPart;
		Log("horde performance: frames %u interval avg %.2f p95-upper %.2f p99-upper %.2f max %.2f ms over 13.33/16.67/20/33.33 %u/%u/%u/%u director avg %.3f max %.3f ms",
			s_intervals, s_frameMs / s_intervals, Percentile(95), Percentile(99), s_framePeak,
			s_over[0], s_over[1], s_over[2], s_over[3], s_cpuMs / s_frames, s_cpuPeak);
		Timing physics = ClosePhysicsWindow();
		constexpr const char* names[] = {"plugin", "deformation", "vehicle", "physics", "render",
			"scene-effects", "actor-post", "worker-wait", "frame-tasks", "cells", "actor-cleanup"};
		static_assert(sizeof(names) / sizeof(*names) == kSections);
		for (uint32_t i = 0; i < kSections; ++i) {
			const auto& timing = i == static_cast<uint32_t>(Section::Physics) ? physics : s_timings[i];
			if (timing.calls) Log("horde stage: %s calls %u wall avg %.3f max %.3f ms",
				names[i], timing.calls, timing.total / timing.calls, timing.peak);
		}
		Log("horde peak frame: interval %.3f plugin %.3f render %.3f scene-effects %.3f actor-post %.3f worker-wait %.3f frame-tasks %.3f cells %.3f actor-cleanup %.3f ms (main-thread scopes, not additive with worker physics)",
			s_framePeak, s_peakStages[static_cast<uint32_t>(Section::Plugin)], s_peakStages[static_cast<uint32_t>(Section::Render)],
			s_peakStages[static_cast<uint32_t>(Section::Scene)], s_peakStages[static_cast<uint32_t>(Section::ActorPost)],
			s_peakStages[static_cast<uint32_t>(Section::WorkerWait)], s_peakStages[static_cast<uint32_t>(Section::Tasks)],
			s_peakStages[static_cast<uint32_t>(Section::Cells)], s_peakStages[static_cast<uint32_t>(Section::ActorCleanup)]);
		if (s_updatePeakSequence) {
			constexpr const char* phases[] = {"world", "controls", "interaction", "impacts", "support-diagnostics",
				"retirement", "race", "horde", "crowd", "population", "transitions", "damage", "attachments", "hull",
				"combat", "destruction", "ai-driving", "player-driving", "finish", "telemetry"};
			static_assert(sizeof(phases) / sizeof(*phases) == kUpdatePhases);
			Log("horde update peak: sample %u total %.3f ms (exclusive phases, includes telemetry)", s_updatePeakSequence, s_updatePeak);
			for (uint32_t i = 0; i < kUpdatePhases; ++i) {
				const auto& timing = s_updates[i];
				if (timing.calls) Log("horde update phase: %s calls %u avg %.3f max %.3f peak-update %.3f ms",
					phases[i], timing.calls, timing.total / timing.calls, timing.peak, s_updatePeakParts[i]);
			}
		}
		ClearWindow();
		if (QueryPerformanceCounter(&now) && now.QuadPart >= reportStart) s_reportingTicks += now.QuadPart - reportStart;
	}
}
