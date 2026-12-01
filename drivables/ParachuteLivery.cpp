#include "nvse/PluginAPI.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "ParachuteLivery.h"
#include "ParachuteLiveryPolicy.h"
#include "SceneApi.h"
#include "Log.h"

namespace Drivables::ParachuteLivery
{
	const char* SelectModel()
	{
		//falloutnv.esm: repnvncr, repnvcaesarslegion, repnvbrotherhood
		static constexpr UInt32 reputationIDs[] = { 0x000F43DE, 0x000F43DD, 0x0011E662 };
		static constexpr const char* paths[] = {
			"Meshes\\drivables\\parachute\\parachute.nif",
			"Meshes\\drivables\\parachute\\parachute_ncr.nif",
			"Meshes\\drivables\\parachute\\parachute_legion.nif",
			"Meshes\\drivables\\parachute\\parachute_brotherhood.nif",
		};
		Reputation relations[Count - 1] = {};
		for (unsigned i = 0; i < Count - 1; ++i) {
			TESForm* form = LookupForm(reputationIDs[i]);
			if (!form || form->typeID != kFormType_TESReputation) continue;
			//getreputationpct: thiscall, rep in ecx, 1=fame/0=infamy, ratio in st0, ret 4
			static constexpr UInt32 kGetReputationPct = 0x616A60;
			relations[i].fame = ThisCall<double>(kGetReputationPct, form, 1);
			relations[i].infamy = ThisCall<double>(kGetReputationPct, form, 0);
		}
		Kind selected = Select(relations);
		Log("chute: livery=%u net reputation ncr=%.3f legion=%.3f brotherhood=%.3f",
			selected, relations[0].fame - relations[0].infamy,
			relations[1].fame - relations[1].infamy, relations[2].fame - relations[2].infamy);
		return paths[selected];
	}
}
