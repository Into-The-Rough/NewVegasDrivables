#pragma once

#include <array>
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace CarAnimAssets
{
	using Handle = std::uint16_t;
	constexpr Handle kInvalid = 0xFFFF;
	constexpr unsigned kCapacity = 1024;

	template<class Definition, class Runtime> class Store
	{
		struct Entry
		{
			Runtime runtime{};
			const Definition* definition = nullptr;
			enum { Empty, Building, Ready, Failed } state = Empty;
		};
		std::array<Entry, kCapacity> entries{};
		std::array<Handle, kCapacity> byName{};
		unsigned count = 0;
		bool bound = false;
	public:
		bool Bind(const std::vector<Definition>& definitions)
		{
			if (bound || definitions.size() > kCapacity) return false;
			count = static_cast<unsigned>(definitions.size());
			for (unsigned i = 0; i < count; ++i) {
				entries[i].definition = &definitions[i];
				byName[i] = static_cast<Handle>(i);
			}
			std::sort(byName.begin(), byName.begin() + count, [&](Handle a, Handle b) {
				return definitions[a].id < definitions[b].id;
			});
			bound = true;
			return true;
		}
		Handle Find(const char* id) const
		{
			if (!id || !*id) return kInvalid;
			unsigned first = 0, last = count;
			while (first < last) {
				unsigned middle = first + (last - first) / 2;
				int compared = entries[byName[middle]].definition->id.compare(id);
				if (!compared) return byName[middle];
				if (compared < 0) first = middle + 1;
				else last = middle;
			}
			return kInvalid;
		}
		const Definition* DefinitionAt(Handle handle) const
		{
			return handle < count ? entries[handle].definition : nullptr;
		}
		const Runtime* Get(Handle handle) const
		{
			return handle < count && entries[handle].state == Entry::Ready ? &entries[handle].runtime : nullptr;
		}
		template<class Build> bool Prepare(Handle handle, Build build)
		{
			if (handle >= count) return false;
			auto& entry = entries[handle];
			if (entry.state == Entry::Ready) return true;
			if (entry.state != Entry::Empty) return false;
			entry.state = Entry::Building;
			bool ready = build(*entry.definition, entry.runtime);
			entry.state = ready ? Entry::Ready : Entry::Failed;
			return ready;
		}
	};
}
