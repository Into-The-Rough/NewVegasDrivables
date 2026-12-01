#pragma once
#include <cstdint>
#include <cstring>

namespace Drivables::VehicleAwardPolicy {
	enum Award : uint8_t {
		Shuriken,
		NukaTruck,
		SunsetTruck,
		Balloon,
		Brotherhood,
		Highwayman,
		Khan,
		Count
	};

	enum Status : uint8_t {
		Locked,
		Available,
		Claimed
	};

	constexpr uint8_t kAllCourses = 0x3F;
	constexpr uint16_t kAllNotices = 0x7FF;
	constexpr uint32_t kRecordVersion = 1, kRecordBytes = Count + 6;

	struct State {
		uint8_t awards[Count]{};
		uint8_t podium = 0;
		uint16_t earned = 0, shown = 0;
		bool invalid = false;
	};

	inline bool Unlock(State& state, Award award)
	{
		if (state.invalid || award >= Count || state.awards[award] != Locked) return false;
		state.awards[award] = Available;
		if (award != Khan) state.earned |= uint16_t(1u << award);
		return true;
	}

	inline uint8_t CourseBit(const char* name)
	{
		static const char* const names[] = {"Nuka-Cola Speedway", "Mojave Oval", "Mojave Cycle Circuit",
			"Ivanpah Buggy Race", "Mojave Steeplechase", "The Repconn Arena"};
		if (name)
			for (uint8_t i = 0; i < 6; ++i)
				if (!std::strcmp(name, names[i])) return uint8_t(1u << i);
		return 0;
	}

	inline void RecordFinish(State& state, const char* course, bool motorcycle, bool finished,
		bool dnf, bool estimated, uint32_t place, uint32_t entrants)
	{
		if (state.invalid || !finished || dnf || estimated || entrants < 2 || !place || place > entrants) return;
		uint8_t bit = CourseBit(course);
		if (place == 1) {
			if (motorcycle) Unlock(state, Shuriken);
			if (bit == 1) Unlock(state, NukaTruck);
		}
		if (place <= 3) state.podium |= bit;
		if (state.podium == kAllCourses) Unlock(state, Highwayman);
	}

	inline void Encode(const State& state, uint8_t (&bytes)[kRecordBytes])
	{
		std::memcpy(bytes, state.awards, Count);
		bytes[Count] = state.podium;
		bytes[Count + 1] = uint8_t(state.earned);
		bytes[Count + 2] = uint8_t(state.earned >> 8);
		bytes[Count + 3] = uint8_t(state.shown);
		bytes[Count + 4] = uint8_t(state.shown >> 8);
		bytes[Count + 5] = state.invalid ? 1 : 0;
	}

	inline bool Decode(State& state, const uint8_t (&bytes)[kRecordBytes])
	{
		State candidate;
		std::memcpy(candidate.awards, bytes, Count);
		candidate.podium = bytes[Count];
		candidate.earned = uint16_t(bytes[Count + 1] | (bytes[Count + 2] << 8));
		candidate.shown = uint16_t(bytes[Count + 3] | (bytes[Count + 4] << 8));
		bool valid = bytes[Count + 5] == 0 && !(candidate.podium & ~kAllCourses)
			&& !(candidate.earned & ~kAllNotices) && !(candidate.shown & ~candidate.earned);
		for (uint8_t i = 0; i < Count; ++i) {
			valid &= candidate.awards[i] <= Claimed;
			bool earned = (candidate.earned & (1u << i)) != 0;
			valid &= earned == (i == Khan ? candidate.awards[i] == Claimed : candidate.awards[i] != Locked);
		}
		valid &= (candidate.awards[Highwayman] != Locked) == (candidate.podium == kAllCourses);
		if (!valid) {
			state = {};
			state.invalid = true;
			return false;
		}
		state = candidate;
		return true;
	}
}
