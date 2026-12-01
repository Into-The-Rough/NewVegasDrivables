#pragma once

namespace Drivables::HeapAllocationHistory {
	constexpr unsigned kStackDepth = 6;

	enum State : unsigned {
		Empty,
		Allocated,
		FreeAttempted
	};

	enum Operation : unsigned {
		AllocationReturned = 1,
		FreeCalled,
		RepeatedFree,
		LiveReplaced
	};

	struct Event {
		unsigned long long sequence;
		unsigned tick, thread;
		unsigned stack[kStackDepth];
	};

	struct Allocation {
		unsigned heap, address, size, state;
		Event allocated, freed;
	};

	struct Recent {
		unsigned heap, address, size, operation;
		Event event;
	};

	template<unsigned Sets, unsigned RecentCount> struct Records {
		static_assert(Sets && !(Sets & (Sets - 1)));
		static_assert(RecentCount && !(RecentCount & (RecentCount - 1)));
		Allocation slots[Sets][4];
		Recent recent[RecentCount];
		unsigned long long sequence, evictions, liveEvictions, unknownFrees, repeatedFrees, liveReplacements;

		unsigned Bucket(unsigned heap, unsigned address) const
		{
			unsigned hash = (address >> 3) ^ heap;
			hash ^= hash >> 16;
			hash *= 0x7FEB352D;
			hash ^= hash >> 15;
			return hash & (Sets - 1);
		}

		const Allocation* Find(unsigned heap, unsigned address) const
		{
			for (const auto& item : slots[Bucket(heap, address)])
				if (item.address == address && item.heap == heap) return &item;
			return nullptr;
		}

		void Record(unsigned heap, unsigned address, unsigned size, bool freeing, Event event)
		{
			if (!address) return;
			event.sequence = ++sequence;
			Allocation* chosen = nullptr;
			for (auto& item : slots[Bucket(heap, address)]) {
				if (item.address == address && item.heap == heap) {
					chosen = &item;
					break;
				}
				if (!chosen || !item.address || (chosen->address && (item.state > chosen->state || (item.state == chosen->state && (item.allocated.sequence + item.freed.sequence < chosen->allocated.sequence + chosen->freed.sequence))))) chosen = &item;
			}
			if (chosen->address != address || chosen->heap != heap) {
				if (chosen->address) {
					++evictions;
					if (chosen->state == Allocated) ++liveEvictions;
				}
				*chosen = {};
				chosen->heap = heap;
				chosen->address = address;
			}
			unsigned operation = freeing ? FreeCalled : AllocationReturned;
			if (freeing) {
				if (!chosen->allocated.sequence) ++unknownFrees;
				if (chosen->state == FreeAttempted) {
					++repeatedFrees;
					operation = RepeatedFree;
				}
				chosen->freed = event;
				chosen->state = FreeAttempted;
			} else {
				if (chosen->state == Allocated) {
					++liveReplacements;
					operation = LiveReplaced;
				}
				chosen->allocated = event;
				chosen->size = size;
				chosen->state = Allocated;
			}
			recent[(sequence - 1) & (RecentCount - 1)] = {heap, address, chosen->size, operation, event};
		}
	};
}
