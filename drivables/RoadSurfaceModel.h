#pragma once
#include <cstring>

namespace Drivables {
	//a model the roads are made of: landscape\roads pieces and static collection models named for roads
	inline bool RoadSurfaceModel(const char* model)
	{
		if (!model) return false;
		if (!_strnicmp(model, "landscape\\roads\\", 16) || !_strnicmp(model, "landscape/roads/", 16)) return true;
		if (_strnicmp(model, "scol\\", 5) && _strnicmp(model, "scol/", 5)) return false;
		for (const char* name = model + 5; *name; ++name)
			if (!_strnicmp(name, "road", 4)) return true;
		return false;
	}
}
