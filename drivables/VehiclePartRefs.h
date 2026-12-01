#pragma once

namespace Drivables
{
	template<class ID, class Match>
	unsigned SnapshotPartRefs(ID* refs, unsigned capacity, Match matches)
	{
		constexpr unsigned kBatch = 64;
		ID after = 0;
		unsigned written = 0;
		while (written < capacity) {
			ID batch[kBatch];
			const unsigned count = OneBody::CopyHullRefsAfter(after, batch, kBatch);
			if (!count) break;
			for (unsigned i = 0; i < count && written < capacity; ++i)
				if (matches(batch[i])) refs[written++] = batch[i];
			after = batch[count - 1];
			if (count < kBatch) break;
		}
		return written;
	}
}
