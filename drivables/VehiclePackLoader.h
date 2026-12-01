#pragma once

#include <string>
#include <vector>

namespace Drivables::VehiclePacks
{
	struct Field
	{
		std::string source, section, key, value;
		unsigned line = 0;
	};

	struct Vehicle
	{
		std::string id, source;
		std::vector<Field> fields;
	};

	struct Pack
	{
		std::string id, source;
		std::vector<std::string> requiredPlugins, dependencies;
		std::vector<Vehicle> vehicles;
		std::vector<Field> animations, audio, parts;
		std::string minimumVersion, name;
		std::vector<Field> fields;
	};

	struct Diagnostic
	{
		std::string source, section, key, message;
		unsigned line = 0;
	};

	struct Result
	{
		std::vector<Pack> packs;
		std::vector<Diagnostic> diagnostics;
		std::string fingerprint;
	};

	inline constexpr unsigned kMaxIDBytes = 95;
	inline constexpr unsigned kMaxPacks = 256;
	inline constexpr unsigned kMaxFilesPerPack = 128;
	inline constexpr unsigned kMaxFileBytes = 1024 * 1024;
	inline constexpr unsigned kMaxPackBytes = 8 * 1024 * 1024;
	inline constexpr unsigned kMaxTotalBytes = 64 * 1024 * 1024;
	inline constexpr unsigned kMaxVehicles = 4096;

	Result Load(const std::string& addonsRoot);
}
