#include "VehicleAddonProfiles.h"
#include "ConfigKeys.h"
#include "VehicleAddonPolicy.h"
#include "VehicleAddonDefaults.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>

namespace Drivables::VehicleAddons
{
	static const char* kMeasured[] = {
		"fMass", "fDynamicsFrontDistance", "fDynamicsRearDistance", "fDynamicsHalfTrack",
		"fDynamicsCGHeight", "wheelRadiusUnitF", "wheelRadiusUnitR",
		"wheelHalfWidthUnitF", "wheelHalfWidthUnitR", "WheelUpF", "WheelUpR",
		"restLengthF", "restLengthR", "fSuspensionHalfTrackF", "fSuspensionHalfTrackR",
		"fProbeFrontPosX", "fProbeFrontPosZ", "fProbeRearPosX", "fProbeRearPosZ",
		"fProbeRear2PosX", "fProbeHalfWidth", "fProbeHeight", "fProbeDepthTolerance",
		"fDriverSeatFwd", "fDriverSeatSide", "fDriverSeatZ", "fSeat1stFwd", "fSeat1stZ",
		"fSeat1stCameraZOffset", "camDistMin", "camOffsetZ", "fExitSideOffset",
		"fEngineTorque", "fBrakeTorque", "iGears", "fFinalDrive", "fReverseRatio",
		"fEngineIdleRPM", "fEngineRedlineRPM", "sForm", "sPrompt", "sTemplate"
	};

	static const char* FormType(const std::string& key)
	{
		if (key == "sForm" || key == "sHulkID" || key == "sProxyID" || key == "sParkedProxyID") return "CONT";
		if (key == "sWeaponID" || key == "sMissileID" || key == "sFlamerID") return "WEAP";
		if (key == "sKeyID") return "KEYM";
		if (key == "sDoorLeftID" || key == "sDoorRightID") return "MSTT";
		if (key == "sGearCollisionID") return "STAT";
		if (key.size() >= 6 && key.compare(key.size() - 6, 6, "IdleID") == 0) return "IDLE";
		if (key == "sBodyIdleLeftID" || key == "sBodyIdleRightID") return "IDLE";
		return nullptr;
	}

	static bool Qualified(const std::string& value)
	{
		const auto bar = value.find('|');
		if (bar == std::string::npos || !bar || value.find('|', bar + 1) != std::string::npos) return false;
		const std::string plugin = value.substr(0, bar), number = value.substr(bar + 1);
		if (plugin.size() < 5 || plugin.size() > 255 || plugin != TrimConfigToken(plugin)
			|| plugin.find_first_of("/\\:\r\n\t") != std::string::npos || number.empty() || number.size() > 6) return false;
		const char* extension = plugin.c_str() + plugin.size() - 4;
		if (_stricmp(extension, ".esp") && _stricmp(extension, ".esm")) return false;
		if (number.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
		UInt32 low = 0;
		return ParseConfigUInt(number, 16, low) && low != 0 && low <= 0xFFFFFF;
	}

	static bool FeatureID(const std::string& value)
	{
		if (value.size() > VehiclePacks::kMaxIDBytes) return false;
		const auto colon = value.find(':');
		if (colon == std::string::npos || !colon || colon + 1 == value.size()) return false;
		for (size_t i = 0; i < value.size(); ++i) {
			const char c = value[i];
			if (i == colon || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) continue;
			if (i && i != colon + 1 && (c == '.' || c == '_' || c == '-')) continue;
			return false;
		}
		return true;
	}

	static bool ResourcePath(std::string path)
	{
		if (path == "none") return true;
		std::replace(path.begin(), path.end(), '\\', '/');
		if (path.empty() || path.front() == '/' || path.find(':') != std::string::npos) return false;
		for (size_t at = 0; at < path.size();) {
			const auto end = path.find('/', at);
			const auto part = path.substr(at, end == std::string::npos ? end : end - at);
			if (part == ".." || part == ".") return false;
			if (end == std::string::npos) break;
			at = end + 1;
		}
		return true;
	}

	static UInt32* PassengerIdle(Config& config, const std::string& key)
	{
		if (key.compare(0, 10, "sPassenger") != 0) return nullptr;
		const char* suffix = key.c_str() + 10;
		unsigned index = 0;
		if (*suffix >= '1' && *suffix <= '3') index = *suffix++ - '1';
		if (!std::strcmp(suffix, "IdleID")) return &config.passengerSeats[index].idleLow;
		if (!std::strcmp(suffix, "CreatureIdleID")) return &config.passengerCreatureSeats[index].idleLow;
		return nullptr;
	}

	bool Build(const VehiclePacks::Vehicle& vehicle, const Config& global,
		const ResolveForm& resolve, UInt32& base, Config& output,
		std::vector<VehiclePacks::Diagnostic>& errors)
	{
		const auto before = errors.size();
		auto reject = [&](const VehiclePacks::Field* field, const std::string& key, const char* message) {
			VehiclePacks::Diagnostic error;
			error.source = field ? field->source : vehicle.source;
			error.section = field ? field->section : vehicle.id;
			error.key = key; error.message = message; error.line = field ? field->line : 0;
			errors.push_back(std::move(error));
		};
		Config config;
		Policy::Apply(config, global);
		Defaults::Apply(config, global, {});
		config.qualifiedForms = true;
		config.driverPack[0] = config.transitionPack[0] = config.partsProfile[0] = config.impactProfile[0] = config.audioProfile[0] = 0;
		config.hulkLow = config.keyLow = config.riderIdleLow = config.bodyIdleLow = config.driverIdleLow = 0;
		config.bodyIdleLeftLow = config.bodyIdleRightLow = config.weaponLow = config.missileLow = config.flamerLow = 0;
		config.proxyLow = config.parkedProxyLow = config.gearCollisionLow = config.doorLeftLow = config.doorRightLow = 0;
		config.liveryCount = 0;
		config.oneBody = config.havokDrive = config.nodeWheels = 1;
		config.creatureAnims = config.livingMount = config.horseAppearance = config.horseTacklessDefault = 0;
		config.bicycle = config.motorcycle = config.rigidDeck = config.hopper = config.hoverBike = 0;
		config.boat = config.fixedWing = config.tracked = config.standingRider = 0;
		config.animatedDoors = config.boostOn = 0;
		config.boostPower = 0;
		config.tyrePop = config.glassShatter = config.hoodDamage = config.doorDamage = config.bumperDamage = false;
		config.sndRollCap = config.sndPitchCap = config.sndIdleCap = 0;
		for (auto& seat : config.passengerSeats) seat = PassengerSeatConfig();
		for (auto& seat : config.passengerCreatureSeats) seat = PassengerSeatConfig();
		ApplyKey(config, "iNumCompanions", "0", true);
		std::set<std::string> supplied;
		UInt32 resolvedBase = 0;
		for (const auto& field : vehicle.fields) {
			const std::string& key = field.key;
			if (!supplied.insert(key).second) {
				reject(&field, key, "duplicate vehicle key"); continue;
			}
			if (Policy::IsGlobalKey(key)) {
				reject(&field, key, "player policy belongs in global settings"); continue;
			}
			if (key == "sTemplate") {
				if (field.value != "drivables:road-car-v1") reject(&field, key, "unsupported vehicle template");
				continue;
			}
			if (key == "sDriverPack" || key == "sTransitionPack" || key == "sParts" || key == "sAudioProfile" || key == "sImpactProfile") {
				char* target = key == "sDriverPack" ? config.driverPack : key == "sTransitionPack" ? config.transitionPack
					: key == "sParts" ? config.partsProfile : key == "sImpactProfile" ? config.impactProfile : config.audioProfile;
				if (field.value == "none") { target[0] = 0; continue; }
				if (!FeatureID(field.value)) reject(&field, key, "expected a qualified lowercase feature id");
				else std::copy(field.value.c_str(), field.value.c_str() + field.value.size() + 1, target);
				continue;
			}
			if (key == "sLiveryIDs") {
				if (field.value == "none") continue;
				if (field.value.empty() || field.value.back() == ',') {
					reject(&field, key, "expected a complete livery list or none"); continue;
				}
				std::set<UInt32> liveries;
				size_t at = 0;
				while (at < field.value.size()) {
					size_t end = field.value.find(',', at);
					std::string spec = TrimConfigToken(field.value.substr(at, end == std::string::npos ? end : end - at));
					UInt32 id = Qualified(spec) ? resolve(spec, "CONT") : 0;
					if (!id || config.liveryCount >= 4 || !liveries.insert(id).second) { reject(&field, key, "expected at most four distinct qualified container forms"); break; }
					config.liveryLows[config.liveryCount++] = id;
					if (end == std::string::npos) break;
					at = end + 1;
				}
				continue;
			}
			std::string value = field.value;
			if (const char* type = FormType(key)) {
				UInt32 id = value == "none" ? 0 : Qualified(value) ? resolve(value, type) : 0;
				if ((!id && value != "none") || (key == "sForm" && !id)) {
					reject(&field, key, "missing or wrong-type qualified form"); continue;
				}
				if (key == "sForm") { resolvedBase = id; continue; }
				if (UInt32* idle = PassengerIdle(config, key)) { *idle = id; continue; }
				char hex[16]; std::snprintf(hex, sizeof(hex), "%08lX", id); value = hex;
			}
			if (!key.empty() && key[0] == 'b' && value != "0" && value != "1") {
				reject(&field, key, "boolean must be 0 or 1"); continue;
			}
			if (!key.empty() && key[0] == 's' && !FormType(key)) {
				size_t limit = key == "sPrompt" ? sizeof(config.promptText) : key == "sClass" ? sizeof(config.rideClass)
					: key == "sTagline" ? sizeof(config.tagline) : key == "sHudStyle" ? sizeof(config.hudStyle)
					: key.find("Skeleton") != std::string::npos ? sizeof(config.passengerSeats[0].skeleton) : 96;
				if (value.size() >= limit) { reject(&field, key, "text exceeds runtime field capacity"); continue; }
				if ((key.compare(0, 4, "sSnd") == 0 || key.find("Skeleton") != std::string::npos) && !ResourcePath(value)) {
					reject(&field, key, "asset path must be relative and cannot traverse directories"); continue;
				}
			}
			UInt32 unknown = 0, invalid = 0;
			if (!ApplyLoadedKey(config, {vehicle.id, key, value}, true, unknown, invalid))
				reject(&field, key, unknown ? "unknown vehicle key" : "invalid value");
		}
		for (const char* key : kMeasured)
			if (!supplied.count(key)) reject(nullptr, key, "required authored field is missing");
		if (!config.oneBody || !config.havokDrive || !config.nodeWheels || config.creatureAnims
			|| config.livingMount || config.bicycle || config.motorcycle || config.rigidDeck || config.hopper
			|| config.hoverBike || config.boat || config.fixedWing || config.tracked || config.standingRider
			|| config.humanPowered || config.rotorcraftPresentation || config.vtol || config.hoverRigidFlight
			|| config.tractorBeam || config.turret || config.nukeBay || config.actionJump || config.actionWheelie
			|| config.horseAppearance || config.horseTacklessDefault
			|| config.proxyLow || config.parkedProxyLow || config.gearCollisionLow)
			reject(nullptr, "sTemplate", "road-car-v1 requires a direct wheeled one-body container");
		if (config.mass <= 0 || config.dynamicsFrontDistance <= 0 || config.dynamicsRearDistance <= 0
			|| config.dynamicsHalfTrack <= 0 || config.dynamicsCGHeight <= 0 || config.wheelRadF <= 0 || config.wheelRadR <= 0
			|| config.wheelHalfWidthF <= 0 || config.wheelHalfWidthR <= 0
			|| config.suspensionHalfTrackF <= 0 || config.suspensionHalfTrackR <= 0
			|| config.probeHalfWidth <= 0 || config.probeHeight <= 0 || config.probeDepthTolerance < 0
			|| config.restLenF <= 0 || config.restLenR <= 0 || config.camDistMin <= 0)
			reject(nullptr, "geometry", "mass and vehicle dimensions must be positive");
		if (config.gears < 1 || config.gears > DrivingDynamics::kMaxGears || config.finalDrive <= 0
			|| config.reverseRatio <= 0 || config.engineIdleRPM <= 0 || config.engineRedlineRPM <= config.engineIdleRPM
			|| config.engineTorque <= 0 || config.brakeTorque <= 0)
			reject(nullptr, "drivetrain", "invalid gear count, ratios or engine range");
		for (UInt32 gear = 0; gear < config.gears && gear < DrivingDynamics::kMaxGears; ++gear) {
			std::string key = "fGearRatio" + std::to_string(gear + 1);
			if (!supplied.count(key) || config.gearRatio[gear] <= 0 || (gear && config.gearRatio[gear] >= config.gearRatio[gear - 1]))
				reject(nullptr, key, "active ratios must be explicit, positive and decreasing");
		}
		for (unsigned slot = 0; slot < config.numCompanions && slot < kPassengerCapacity; ++slot) {
			const std::string number = std::to_string(slot + 1);
			auto has = [&](char kind, const std::string& suffix) {
				return supplied.count(std::string(1, kind) + "Passenger" + number + suffix)
					|| (!slot && supplied.count(std::string(1, kind) + "Passenger" + suffix));
			};
			for (unsigned variant = 0; variant < 2; ++variant) {
				const auto& seat = variant ? config.passengerCreatureSeats[slot] : config.passengerSeats[slot];
				const std::string suffix = variant ? "Creature" : "";
				const bool requested = !variant || has('s', suffix + "Skeleton") || has('s', suffix + "IdleID")
					|| has('f', suffix + "FwdOffset") || has('f', suffix + "SideOffset") || has('f', suffix + "ZOffset")
					|| has('f', suffix + "YawOffset") || has('f', suffix + "CapsuleSideOffset");
				if (!requested) continue;
				const std::string prefix = "Passenger" + number + suffix;
				if (!seat.idleLow || !has('s', suffix + "IdleID")) reject(nullptr, "s" + prefix + "IdleID", "enabled passenger requires an explicit qualified idle");
				if (variant && !seat.skeleton[0]) reject(nullptr, "s" + prefix + "Skeleton", "creature alternative requires a skeleton");
				for (const char* axis : {"FwdOffset", "SideOffset", "ZOffset"})
					if (!seat.positionSet || !has('f', suffix + axis)) reject(nullptr, "f" + prefix + axis, "enabled passenger requires all three measured offsets");
				for (unsigned prior = 0; prior < slot; ++prior) {
					const auto& other = config.passengerSeats[prior];
					const float x = seat.fwdOffset - other.fwdOffset, y = seat.sideOffset - other.sideOffset, z = seat.zOffset - other.zOffset;
					if (x * x + y * y + z * z < 1) reject(nullptr, "f" + prefix + "SideOffset", "passenger positions must be distinct");
				}
			}
		}
		if (errors.size() != before) return false;
		base = resolvedBase; output = config;
		return true;
	}
}
