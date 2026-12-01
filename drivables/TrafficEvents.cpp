#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/TrafficEvents.h"
#include "drivables/Traffic.h"
#include "drivables/Log.h"
#include <atomic>

namespace Drivables::TrafficEvents
{
	constexpr UInt32 kSlots = 64;

	static std::atomic<UInt32> s_hits[kSlots];
	static std::atomic<UInt32> s_dropped{ 0 };

	static void Push(std::atomic<UInt32>* queue, UInt32 refID)
	{
		if (!refID) return;
		for (UInt32 i = 0; i < kSlots; i++)
			if (queue[i].load() == refID) return;
		for (UInt32 i = 0; i < kSlots; i++) {
			UInt32 empty = 0;
			if (queue[i].compare_exchange_strong(empty, refID)) return;
		}
		s_dropped.fetch_add(1);
	}

	void QueueHit(UInt32 victimRefID)
	{
		Push(s_hits, victimRefID);
	}

	void Drain()
	{
		for (UInt32 i = 0; i < kSlots; i++)
			if (UInt32 id = s_hits[i].exchange(0)) Traffic::NoteAttacked(id);
		if (UInt32 dropped = s_dropped.exchange(0))
			Log("traffic events: %u dropped, queue full", dropped);
	}

	void Clear()
	{
		for (UInt32 i = 0; i < kSlots; i++) s_hits[i].store(0);
		s_dropped.store(0);
	}
}
