#include "../drivables/VehicleAddonRegistry.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>

using namespace Drivables;
namespace fs = std::filesystem;

namespace
{
	unsigned checks = 0, failures = 0;
	std::vector<std::string> messages;
	std::map<std::string, unsigned> slots{{"Alpha.esp", 1}, {"Beta.esp", 2}, {"Gamma.esp", 3}, {"FalloutNV.esm", 0}};
	fs::path root;
	std::string sample;

	void Check(bool condition, const char* message)
	{
		++checks;
		if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
	}

	std::string Read(const fs::path& path)
	{
		std::ifstream stream(path);
		if (!stream) throw std::runtime_error("cannot read fixture " + path.string());
		return std::string(std::istreambuf_iterator<char>(stream), {});
	}

	void Write(const fs::path& path, const std::string& value)
	{
		fs::create_directories(path.parent_path());
		std::ofstream stream(path);
		stream << value;
		if (!stream) throw std::runtime_error("cannot write fixture " + path.string());
	}

	void Replace(std::string& text, const std::string& from, const std::string& to)
	{
		const auto at = text.find(from);
		if (at == std::string::npos) throw std::runtime_error("fixture token missing: " + from);
		text.replace(at, from.size(), to);
	}

	void Pack(const std::string& id, const std::string& plugin, const std::string& extra = {},
		const std::string& dependencies = {})
	{
		Write(root / id / "pack.ini", "[Pack]\niFormatVersion=1\nsID=" + id + "\nsName=" + id
			+ "\nsRequiredPlugins=" + plugin + ",FalloutNV.esm\nsDependencies=" + dependencies
			+ "\n[Files]\nsVehicles=vehicles.ini\n");
		std::string vehicle = sample;
		Replace(vehicle, "ExampleRedCar.esp", plugin);
		Write(root / id / "vehicles.ini", vehicle + extra);
	}

	void Feature(const std::string& id, const char* list, const char* file, const std::string& content)
	{
		const auto path = root / id / "pack.ini";
		Write(path, Read(path) + list + "=" + file + "\n");
		Write(root / id / file, content);
	}

	void Driver(const std::string& id)
	{
		auto vehicle = Read(root / id / "vehicles.ini");
		Replace(vehicle, "sDriverIdleID=FalloutNV.esm|003BCB", "sDriverPack=" + id + ":driver");
		Write(root / id / "vehicles.ini", vehicle);
		Feature(id, "sAnimations", "driver.ini", "[DriverPack driver]\nsFolder=example\\driver\\\nsIdlePath=idle.kf\nfIdleSeconds=2\n");
	}

	void Audio(const std::string& id, const std::string& filename = "old.wav")
	{
		Feature(id, "sAudio", "audio.ini", "[AudioProfile engine]\nengine.on.count=1\nengine.on.0=1000|Data\\Sound\\fx\\" + filename + "|1\n[ImpactBank body.generic_rigid]\nsHitFolder=Data\\Sound\\fx\\impact\\\nfGainDb=-3\n");
	}

	UInt32 Resolve(const std::string& spec, const char* type)
	{
		const auto separator = spec.find('|');
		if (separator == std::string::npos) return 0;
		const auto found = slots.find(spec.substr(0, separator));
		if (found == slots.end()) return 0;
		const auto local = std::stoul(spec.substr(separator + 1), nullptr, 16);
		const char* expected = local == 0x1234 || local == 0x1236 ? "CONT" : local == 0x1235 ? "MSTT" : local == 0x3BCB ? "IDLE" : "unknown";
		return !std::strcmp(type, expected) ? (static_cast<UInt32>(found->second) << 24) | local : 0;
	}

	const std::vector<VehicleAddons::Profile>* Load(Config global = Config(), std::vector<UInt32> reserved = {})
	{
		return &VehicleAddons::Load(root.string(), global, Resolve,
			[](const std::string& plugin) { return slots.count(plugin) != 0; }, reserved);
	}

	const VehicleAddons::Profile* Find(const std::vector<VehicleAddons::Profile>& profiles, const std::string& id)
	{
		for (const auto& profile : profiles) if (profile.id == id) return &profile;
		return nullptr;
	}
}

void Log(const char* format, ...)
{
	char text[2048];
	va_list args;
	va_start(args, format);
	std::vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	messages.emplace_back(text);
}

namespace CarAnim
{
	bool IsBuiltinDriverPack(const char* id) { return !std::strcmp(id, "drivables:hotrod"); }
	bool IsBuiltinTransitionPack(const char* id) { return !std::strcmp(id, "drivables:hotrod") || !std::strcmp(id, "drivables:type736"); }
	unsigned BuiltinTransitionClipDoor(const char* id) { return !std::strcmp(id, "drivables:hotrod") ? 1 : 0; }
}

int main(int argc, char** argv)
{
	if (argc != 3) return 2;
	const std::string mode = argv[1];
	root = fs::current_path() / ("registry-" + mode);
	sample = Read(fs::path(argv[2]) / "red-car/Data/config/NewVegasDrivables/addons/example.redcar/vehicles/coupe.ini");
	fs::create_directories(root);
	if (mode == "happy" || mode == "load_order") {
		if (mode == "load_order") { slots["Alpha.esp"] = 8; slots["Beta.esp"] = 4; }
		Pack("alpha", "Alpha.esp", "sAudioProfile=alpha:engine\nsImpactProfile=alpha:body\n"); Driver("alpha"); Audio("alpha");
		Pack("beta", "Beta.esp");
		Config global;
		global.mass = 9999; global.topSpeed = 98765; global.hulkLow = 0xDEAD; global.keyHorn = 99;
		const auto& profiles = *Load(global);
		Check(profiles.size() == 2, "two independent packs publish together");
		const auto* alpha = Find(profiles, "alpha:coupe");
		const auto* beta = Find(profiles, "beta:coupe");
		Check(alpha && beta, "stable namespace IDs survive discovery order");
		if (alpha && beta) {
			Check(alpha->formID == (static_cast<UInt32>(slots["Alpha.esp"]) << 24 | 0x1234), "alpha qualified form follows its load index");
			Check(beta->formID == (static_cast<UInt32>(slots["Beta.esp"]) << 24 | 0x1234), "same local form in beta remains distinct");
			Check(alpha->authored.mass == 950 && alpha->authored.topSpeed == Config().topSpeed, "class defaults cannot inherit another vehicle tune");
			Check(alpha->authored.hulkLow == 0 && alpha->authored.keyHorn == 99, "optional form defaults are isolated and player key policy applies");
			Check(std::string(alpha->authored.driverPack) == "alpha:driver" && beta->authored.driverIdleLow == 0x3BCB, "driver pack and explicit vanilla idle coexist");
		}
		Check(VehicleAddons::ImpactProfiles().size() == 1, "independent impact banks publish");
		Check(VehicleAddons::Features().drivers.size() == 1 && VehicleAddons::AudioProfiles().size() == 1, "typed driver and engine audio publish with owner");
	}
	else if (mode == "optional") {
		const fs::path source = fs::path(argv[2]) / "blue-car/Data/config/NewVegasDrivables/addons/example.bluecar";
		fs::copy(source, root / "example.bluecar", fs::copy_options::recursive);
		slots["ExampleBlueCar.esp"] = 7;
		Config global; global.vehicleDeformation = false;
		const auto& profiles = *Load(global);
		Check(profiles.size() == 1, "authored bonnet sample loads while user disables deformation");
		Check(VehicleAddons::Features().bonnets.size() == 1, "bonnet definition retained despite current user damage policy");
		if (!VehicleAddons::Features().bonnets.empty()) {
			const auto& bonnet = VehicleAddons::Features().bonnets.front();
			Check(bonnet.prop.id == 0x07001235 && bonnet.marker == "ExampleBlueBonnetDebris", "prop resolves through owning plugin and retains debris marker");
		}
	}
	else if (mode == "builtin_doors" || mode == "builtin_doorless") {
		const bool doorless = mode == "builtin_doorless";
		Pack("alpha", "Alpha.esp", std::string("sTransitionPack=drivables:") + (doorless ? "type736" : "hotrod") + "\n");
		auto vehicle = Read(root / "alpha/vehicles.ini");
		Replace(vehicle, "sDriverIdleID=FalloutNV.esm|003BCB", "sDriverPack=drivables:hotrod");
		Write(root / "alpha/vehicles.ini", vehicle);
		const auto& profiles = *Load();
		Check(doorless ? profiles.size() == 1 : profiles.empty(),
			doorless ? "builtin doorless clip remains usable without parts" : "builtin transition requires the door its clip opens");
	} else if (mode == "builtin_one_door") {
		Pack("alpha", "Alpha.esp", "sTransitionPack=drivables:hotrod\nsParts=alpha:body\n");
		auto vehicle = Read(root / "alpha/vehicles.ini");
		Replace(vehicle, "sDriverIdleID=FalloutNV.esm|003BCB", "sDriverPack=drivables:hotrod");
		Write(root / "alpha/vehicles.ini", vehicle);
		Feature("alpha", "sParts", "doors.ini", "[Door left]\nsParts=alpha:body\niSide=0\nsNode=DoorL\nsMarker=DoorLDebris\nsProp=Alpha.esp|001235\nvCenterOffset=0,0,0\nvMinimum=-10,-10,0\nvMaximum=10,10,10\n");
		const auto& profiles = *Load();
		Check(profiles.size() == 1, "a one-door ride borrows a two-door builtin clip through the door the clip opens");
	} else if (mode == "instruments") {
		const std::string parts = "[SteeringWheel wheel]\nsParts=alpha:body\nsNode=Wheel\nfLockDegrees=360\n"
								  "[Gauge speed]\nsParts=alpha:body\nsNode=NeedleSpeed\nsReading=speed\nfMaximum=160\n"
								  "[Gauge fuel]\nsParts=alpha:body\nsNode=FuelBar\nsReading=fuel\nfMaximum=1\nsMotion=slide\nfStart=0\nfSweep=2\n";
		Pack("alpha", "Alpha.esp", "sParts=alpha:body\n");
		Feature("alpha", "sParts", "parts.ini", parts);
		Pack("beta", "Beta.esp");
		Feature("beta", "sParts", "parts.ini", "[SteeringWheel wheel]\nsParts=delta:body\nsNode=Wheel\nfLockDegrees=360\n");
		Pack("gamma", "Gamma.esp", "sParts=gamma:body\n");
		std::string many;
		for (unsigned i = 0; i < 8; ++i)
			many += "[Gauge g" + std::to_string(i) + "]\nsParts=gamma:body\nsNode=Needle" + std::to_string(i) + "\nsReading=rpm\nfMaximum=6000\n";
		Feature("gamma", "sParts", "parts.ini", many);
		const auto& profiles = *Load();
		Check(profiles.size() == 1 && Find(profiles, "alpha:coupe"), "own steering wheel and gauges publish, foreign or over-capacity sets reject their pack");
		const auto& features = VehicleAddons::Features();
		Check(features.steeringWheels.size() == 1 && features.steeringWheels[0].node == "Wheel" && features.steeringWheels[0].lockDegrees == 360, "steering wheel published with owner");
		Check(features.gauges.size() == 2 && features.gauges[1].slide && features.gauges[1].sweep == 2, "gauges published in declaration order");
	} else if (mode == "conflicts") {
		Pack("alpha", "Alpha.esp"); Pack("beta", "Alpha.esp"); Pack("gamma", "Gamma.esp");
		const auto& profiles = *Load();
		Check(profiles.size() == 1 && Find(profiles, "gamma:coupe"), "both conflicting owners quarantined; unrelated pack survives");
	} else if (mode == "dependencies") {
		Pack("alpha", "Alpha.esp", "sDriverPack=alpha:missing\n");
		Pack("beta", "Beta.esp", {}, "alpha"); Pack("gamma", "Gamma.esp");
		const auto& profiles = *Load();
		Check(profiles.size() == 1 && Find(profiles, "gamma:coupe"), "rejected feature owner invalidates dependent pack transitively");
	} else if (mode == "undeclared") {
		Pack("alpha", "Alpha.esp", "sHulkID=Beta.esp|001234\n"); Pack("beta", "Beta.esp");
		const auto& profiles = *Load();
		Check(profiles.size() == 1 && Find(profiles, "beta:coupe"), "loaded but undeclared form plugin rejects only owning pack");
	} else if (mode == "policy") {
		Pack("alpha", "Alpha.esp", "bHoodDamage=1\n"); Pack("beta", "Beta.esp");
		Config global; global.vehicleDeformation = false;
		const auto& profiles = *Load(global);
		Check(profiles.size() == 1 && Find(profiles, "beta:coupe"), "disabling damage cannot mask missing requested bonnet definition");
	} else if (mode == "reserved") {
		Pack("alpha", "Alpha.esp"); Pack("beta", "Beta.esp");
		const auto& profiles = *Load(Config(), {0x01001234});
		Check(profiles.size() == 1 && Find(profiles, "beta:coupe"), "legacy-owned base form cannot be stolen by an add-on");
	} else if (mode == "immutable") {
		Pack("alpha", "Alpha.esp", "sAudioProfile=alpha:engine\nsImpactProfile=alpha:body\n"); Driver("alpha"); Audio("alpha");
		const auto& profiles = *Load();
		Check(profiles.size() == 1 && VehicleAddons::AudioProfiles().size() == 1, "immutable fixture publishes");
		if (!profiles.empty() && !VehicleAddons::AudioProfiles().empty()) {
			const auto* profile = profiles.data();
			const auto* driver = VehicleAddons::Features().drivers.data();
			const auto* audio = VehicleAddons::AudioProfiles().data();
			const auto* soundPath = audio->banks[VehicleAudio::kBank_EngineOn][0].path.c_str();
			auto text = Read(root / "alpha/audio.ini"); Replace(text, "old.wav", "new.wav"); Write(root / "alpha/audio.ini", text);
			const auto previousMessages = messages.size();
			const auto& reloaded = *Load();
			Check(reloaded.data() == profile && VehicleAddons::Features().drivers.data() == driver && VehicleAddons::AudioProfiles().data() == audio, "reload preserves published profile, animation and audio storage");
			Check(audio->banks[VehicleAudio::kBank_EngineOn][0].path.c_str() == soundPath && std::strstr(soundPath, "old.wav"), "active audio paths remain owned and unchanged");
			Check(messages.size() == previousMessages + 1 && messages.back().find("restart") != std::string::npos, "same-size file content edit reports required restart");
			Load(); Check(messages.size() == previousMessages + 1, "unchanged pending edit reports only once");
			fs::remove_all(root / "alpha");
			Check(Load()->data() == profile && Load()->size() == 1, "removing pack cannot invalidate live registry storage");
		}
	} else return 2;
	if (failures) for (const auto& message : messages) std::cerr << message << '\n';
	std::cout << "VehicleAddonRegistry " << mode << ": " << checks - failures << '/' << checks << " checks passed\n";
	fs::remove_all(root);
	return failures ? 1 : 0;
}
