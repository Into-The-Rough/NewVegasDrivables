#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace Drivables::WatchMemory
{
	inline bool Contains(uint32_t base, uint32_t size, uint32_t address, uint32_t bytes)
	{
		return size <= UINT32_MAX - base && address >= base && bytes <= size
			&& address - base <= size - bytes;
	}

	//diagnostics may inspect corrupt or decommitted storage; never catch the engine call itself
	__declspec(noinline) inline bool Copy(const void* source, void* destination, size_t bytes)
	{
		__try {
			memcpy(destination, source, bytes);
			return true;
		}
		__except ((GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION
			|| GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR)
			? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
			return false;
		}
	}

	template <class T> bool Read(const T* source, T& value)
	{
		T snapshot;
		if (!Copy(source, &snapshot, sizeof(snapshot))) return false;
		value = snapshot;
		return true;
	}
}
