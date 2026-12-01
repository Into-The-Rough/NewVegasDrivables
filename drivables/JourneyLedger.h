#pragma once
#include <cstdint>
#include <cmath>

struct NVSESerializationInterface;

namespace Drivables::JourneyLedger
{
	constexpr unsigned kRecordType = 'DJRN';
	constexpr unsigned kMaxEntries = 10;
	enum class Stage : std::uint8_t { Riding, Parking, WalkToActivity, Activity, WalkToBike, Boarding, Finished };
	struct Entry
	{
		std::uint32_t vehicle = 0, vehicleBase = 0, rider = 0, riderBase = 0;
		std::uint32_t quest = 0, world = 0, revision = 0;
		float progress = 0, seconds = 0;
		float physicalProgress = 0;
		Stage stage = Stage::Boarding, physicalStage = Stage::Boarding;
		std::uint8_t direction = 0, physicalDirection = 0;
		bool suspended = false;
		std::uint8_t handoff = 0;
		float observedSeconds = 0;
		std::uint32_t trip = 0;
		//legs still to ride including the current one, and the journey's own activity markers
		std::uint8_t legs = 1;
		//the leg the pair stood on when it was suspended, the timetable moves trip and legs on without it
		std::uint32_t physicalTrip = 0;
		std::uint8_t physicalLegs = 1;
		std::uint32_t markers[2] = {};
	};
	inline bool Valid(const Entry& e)
	{
		bool pair = e.vehicle && e.vehicleBase && e.rider && e.riderBase && e.quest && e.world;
		bool remainder = e.stage == Stage::Finished && ((e.vehicle && e.vehicleBase) || (e.rider && e.riderBase));
		return (pair || remainder) && e.vehicle != e.rider
			&& e.revision && e.direction < 2 && e.physicalDirection < 2
			&& e.stage <= Stage::Finished && e.physicalStage <= Stage::Finished && e.handoff <= 1
			&& std::isfinite(e.progress) && e.progress >= 0 && e.progress < 2000000
			&& std::isfinite(e.physicalProgress) && e.physicalProgress >= 0 && e.physicalProgress < 2000000
			&& std::isfinite(e.seconds) && e.seconds >= 0 && e.seconds <= 86400
			&& std::isfinite(e.observedSeconds) && e.observedSeconds >= 0 && e.observedSeconds <= 86400
			&& e.trip < 512 && e.legs <= 16;
	}
	struct Clock
	{
		double day = 0;
		bool seeded = false;
		double Step(float dt, double now, double scale)
		{
			if (!std::isfinite(now) || !std::isfinite(scale) || scale <= 0
				|| !std::isfinite(dt) || dt < 0) return 0;
			double elapsed = dt;
			//float gamedays loses seconds at large dates; only a clear calendar jump replaces frame time
			if (seeded && now > day) {
				double jump = (now - day) * 86400;
				if (jump > std::fmax(120.0, double(dt) * scale + 30)) elapsed = jump / scale;
			}
			seeded = true; day = now;
			return elapsed;
		}
	};
	unsigned Count();
	bool Read(unsigned index, Entry& out);
	bool Put(unsigned index, const Entry& entry);
	void Erase(unsigned index);
	void Clear();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
}
