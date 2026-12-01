#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "drivables/GarageLiveries.h"
#include "drivables/Config.h"
#include "drivables/SceneApi.h"

namespace Drivables::GarageLiveries
{
	unsigned Rows(const Config& config, UInt32 profileForm, const char* baseName, Row* out, unsigned capacity)
	{
		unsigned count = 0;
		for (UInt32 i = 0; i < config.liveryCount && count < capacity; ++i) {
			UInt32 formID = ProfileFormID(config, profileForm, config.liveryLows[i]);
			TESForm* form = LookupForm(formID);
			if (!form || form->typeID != kFormType_TESObjectCONT) continue;
			//the container's own name component, the generic accessor is not linked in this plugin
			const char* name = ((TESObjectCONT*)form)->name.name.m_data;
			//a livery named like its car is a prize or a twin, not a garage choice of its own
			if (!name || !name[0] || (baseName && !_stricmp(name, baseName))) continue;
			out[count++] = { formID, name };
		}
		return count;
	}
}
