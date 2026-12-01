#pragma once

namespace Drivables::FloatingPassengerPolicy {
	constexpr char Fold(char c)
	{
		return c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a')
													  : c;
	}

	constexpr bool Separator(char c) { return c == ',' || c == ';'; }

	constexpr bool Space(char c) { return c == ' ' || c == '\t'; }

	//a list of skeleton paths split by commas or semicolons, matched ignoring case and slash direction
	constexpr bool SkeletonListed(const char* list, const char* model)
	{
		if (!list || !model || !*model) return false;
		while (*list) {
			while (Space(*list) || Separator(*list)) ++list;
			const char* end = list;
			while (*end && !Separator(*end)) ++end;
			const char* last = end;
			while (last > list && Space(last[-1])) --last;
			const char* at = model;
			const char* entry = list;
			while (entry < last && *at && Fold(*entry) == Fold(*at)) {
				++entry;
				++at;
			}
			if (entry == last && !*at && last > list) return true;
			list = end;
		}
		return false;
	}
}
