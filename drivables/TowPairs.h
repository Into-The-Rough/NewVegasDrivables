#pragma once
#include <cmath>
#include <cstdint>

//the tow pair table: a bounded set of pairs keyed by tug, a ref in at most one pair as tug or trailer, a freed
//slot left as a tombstone until the walk that freed it is over. the rules are pure over plain ids
namespace Drivables::TowPairs {
	constexpr uint32_t kMaxPairs = 16;
	//s one side of a pair may be missing while the other is here before the pair is dropped
	constexpr float kLostSeconds = 3.0f;

	enum class Slot : uint8_t {
		Free,
		Live,
		Dead
	};

	template<class Entry, uint32_t N = kMaxPairs>
	struct Table {
		Entry entries[N];
		Slot slots[N] = {};

		bool Live(uint32_t i) const { return i < N && slots[i] == Slot::Live; }

		int32_t OfTug(uint32_t tug) const
		{
			for (uint32_t i = 0; tug && i < N; ++i)
				if (slots[i] == Slot::Live && entries[i].tug == tug) return int32_t(i);
			return -1;
		}

		int32_t OfTrailer(uint32_t trailer) const
		{
			for (uint32_t i = 0; trailer && i < N; ++i)
				if (slots[i] == Slot::Live && entries[i].trailer == trailer) return int32_t(i);
			return -1;
		}

		//the pair a ref takes part in, as tug or trailer
		int32_t Find(uint32_t ref) const
		{
			int32_t i = OfTug(ref);
			return i >= 0 ? i : OfTrailer(ref);
		}

		//a new pair in a free slot, -1 when either ref already takes part in one, they are the same or none is free
		int32_t Add(uint32_t tug, uint32_t trailer)
		{
			if (!tug || !trailer || tug == trailer || Find(tug) >= 0 || Find(trailer) >= 0) return -1;
			for (uint32_t i = 0; i < N; ++i) {
				if (slots[i] != Slot::Free) continue;
				entries[i] = Entry();
				entries[i].tug = tug;
				entries[i].trailer = trailer;
				slots[i] = Slot::Live;
				return int32_t(i);
			}
			return -1;
		}

		//the slot stays out of use until Sweep, a walk over the table never meets it again or sees it reused
		void Remove(uint32_t i)
		{
			if (!Live(i)) return;
			entries[i].tug = entries[i].trailer = 0;
			slots[i] = Slot::Dead;
		}

		void Sweep()
		{
			for (uint32_t i = 0; i < N; ++i)
				if (slots[i] == Slot::Dead) slots[i] = Slot::Free;
		}

		void Clear()
		{
			for (uint32_t i = 0; i < N; ++i) {
				entries[i] = Entry();
				slots[i] = Slot::Free;
			}
		}

		uint32_t Count() const
		{
			uint32_t n = 0;
			for (uint32_t i = 0; i < N; ++i) n += slots[i] == Slot::Live;
			return n;
		}
	};

	//one side missing while the other is here counts toward dropping the pair when the missing side is gone for good,
	//deleted or disabled, or the tug is driven on without its trailer. both missing is a pair out of the loaded world
	inline bool Lost(float& seconds, bool tugHere, bool trailerHere, bool missingGone, bool tugDriven, float dt, float limit = kLostSeconds)
	{
		if (tugHere == trailerHere || (!missingGone && !(tugHere && tugDriven))) {
			seconds = 0;
			return false;
		}
		if (std::isfinite(dt) && dt > 0) seconds += dt;
		return seconds >= limit;
	}

	//the DTRL record: version 1 holds one pair, version 2 a count and that many
	struct Saved {
		uint32_t tug = 0, trailer = 0, fold = 0, standUp = 0;
	};

	constexpr uint32_t kSavedWords = 4;
	constexpr uint32_t kRecordWords = 1 + kSavedWords * kMaxPairs;

	inline uint32_t Encode(const Saved* pairs, uint32_t count, uint32_t* words)
	{
		if (count > kMaxPairs) count = kMaxPairs;
		words[0] = count;
		for (uint32_t i = 0; i < count; ++i) {
			uint32_t* w = words + 1 + i * kSavedWords;
			w[0] = pairs[i].tug;
			w[1] = pairs[i].trailer;
			w[2] = pairs[i].fold;
			w[3] = pairs[i].standUp;
		}
		return 1 + count * kSavedWords;
	}

	//the pairs a record holds, 0 when it does not fit its version
	inline uint32_t Decode(uint32_t version, const uint32_t* words, uint32_t wordCount, Saved* out, uint32_t capacity)
	{
		const uint32_t* first = words;
		uint32_t count = 0;
		if (version == 1) {
			if (wordCount < kSavedWords) return 0;
			count = 1;
		} else if (version == 2) {
			if (wordCount < 1) return 0;
			count = words[0];
			first = words + 1;
			if (count > capacity || count > kMaxPairs || wordCount < 1 + count * kSavedWords) return 0;
		} else return 0;
		if (count > capacity) return 0;
		for (uint32_t i = 0; i < count; ++i) {
			const uint32_t* w = first + i * kSavedWords;
			out[i] = {w[0], w[1], w[2], w[3]};
		}
		return count;
	}
}
