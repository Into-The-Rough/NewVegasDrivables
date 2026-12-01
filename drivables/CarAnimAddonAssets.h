#pragma once

#include "CarAnimAssetStore.h"
#include "VehicleFeatureDefinitions.h"

class TESIdleForm;
class NiFixedString;
namespace Drivables { struct Config; }

namespace CarAnimAssets
{
	struct Driver
	{
		TESIdleForm* forms[CarAnimPolicy::kGroupCount]{};
		CarAnimPolicy::Available have;
	};
	struct Transition { TESIdleForm* forms[3]{}; };

	bool Initialize();
	Handle FindDriver(const char* id);
	Handle FindTransition(const char* id);
	bool PrepareDriver(Handle handle, TESIdleForm* templateIdle);
	bool PrepareTransition(Handle handle, TESIdleForm* templateIdle);
	const Driver* GetDriver(Handle handle);
	const Transition* GetTransition(Handle handle);
	const Drivables::VehicleFeatures::DriverPack* DriverDefinition(Handle handle);
	const Drivables::VehicleFeatures::Transition* TransitionDefinition(Handle handle);
	const NiFixedString* TransitionKey(Handle handle, unsigned transition);
	bool Owns(TESIdleForm* idle);
	bool ResourceExists(const char* meshesRelativePath);
	bool ValidateProfileResources(const Drivables::Config& config, char* missingPath, unsigned capacity);
}
