#pragma once
#include "internal/base_defs.h"

namespace Drivables
{
	void NoteSeenVehicle(UInt32 refID);

	namespace ParkedDiscovery
	{
		void MarkFlatsDirty(UInt32 refID);
		void Forget(UInt32 refID);
		void ResetApplied();
		void Visit(void (*visit)(UInt32, void*), void* context);
		void Update(float dt);
		void ClaimAfterLoad();
		void StageRoots();
	}
}
