#pragma once
#include <cstdint>

namespace Drivables::HordePerformance {
	enum class Section : uint32_t {
		Plugin,
		Deformation,
		Vehicle,
		Physics,
		Render,
		Scene,
		ActorPost,
		WorkerWait,
		Tasks,
		Cells,
		ActorCleanup,
		Count
	};
	void InitHooks();
	void Reset();
	void Pause();
	//frames are traced outside a horde run too while this is asked for, a race asks for it
	void Watch(bool wanted);

	enum class UpdatePhase : uint32_t {
		World,
		Controls,
		Interaction,
		Impacts,
		SupportDiagnostics,
		Retirement,
		Race,
		Horde,
		Crowd,
		Population,
		Transitions,
		Damage,
		Attachments,
		Hull,
		Combat,
		Destruction,
		AiDriving,
		PlayerDriving,
		Finish,
		Telemetry,
		Count
	};

	class UpdateTrace {
		static constexpr uint32_t kPhases = static_cast<uint32_t>(UpdatePhase::Count);
		int64_t m_start = 0, m_last = 0, m_reporting = 0, m_ticks[kPhases] = {};
		uint32_t m_generation = 0, m_reached = 1;
		UpdatePhase m_phase = UpdatePhase::World;
		bool m_entered = false;
		void Accumulate(int64_t now);

	public:
		UpdateTrace();
		~UpdateTrace();
		void Next(UpdatePhase phase);
		UpdateTrace(const UpdateTrace&) = delete;
		UpdateTrace& operator=(const UpdateTrace&) = delete;
	};

	class Scope {
		int64_t m_start = 0;
		uint32_t m_generation = 0, m_window = 0;
		Section m_section;
		bool m_entered = false;

	public:
		explicit Scope(Section section);
		~Scope();
		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;
	};

	class Frame {
		int64_t m_start = 0;
		uint32_t m_generation = 0;

	public:
		explicit Frame(bool active);
		~Frame();
		Frame(const Frame&) = delete;
		Frame& operator=(const Frame&) = delete;
	};
}
