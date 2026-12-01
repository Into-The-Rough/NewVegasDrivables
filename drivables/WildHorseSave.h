#pragma once

#include "WildHorsePolicy.h"

namespace WildHorseSave
{
	constexpr unsigned kVersion = 3;
	constexpr unsigned Bytes(unsigned herds) { return 4 + herds * 5 + (WildHorsePolicy::First(herds) + 1) * 7; }
	constexpr unsigned kBytes = Bytes(WildHorsePolicy::kHerds);
	//versions 1 and 2 hold the living herds alone
	constexpr unsigned Herds(unsigned version)
	{
		return version == kVersion ? WildHorsePolicy::kHerds : version == 1 || version == 2 ? WildHorsePolicy::kLivingHerds
																							: 0;
	}
	template<class Writer> void Write(Writer& writer, const WildHorsePolicy::State& state)
	{
		writer.Write32(state.seed);
		for (unsigned h = 0; h < WildHorsePolicy::kHerds; ++h) {
			writer.Write8(state.count[h]); writer.WriteFloat(state.awaySince[h]);
		}
		for (const auto& horse : state.horses) {
			writer.Write32(horse.ref); writer.Write8(horse.profile);
			writer.Write8(horse.coat); writer.Write8(horse.phase);
		}
	}
	template<class Reader> bool Read(Reader& reader, unsigned version, unsigned length,
		unsigned previousRef, WildHorsePolicy::State& state)
	{
		using namespace WildHorsePolicy;
		unsigned herds = Herds(version);
		if (!herds || length != Bytes(herds)) return false;
		State loaded;
		loaded.seed = reader.Read32();
		for (unsigned h = 0; h < herds; ++h) {
			loaded.count[h] = reader.Read8();
			if (!reader.ReadFloat(loaded.awaySince[h])) return false;
		}
		unsigned slots = First(herds);
		for (unsigned i = 0; i <= slots; ++i) {
			auto& horse = loaded.horses[i < slots ? i : kPreviousHorse];
			horse.ref = reader.Read32(); horse.profile = reader.Read8();
			horse.coat = reader.Read8(); horse.phase = (Phase)reader.Read8();
		}
		if (!loaded.seed) return false;
		//a herd the save predates starts fresh
		for (unsigned h = herds; h < kHerds; ++h) Populate(loaded, h, 0);
		if (!Valid(loaded, version == 1)) return false;
		for (auto& horse : loaded.horses) if (horse.ref) {
			std::uint32_t resolved = 0;
			if (!reader.Resolve(horse.ref, resolved) || !resolved) { horse.ref = 0; horse.phase = Dead; }
			else horse.ref = resolved;
		}
		if (!Valid(loaded) || (loaded.horses[kPreviousHorse].ref && loaded.horses[kPreviousHorse].ref != previousRef)) return false;
		state = loaded;
		return true;
	}
}
