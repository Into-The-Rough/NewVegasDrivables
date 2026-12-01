#pragma once
#include <cstdint>

namespace Drivables
{
	class RetiredReferences
	{
		static constexpr unsigned kCapacity = 65536;
		struct Entry { const void* address = nullptr; unsigned id = 0; } entries[kCapacity];
		unsigned count = 0;
		static unsigned Slot(const void* address) {
			return unsigned((reinterpret_cast<std::uintptr_t>(address) >> 2) * 2654435761u) & (kCapacity - 1);
		}
	public:
		bool Full() const { return count == kCapacity / 2; }
		bool Add(const void* address, unsigned id) {
			if (!address) return false;
			unsigned slot = Slot(address);
			for (unsigned n = 0; n < kCapacity; ++n, slot = (slot + 1) & (kCapacity - 1)) {
				auto& entry = entries[slot];
				if (entry.address == address) return true;
				if (!entry.address) {
					if (Full()) return false;
					entry = {address, id}; ++count;
					return true;
				}
			}
			return false;
		}
		bool Find(const void* address, unsigned& id) const {
			if (!address) return false;
			unsigned slot = Slot(address);
			for (unsigned n = 0; n < kCapacity; ++n, slot = (slot + 1) & (kCapacity - 1)) {
				const auto& entry = entries[slot];
				if (!entry.address) return false;
				if (entry.address == address) { id = entry.id; return true; }
			}
			return false;
		}
	};
}
