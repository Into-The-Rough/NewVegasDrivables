#pragma once

#include "ShowroomLoadState.h"

class NiAVObject;

namespace Drivables::ShowroomLoading {

	void Select(uint32_t formID, const char* path);
	void Update();
	void Clear();
	Status Current();
	NiAVObject* Studio();
	NiAVObject* Vehicle();
}
