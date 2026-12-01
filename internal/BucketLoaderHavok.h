#pragma once
#include <cstddef>

namespace BucketLoaderHavok
{
	struct alignas(16) TransformInfo
	{
		UInt32 material;
		hkpShape* child;
		UInt32 pad[2];
		hkTransform transform;
	};
	struct ListInfo
	{
		UInt32 material;
		hkpShape** children;
		UInt32 count, capacity;
		UInt32* filters;
		UInt32 filterCount, filterCapacity;
	};
#ifndef BUCKET_LOADER_COLLISION_TEST
	static_assert(sizeof(TransformInfo) == 0x50 && offsetof(TransformInfo, child) == 4
		&& offsetof(TransformInfo, transform) == 0x10);
	static_assert(sizeof(ListInfo) == 0x1C && offsetof(ListInfo, children) == 4
		&& offsetof(ListInfo, count) == 8 && offsetof(ListInfo, filters) == 0x10
		&& offsetof(ListInfo, filterCount) == 0x14);
#endif
}
