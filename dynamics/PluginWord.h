#pragma once

#include <cctype>
#include <cstddef>
#include <cstring>

//a plugin file name opening a course line, spaces allowed, ending at its .esm, .esp or .esl
namespace Drivables::PluginWord {
	//copies the name into out and returns the text after it, nullptr when there is none or it does not fit
	inline const char* Read(const char* text, char* out, size_t size)
	{
		while (*text == ' ' || *text == '\t') ++text;
		for (const char* at = text; *at; ++at) {
			if (at[0] != '.' || !at[1] || !at[2] || !at[3]) continue;
			const char e = (char)std::tolower((unsigned char)at[1]), s = (char)std::tolower((unsigned char)at[2]),
					   kind = (char)std::tolower((unsigned char)at[3]);
			if (e != 'e' || s != 's' || (kind != 'm' && kind != 'p' && kind != 'l')) continue;
			if (at[4] && at[4] != ' ' && at[4] != '\t' && at[4] != '\r' && at[4] != '\n') continue;
			const size_t length = (size_t)(at + 4 - text);
			if (length >= size) return nullptr;
			std::memcpy(out, text, length);
			out[length] = 0;
			return at + 4;
		}
		return nullptr;
	}
}
