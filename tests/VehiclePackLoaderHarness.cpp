#include "../drivables/VehiclePackLoader.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace Drivables::VehiclePacks;

namespace
{
	unsigned checks = 0;

	void Check(bool condition, const char* message)
	{
		++checks;
		if (!condition) throw std::runtime_error(message);
	}

	void Write(const fs::path& file, const std::string& content)
	{
		fs::create_directories(file.parent_path());
		std::ofstream output(file, std::ios::binary);
		output << content;
		if (!output) throw std::runtime_error("fixture write failed");
	}

	std::string Manifest(const std::string& id, const std::string& dependencies = "", const std::string& files = "vehicles.ini")
	{
		return "[Pack]\niFormatVersion=1\nsID=" + id + "\nsRequiredPlugins=" + id + ".esp\nsDependencies=" + dependencies + "\n[Files]\nsVehicles=" + files + "\n";
	}

	void PackFixture(const fs::path& root, const std::string& folder, const std::string& id, const std::string& dependencies = "")
	{
		Write(root / folder / "pack.ini", Manifest(id, dependencies));
		Write(root / folder / "vehicles.ini", "[Vehicle coupe]\nsForm=" + id + ".esp|001234\nfMass=1200\n");
	}

	bool Has(const Result& result, const std::string& message)
	{
		for (const auto& diagnostic : result.diagnostics)
			if (diagnostic.message.find(message) != std::string::npos) return true;
		return false;
	}

	void Run(const fs::path& root)
	{
		Check(Load((root / "absent").string()).packs.empty(), "absent root is empty");
		const auto two = root / "two";
		PackFixture(two, "first", "alpha.cars");
		PackFixture(two, "second", "beta.cars");
		auto result = Load(two.string());
		Check(result.packs.size() == 2 && result.diagnostics.empty(), "two independent packs sharing local forms load");
		Check(result.packs[0].vehicles[0].id == "alpha.cars:coupe", "vehicle receives stable qualified ID");
		Check(result.packs[0].vehicles[0].fields[0].line == 2, "source line survives parsing");
		Check(result.packs[0].vehicles[0].fields[0].source == (two / "first/vehicles.ini").generic_string(), "field source survives parsing");
		Check(result.fingerprint == Load(two.string()).fingerprint, "fingerprint deterministic");
		const auto fingerprint = result.fingerprint;
		Write(two / "first/vehicles.ini", "[Vehicle coupe]\nsForm=alpha.cars.esp|001234\nfMass=1500\n");
		Check(fingerprint != Load(two.string()).fingerprint, "same-size source edit changes fingerprint");

		const auto duplicate = root / "duplicate";
		PackFixture(duplicate, "a", "duplicate");
		PackFixture(duplicate, "z", "duplicate");
		PackFixture(duplicate, "dependent", "dependent", "duplicate");
		PackFixture(duplicate, "unrelated", "unrelated");
		result = Load(duplicate.string());
		Check(result.packs.size() == 1 && result.packs[0].id == "unrelated", "duplicate owners and dependants quarantined");
		Check(Has(result, "duplicate pack ID"), "duplicate diagnostic");
		fs::rename(duplicate / "a", duplicate / "zz");
		result = Load(duplicate.string());
		Check(result.packs.size() == 1 && result.packs[0].id == "unrelated", "discovery order does not choose duplicate winner");

		const auto graph = root / "graph";
		PackFixture(graph, "a", "a", "b");
		PackFixture(graph, "b", "b", "c");
		PackFixture(graph, "c", "c", "a");
		PackFixture(graph, "d", "d", "b");
		PackFixture(graph, "e", "e", "missing");
		PackFixture(graph, "ok", "ok");
		PackFixture(graph, "also", "also", "ok");
		result = Load(graph.string());
		Check(result.packs.size() == 2, "cycle, transitive dependants and missing dependencies rejected");
		Check(Has(result, "cyclic dependency"), "dependency diagnostic");
		bool dependencyLine = false;
		for (const auto& diagnostic : result.diagnostics)
			if (diagnostic.key == "sDependencies" && diagnostic.line == 5) dependencyLine = true;
		Check(dependencyLine, "dependency diagnostic retains manifest line");

		const auto malformed = root / "malformed";
		PackFixture(malformed, "ok", "ok");
		PackFixture(malformed, "duplicatekey", "duplicatekey");
		Write(malformed / "duplicatekey/vehicles.ini", "[Vehicle coupe]\nsForm=a.esp|000001\nSFORM=a.esp|000002\n");
		PackFixture(malformed, "duplicatesection", "duplicatesection");
		Write(malformed / "duplicatesection/vehicles.ini", "[Vehicle coupe]\nsForm=a.esp|000001\n[Vehicle coupe]\nsForm=a.esp|000002\n");
		PackFixture(malformed, "duplicatevehicle", "duplicatevehicle");
		Write(malformed / "duplicatevehicle/pack.ini", Manifest("duplicatevehicle", "", "vehicles.ini,second.ini"));
		Write(malformed / "duplicatevehicle/second.ini", "[Vehicle coupe]\nsForm=b.esp|000001\n");
		PackFixture(malformed, "version", "version");
		Write(malformed / "version/pack.ini", "[Pack]\niFormatVersion=2\nsID=version\n");
		PackFixture(malformed, "missingfile", "missingfile");
		fs::remove(malformed / "missingfile/vehicles.ini");
		PackFixture(malformed, "longid", "longid");
		Write(malformed / "longid/vehicles.ini", "[Vehicle " + std::string(kMaxIDBytes, 'a') + "]\nsForm=a.esp|000001\n");
		PackFixture(malformed, "syntax", "syntax");
		Write(malformed / "syntax/vehicles.ini", "sForm=a.esp|000001\n[broken\n");
		PackFixture(malformed, "unknown", "unknown");
		Write(malformed / "unknown/pack.ini", Manifest("unknown") + "sVehiclesTypo=other.ini\n");
		result = Load(malformed.string());
		Check(result.packs.size() == 1 && result.packs[0].id == "ok", "malformed packs isolated");
		Check(Has(result, "duplicate key") && Has(result, "duplicate section") && Has(result, "duplicate vehicle ID"), "all duplicate shapes detected");
		Check(Has(result, "supported iFormatVersion") && Has(result, "cannot read") && Has(result, "95 bytes"), "version missing file and overlength diagnostics");
		bool lineFound = false;
		for (const auto& diagnostic : result.diagnostics)
			if (diagnostic.key == "SFORM" && diagnostic.line == 3) lineFound = true;
		Check(lineFound, "duplicate error points to actual key and line");

		const auto paths = root / "paths";
		const std::string badPaths[] = { "../outside.ini", "/tmp/outside.ini", "C:\\outside.ini", "nested/../../outside.ini", "..\\outside.ini" };
		for (unsigned i = 0; i < 5; ++i) {
			const std::string id = "bad" + std::to_string(i);
			Write(paths / id / "pack.ini", Manifest(id, "", badPaths[i]));
		}
		Write(paths / "outside.ini", "[Vehicle coupe]\nsForm=a.esp|000001\n");
		PackFixture(paths, "symlink", "symlink");
		fs::remove(paths / "symlink/vehicles.ini");
		std::error_code ec;
		fs::create_symlink(paths / "outside.ini", paths / "symlink/vehicles.ini", ec);
		result = Load(paths.string());
		Check(result.packs.empty(), "traversal absolute drive and escaping symlink paths rejected");
		Check(Has(result, "relative path"), "unsafe path diagnostic");
		if (!ec) {
			fs::create_directories(paths / "manifestlink");
			fs::create_symlink(paths / "outside.ini", paths / "manifestlink/pack.ini");
			Check(Has(Load(paths.string()), "manifest must stay"), "manifest symlink cannot escape pack");
		}

		const auto many = root / "many";
		PackFixture(many, "fleet", "fleet");
		std::string vehicles;
		for (unsigned i = 0; i < 80; ++i)
			vehicles += "[Vehicle car" + std::to_string(i) + "]\nsForm=Fleet.esp|" + std::to_string(i) + "\n";
		Write(many / "fleet/vehicles.ini", vehicles);
		result = Load(many.string());
		Check(result.packs.size() == 1 && result.packs[0].vehicles.size() == 80, "more than 32 vehicles preserved");

		const auto features = root / "features";
		PackFixture(features, "car", "car");
		Write(features / "car/pack.ini", "[Pack]\niFormatVersion=1\nsID=car\nsMinimumVersion=release-x\nsName=Car\n[Files]\nsVehicles=vehicles.ini\nsAudio=audio.ini\nsAnimations=animation.ini\nsParts=parts.ini\n");
		Write(features / "car/audio.ini", "[Audio engine]\nsBank=Sound/fx/car.wav\n");
		Write(features / "car/animation.ini", "[Driver seated]\nsPath=car/driver.kf\n");
		Write(features / "car/parts.ini", "[Door left]\nsNode=DoorLeft\n");
		result = Load(features.string());
		Check(result.packs.size() == 1, "optional feature manifests load");
		Check(result.packs[0].minimumVersion == "release-x" && result.packs[0].name == "Car", "release and display metadata preserved");
		Check(result.packs[0].audio[0].section == "Audio engine" && result.packs[0].parts[0].line == 2, "feature source locations preserved");
		Check(result.packs[0].animations[0].value == "car/driver.kf", "feature content preserved");

		const auto bounds = root / "bounds";
		PackFixture(bounds, "large", "large");
		Write(bounds / "large/vehicles.ini", std::string(kMaxFileBytes + 1, 'x'));
		Check(Has(Load(bounds.string()), "byte limit"), "file size bound rejects visibly");
		Write(bounds / "large/vehicles.ini", std::string("[Vehicle coupe]\nsForm=a.esp|000001\n") + std::string(1, '\0'));
		Check(Has(Load(bounds.string()), "NUL byte"), "binary data rejected");
		std::string files;
		for (unsigned i = 0; i < kMaxFilesPerPack; ++i) {
			if (i) files += ',';
			files += "file" + std::to_string(i) + ".ini";
		}
		Write(bounds / "large/pack.ini", Manifest("large", "", files));
		Check(Has(Load(bounds.string()), "file count"), "file count bound rejects visibly");
		Write(bounds / "large/pack.ini", Manifest(std::string(kMaxIDBytes + 1, 'a')));
		Check(Has(Load(bounds.string()), "invalid or reserved pack ID"), "pack IDs never truncated");
		for (const char* reserved : {"drivables", "legacy.example"}) {
			const auto reservedRoot = root / reserved;
			PackFixture(reservedRoot, reserved, reserved);
			Check(Has(Load(reservedRoot.string()), "invalid or reserved pack ID"), "builtin and legacy settings namespaces reserved");
		}
		const auto packBound = root / "packbound";
		for (unsigned i = 0; i <= kMaxPacks; ++i)
			Write(packBound / std::to_string(i) / "pack.ini", Manifest("p" + std::to_string(i)));
		result = Load(packBound.string());
		Check(result.packs.empty() && Has(result, "pack count"), "pack count overflow cannot silently pick winners");
		Check(!result.fingerprint.empty(), "discovery failure differs from empty registry fingerprint");
	}
}

int main()
{
	const auto root = fs::temp_directory_path() / ("drivables-pack-harness-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	try {
		Run(root);
		fs::remove_all(root);
		std::cout << "VehiclePackLoader: " << checks << " checks passed\n";
		return 0;
	} catch (const std::exception& error) {
		fs::remove_all(root);
		std::cerr << "VehiclePackLoader: " << error.what() << '\n';
		return 1;
	}
}
