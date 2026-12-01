#pragma once
#include "HorseAffinityPolicy.h"

namespace HorseAffinitySave
{
	constexpr std::uint32_t kVersion = 6, kHeaderBytes = 20, kContextBytes = 64, kRowBytes = 58 + kContextBytes;
	template<class Writer> void WriteClock(Writer& writer, HorseAffinityPolicy::Clock value)
	{
		writer.Write32(static_cast<std::uint32_t>(value));
		writer.Write32(static_cast<std::uint32_t>(value >> 32));
	}
	template<class Reader> HorseAffinityPolicy::Clock ReadClock(Reader& reader)
	{
		HorseAffinityPolicy::Clock low = reader.Read32();
		return low | (HorseAffinityPolicy::Clock(reader.Read32()) << 32);
	}
	template<class Writer> void Write(Writer& writer, const HorseAffinityPolicy::State& state)
	{
		writer.Write32(state.progress);
		WriteClock(writer, state.rewardAt); WriteClock(writer, state.recoveryAt);
		WriteClock(writer, state.incidentUntil); WriteClock(writer, state.lastIncident);
		WriteClock(writer, state.waryUntil); WriteClock(writer, state.socialAt);
		writer.Write32(state.rng); writer.Write32(state.incidentLoss);
		writer.Write8(state.incidents); writer.Write8(state.stage);
		writer.Write8(state.announced); writer.Write8(state.encounterConsumed ? 1 : 0);
	}
	template<class Reader> bool Read(Reader& reader, HorseAffinityPolicy::State& state)
	{
		state.progress = reader.Read32();
		state.rewardAt = ReadClock(reader); state.recoveryAt = ReadClock(reader);
		state.incidentUntil = ReadClock(reader); state.lastIncident = ReadClock(reader);
		state.waryUntil = ReadClock(reader); state.socialAt = ReadClock(reader);
		state.rng = reader.Read32(); state.incidentLoss = reader.Read32();
		state.incidents = reader.Read8(); state.stage = static_cast<HorseAffinityPolicy::Stage>(reader.Read8());
		state.announced = static_cast<HorseAffinityPolicy::Stage>(reader.Read8());
		auto consumed = reader.Read8(); state.encounterConsumed = consumed != 0;
		return consumed <= 1;
	}
}
