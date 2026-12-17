#pragma once
#include <cstddef>
#include <cstring>

namespace Drivables::MountNoun {
	constexpr const char* kDefault = "horse";

	//{mount}, {Mount} and {MOUNT} name the mount lower, capitalised and upper
	inline bool Cased(const char* name, size_t length, const char* noun, char* out, size_t size)
	{
		if (length != 5 || !size || (strncmp(name, "mount", 5) && strncmp(name, "Mount", 5) && strncmp(name, "MOUNT", 5)))
			return false;
		if (!noun || !*noun) noun = kDefault;
		size_t used = 0;
		for (; noun[used] && used + 1 < size; used++) {
			char c = noun[used];
			bool upper = name[1] == 'O' || (used == 0 && name[0] == 'M');
			if (upper && c >= 'a' && c <= 'z') c -= 32;
			else if (!upper && c >= 'A' && c <= 'Z') c += 32;
			out[used] = c;
		}
		out[used] = 0;
		return true;
	}

	inline const char* Expand(const char* text, const char* noun, char* out, size_t size)
	{
		if (!size) return out;
		size_t used = 0;
		for (const char* p = text ? text : ""; *p && used + 1 < size;) {
			char word[32];
			bool token = !strncmp(p, "{mount}", 7) || !strncmp(p, "{Mount}", 7) || !strncmp(p, "{MOUNT}", 7);
			if (token && Cased(p + 1, 5, noun, word, sizeof(word))) {
				for (const char* w = word; *w && used + 1 < size; w++) out[used++] = *w;
				p += 7;
			} else out[used++] = *p++;
		}
		out[used] = 0;
		return out;
	}

	template<size_t N>
	inline const char* Expand(const char* text, const char* noun, char (&out)[N])
	{
		return Expand(text, noun, out, N);
	}
}
