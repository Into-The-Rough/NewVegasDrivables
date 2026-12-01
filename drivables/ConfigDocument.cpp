#include "ConfigDocument.h"
#include "Log.h"
#include <cstring>

namespace Drivables
{
	constexpr UInt32 kConfigSchemaVersion = 22;

	ConfigDocument ConfigSource::Read(std::istream& file)
	{
		ConfigDocument document;
		std::string line, section;
		SInt32 activeVehicle = -1;
		while (std::getline(file, line)) {
			for (char ch : line) {
				hash ^= (UInt8)ch;
				hash *= 16777619u;
			}
			hash ^= '\n';
			hash *= 16777619u;
			while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.erase(0, 1);
			while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
			if (line.empty() || line[0] == ';') continue;
			if (line[0] == '[') {
				size_t end = line.find(']');
				section = end == std::string::npos ? "" : line.substr(1, end - 1);
				activeVehicle = -1;
				if (section.compare(0, 7, "Vehicle") == 0 && section.size() > 7) {
					document.rawVehicles.push_back(RawVehicleConfig());
					document.rawVehicles.back().section = section;
					activeVehicle = (SInt32)document.rawVehicles.size() - 1;
				}
				continue;
			}
			size_t eq = line.find('=');
			if (eq == std::string::npos) continue;
			std::string key = line.substr(0, eq), value = line.substr(eq + 1);
			while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
			while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.erase(0, 1);
			RawConfigKey raw = { section, key, value };
			if (activeVehicle >= 0) {
				RawVehicleConfig& vehicle = document.rawVehicles[activeVehicle];
				if (key == "sForm") {
					if (!vehicle.spec.empty()) Log("config: [%s] duplicate sForm; last value wins", section.c_str());
					vehicle.spec = value;
				}
				else {
					if (RawHasKey(vehicle.keys, key.c_str()))
						Log("config: [%s] duplicate %s; last value wins", section.c_str(), key.c_str());
					vehicle.keys.push_back(raw);
				}
			}
			else if (section == "Destructibles") document.rawDestructibles.push_back(raw);
			else if (section == "Pad") continue;	//read by RideControls::LoadPadOverrides
			else if (section == "WorldSites") continue; //read by WorldSites
			else if (key == "iConfigVersion") {
				if (document.schemaPresent) Log("config: duplicate iConfigVersion; last value wins");
				document.schemaPresent = ParseConfigUInt(value, 0, document.schemaVersion);
				if (!document.schemaPresent) {
					Log("config: invalid iConfigVersion=%s", value.c_str());
					document.invalid++;
				}
			}
			else if (key == "sDebugSpawnRef") document.debugSpecs.push_back(value);
			else if (key.compare(0, 8, "sVehicle") == 0) {
				document.rawVehicles.push_back(RawVehicleConfig());
				document.rawVehicles.back().section = section.empty() ? "legacy" : section;
				document.rawVehicles.back().spec = value;
			}
			else {
				for (auto& prior : document.globals)
					if (prior.key == key)
						Log("config: global %s repeated in [%s] and [%s]; last value wins",
							key.c_str(), prior.section.c_str(), section.c_str());
				document.globals.push_back(raw);
			}
		}

		if (!document.schemaPresent)
			Log("config: no valid iConfigVersion; loading as legacy schema, expected %u", kConfigSchemaVersion);
		else if (document.schemaVersion < kConfigSchemaVersion)
			Log("config: stale schema %u, expected %u; compatible fallbacks remain active",
				document.schemaVersion, kConfigSchemaVersion);
		else if (document.schemaVersion > kConfigSchemaVersion)
			Log("config: newer schema %u, supported %u; unknown fields will be ignored",
				document.schemaVersion, kConfigSchemaVersion);

		return document;
	}

	void ConfigDocument::ApplyGlobals(Config& config)
	{
		for (auto& raw : globals) ApplyLoadedKey(config, raw, false, unknown, invalid);
	}

	bool ConfigDocument::VehicleSpec(const RawVehicleConfig& vehicle, std::string& mod, UInt32& lowID)
	{
		static const char* requiredProfileKeys[] = {
			"MaxForceXPrime", "MaxForceYPrime", "SteerMax", "SteerMin",
			"WheelTravelUpF", "WheelTravelUpR", "WheelUpF", "WheelUpR", "bFuel",
			"bHasSndIdle", "bHasSndPitch", "bHasSndRoll", "camDistMin", "camOffsetZ",
			"camVelMax", "camVelMin", "damperStiffnessF", "damperStiffnessR",
			"bBoost", "fBoostPower", "fBrakeTorque", "fChassisPitchBumpScale",
			"fChassisPitchDamping", "fChassisPitchFrequency", "fClutchEngage",
			"fCrashDamageMult", "fDiffLock", "fDynamicsCGHeight",
			"fDynamicsFrontDistance", "fDynamicsHalfTrack", "fDynamicsInertiaScale",
			"fDynamicsRearDistance", "fEngineIdleRPM", "fEngineRedlineRPM",
			"bTractionControl", "bHavokDrive", "bHasRadio", "sProxyID",
			"fRideDampingRatio", "fRideFrequencyHz",
			"fRollCentreDrop", "fSprungLoadAuthority",
			"fEngineTorque", "fExitSideOffset", "fFinalDrive", "fFuelBase",
			"fFuelCap", "fGripHard", "fGripMetal", "fGripSoft", "fGripWood", "fMass",
			"fGearRatio1", "fGearRatio2", "fGearRatio3", "fGearRatio4",
			"fGearRatio5", "fGearRatio6", "fLimiterShiftDwell",
			"fPower", "fProbeDepthTolerance", "fProbeFrontPosX", "fProbeFrontPosZ",
			"fProbeHalfWidth", "fProbeHeight", "fProbeRear2PosX", "fProbeRearPosX",
			"fProbeRearPosZ", "fReverseGovernorGain", "fReverseMax", "fReverseRatio",
			"fSeat1stCameraZOffset", "fSeat1stFwd",
			"fRackCenterRate", "fRackInputRate", "fSeat1stZ", "fSeatFwdOffset",
			"fSeatZOffset", "fSteerBlendEnd", "fSteerBlendStart", "fSteerHighSpeedG",
			"fSteerHighSpeedRate", "fSteerLateralG", "fShiftCooldown",
			"fShiftDownRPM", "fShiftDownTime", "fShiftUpFullRPM",
			"fShiftUpLightRPM", "fShiftUpTime", "fSuspensionLoadBlend",
			"fTireCornerStiffnessF", "fTireCornerStiffnessR", "fTireLoadSensitivity",
			"fTopSpeed", "bDirectDrive", "iGears", "restLengthF", "restLengthR", "sForm", "sPrompt",
			"springStiffnessF", "springStiffnessR", "springTravelF", "springTravelR",
			"wheelRadiusUnitF", "wheelRadiusUnitR"
		};
		static const char* requiredLivingMountKeys[] = {
			"sForm", "bLivingMount", "bHorseAppearance", "bHorseTacklessDefault",
			"sPrompt", "fTopSpeed", "fReverseMax",
			"fAnimSpeedBase", "fMountAccel", "fMountTurnRate", "bCreatureAnims",
			"fMountRunAnimSpeed", "fMountRunThreshold", "bBoost",
			"fMountSprintAnimSpeed", "fMountSprintThreshold", "fMountCanterAnimSpeed",
			"fMountCanterThreshold", "fMountPivotRate", "fMountTurnAttack", "fMountTurnRelease",
			"fMountGallopTurnScale", "bMountRiderPhaseCarry", "bMountContinuousCanter", "fJumpVelocity",
			"bMountRiderAnim", "sMountNode", "fMountVisualYaw", "fMountRiderYaw", "bMountLowSeat", "fMountRiderTilt",
			"fRiderFwdOffset", "fRiderSideOffset", "fRiderZOffset",
			"fSeatFwdOffset", "fSeatZOffset", "fSeat1stFwd", "fSeat1stZ",
			"fSeat1stCameraZOffset", "fExitSideOffset", "camDistMin", "camOffsetZ",
			"bDriveByWeapons", "bDriveByAllWeapons", "bHavokDrive", "bOneBody",
			"bBicycle", "bMotorcycle", "bRigidDeck"
		};

		bool livingMountProfile = false;
		for (auto& raw : vehicle.keys)
			if (raw.key == "bLivingMount") {
				UInt32 value = 0;
				if (ParseConfigUInt(raw.value, 0, value)) livingMountProfile = value != 0;
			}
		const char* const* requiredKeys = livingMountProfile
			? requiredLivingMountKeys : requiredProfileKeys;
		size_t requiredCount = livingMountProfile
			? sizeof(requiredLivingMountKeys) / sizeof(requiredLivingMountKeys[0])
			: sizeof(requiredProfileKeys) / sizeof(requiredProfileKeys[0]);
		for (size_t i = 0; i < requiredCount; i++) {
			const char* required = requiredKeys[i];
			bool present = !strcmp(required, "sForm") ? !vehicle.spec.empty()
				: RawHasKey(vehicle.keys, required);
			if (!present) {
				Log("config: [%s] missing %s; inherited/default value retained",
					vehicle.section.c_str(), required);
				missing++;
			}
		}
		size_t bar = vehicle.spec.find('|');
		lowID = 0;
		if (bar == std::string::npos || bar == 0 || bar + 1 >= vehicle.spec.size()
			|| !ParseConfigUInt(vehicle.spec.substr(bar + 1), 16, lowID)
			|| lowID > 0x00FFFFFF) {
			Log("config: [%s] invalid sForm=%s; vehicle not registered",
				vehicle.section.c_str(), vehicle.spec.c_str());
			invalid++;
			return false;
		}
		mod = vehicle.spec.substr(0, bar);
		return true;
	}

	Config ConfigDocument::AuthoredProfile(const RawVehicleConfig& vehicle, const Config& global)
	{
		Config authored = global;
		for (auto& raw : vehicle.keys)
			ApplyLoadedKey(authored, raw, true, unknown, invalid);
		return authored;
	}
}
