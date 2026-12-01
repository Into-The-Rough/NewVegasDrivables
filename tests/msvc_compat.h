//host only. force included with -include when building a harness against code that
//is otherwise compiled by msvc, so the code under test needs no portability edits
#pragma once

#include <cstddef>
#include <cstring>
#include <strings.h>

#define _TRUNCATE ((size_t)-1)

inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }

template <size_t N>
inline int strncpy_s(char (&dest)[N], const char* src, size_t)
{
	std::strncpy(dest, src, N - 1);
	dest[N - 1] = 0;
	return 0;
}
