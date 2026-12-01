#pragma once

#include <string>
#include <vector>

namespace VehicleImpact
{
	constexpr int kMaxRawMaterial = 40;		//GetSoundForType switch tops out at 35
	constexpr int kMaxOverrides = 96;
	constexpr int kMaxFolderChars = 200;

	enum ImpactClass
	{
		kClass_Vegetation,
		kClass_ThinMetal,
		kClass_SolidMetal,
		kClass_HollowMetal,
		kClass_Wood,
		kClass_HollowWood,
		kClass_Stone,
		kClass_Glass,
		kClass_Organic,
		kClass_GenericRigid,
		kClass_BankCount,
		//resolved through ImpactMixer::GetSoundForType at playback, no authored bank
		kClass_EngineMaterial = kClass_BankCount,
		kClass_None
	};

	enum ImpactKind
	{
		kImpact_Tap,
		kImpact_Hit,
		kImpact_Break,
		kImpact_Actor,
		kImpact_Landing
	};

	const char* ClassName(int cls);
	int FindClass(const char* name);

	struct ImpactBank
	{
		std::string tapFolder;
		std::string hitFolder;
		std::string breakFolder;
		float gainDb = 0;
	};

	struct OverrideSpec
	{
		char editorID[64] = {};
		int cls = kClass_None;
	};

	struct ImpactProfile
	{
		//speeds are metres per second (sim native, ~= game units / 70)
		float sameTargetCooldown = 0.30f;
		float globalCooldown = 0.06f;
		int maxVoices = 2;
		float tapMinimumSpeed = 1.5f;
		float hitSpeed = 6.0f;
		float chassisEnergyKJ = 20.0f;
		float fullGainSpeed = 18.0f;
		float ownerlessGridUnits = 64.0f;
		float engineTierMass = 50.0f;		//mass fed to GetSoundForType, picks its Small/Medium/Large tier
		int materialClass[kMaxRawMaterial];		//kClass_None resolves through the engine tier
		ImpactBank banks[kClass_BankCount];
		//per-raw-material banks, [ImpactBank.N] sections, win over the class map at the material tier
		ImpactBank materialBanks[kMaxRawMaterial];
		OverrideSpec overrides[kMaxOverrides];	//sorted by editor id
		int overrideCount = 0;

		ImpactProfile();
		const char* Folder(int cls, ImpactKind kind) const;
		const char* MaterialFolder(int material, ImpactKind kind) const;
		float MaterialGainDb(int material) const;
		int OverrideClass(const char* editorID) const;
	};

	struct Rejection
	{
		std::string where;
		std::string reason;		//stable code shared with tools/validate_profiles.py
		std::string detail;
	};

	struct ParseResult
	{
		ImpactProfile profile;
		std::vector<Rejection> rejected;
		int unknownKeys = 0;
		bool valid = false;		//any rejection invalidates the file, the feature then stays off
	};

	bool ParseImpactText(const char* text, ParseResult& out);
	bool ParseImpactFile(const char* path, ParseResult& out);
	bool CheckFolderPath(const std::string& path, std::string& reason);

	//shared with the [Destructibles] loader, accepts breakKJ,workKJ with an optional class name
	bool ParseDestructibleValue(const std::string& value, float& breakKJ, float& workKJ,
		int& cls, std::string& reason);
}
