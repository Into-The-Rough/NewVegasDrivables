#pragma once

#include <cstddef>
#include <cstring>

namespace VehicleAudio::SoundSourcePolicy {
	//0xAEB270 opens a sound's ogg only under a few sound flags, this one mutes it through a pause where the rest halt
	constexpr unsigned kOggFlag = 0x2000;

	inline bool EndsWith(const char* text, size_t length, const char* ending)
	{
		size_t size = strlen(ending);
		if (length < size) return false;
		for (size_t i = 0; i < size; i++) {
			char c = text[length - size + i];
			if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
			if (c != ending[i]) return false;
		}
		return true;
	}

	inline bool Contains(const char* text, size_t length, const char* part)
	{
		size_t size = strlen(part);
		for (size_t start = 0; start + size <= length; start++)
			if (EndsWith(text, start + size, part)) return true;
		return false;
	}

	//the file 0xAF1E00 opens for a .wav path, it swaps the first extension it finds so a path with a second one has no twin
	inline bool OggTwin(const char* path, char* out, size_t size)
	{
		size_t length = path ? strlen(path) : 0;
		if (length < 5 || length >= size || !EndsWith(path, length, ".wav")) return false;
		if (Contains(path, length - 4, ".wav") || Contains(path, length, ".ogg") || Contains(path, length, ".mp3"))
			return false;
		memcpy(out, path, length + 1);
		memcpy(out + length - 3, "ogg", 3);
		return true;
	}

	inline unsigned Flags(unsigned base, bool oggOnDisk) { return oggOnDisk ? base | kOggFlag : base; }
}
