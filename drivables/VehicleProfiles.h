#pragma once
#include "Config.h"
#include <vector>
#include <cstdint>

class TESForm;
class TESObjectREFR;

namespace Drivables
{
	bool IsWorkerVehicleBase(TESForm* base);
	bool IsRegisteredVehicleBase(TESForm* base);
	bool IsRegisteredVehicleActor(TESObjectREFR* ref);
	bool IsLivingMountActor(TESObjectREFR* ref);
	Config* ProfileForForm(UInt32 formID);
	Config* ProfileForVehicle(TESObjectREFR* vehicle);
	//the word the player sees for this living mount, horse when it has no profile
	const char* MountNounOf(TESObjectREFR* mount);
	const char* MountNounOf(UInt32 refID);
	const char* PromptForSection(const char* section);
	const char* SectionForVehicle(TESObjectREFR* vehicle);
	UInt32 BuiltinVehicleLow(UInt32 formID);
	UInt32 SharedVehicleForm(UInt32 lowID);

	namespace VehicleProfiles
	{
		//shipped is the profile before the workshop file, authored is the profile with it
		struct Entry {
			UInt32 formID;
			Config authored;
			Config cfg;
			char section[96] = "";
			Config shipped;
		};
		const std::vector<Entry>& Entries();
		UInt32 HullProfileForBase(UInt32 baseForm);
		const std::vector<UInt32>& BaseForms();
		void Clear();
		void CaptureWorkerBases();
		UInt32 WorkerBaseCount();
		void RecoverBaseForms();
		UInt32 Hash();
		std::uint64_t LifetimeGeneration();
		void Load(Config& selected, Config& global, UInt32& aiSessionCap,
			void (*bindHoofSound)(UInt8));
	}
}
