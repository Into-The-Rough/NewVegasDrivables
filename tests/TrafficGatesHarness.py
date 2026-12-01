"""Exercise the traffic start gate: it holds the Mojave opening, other traffic worldspaces spawn at once."""
from pathlib import Path
import configparser
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
gates = (ROOT / "drivables/TrafficGates.cpp").read_text()
held = gates[gates.index("static bool StartHeld("):gates.index("bool DespawnHeld(")]
mojave = re.search(r"constexpr UInt32 kMojave = (0x[0-9A-Fa-f]+);", gates).group(1)
declaration = re.search(r"bool SpawnHeld\([^;]*\);", (ROOT / "drivables/TrafficGates.h").read_text()).group(0)

stub = r'''
#include <cassert>
#include <cstring>
using UInt32 = unsigned;
struct TESWorldSpace { UInt32 refID; };
struct TESObjectCELL { bool interior; TESWorldSpace* worldSpace; bool IsInterior() const { return interior; } };
struct PlayerCharacter {
	TESObjectCELL* parentCell = nullptr;
	static PlayerCharacter* GetSingleton() { static PlayerCharacter pc; return &pc; }
};
struct VATSCameraData { UInt32 mode = 0; static VATSCameraData* Get() { static VATSCameraData v; return &v; } };
constexpr UInt32 kMojave = ''' + mojave + r''';
static bool s_unlocked = false, s_sleeping = false;
constexpr const char* kArrival = "arrival";
static float s_grace = 0;
''' + declaration + "\n"
exercise = r'''
static float s_left = -1;

static const char* Why()
{
	const char* why = "unset";
	s_left = -1;
	bool result = SpawnHeld(&why, &s_left);
	assert(result == (why != nullptr));
	assert(SpawnHeld(nullptr) == result);
	//only the arrival hold names a known end, the director waits exactly that long once
	assert(why == kArrival ? s_left == s_grace : s_left == 0);
	return why;
}

static bool Is(const char* why, const char* expected)
{
	return expected ? why && !strcmp(why, expected) : !why;
}

int main()
{
	TESWorldSpace mojave{kMojave}, capital{0x0607EA1F};
	TESObjectCELL mojaveOut{false, &mojave}, capitalOut{false, &capital}, inside{true, nullptr};
	PlayerCharacter* pc = PlayerCharacter::GetSingleton();
	pc->parentCell = nullptr;
	assert(Is(Why(), "start gate"));
	pc->parentCell = &inside;
	assert(Is(Why(), "start gate"));
	pc->parentCell = &mojaveOut;
	assert(Is(Why(), "start gate"));
	pc->parentCell = &capitalOut;
	assert(Is(Why(), nullptr));
	s_grace = 30;
	assert(Is(Why(), "arrival") && s_left == 30);
	s_grace = 0.25f;
	assert(Is(Why(), "arrival") && s_left == 0.25f);
	s_grace = 30;
	//adoption: only squads that appear as the player arrives skip the arrival grace
	assert(AdoptionHeld(false) && !AdoptionHeld(true));
	s_sleeping = true;
	assert(AdoptionHeld(true) && AdoptionHeld(false));
	s_sleeping = false;
	VATSCameraData::Get()->mode = 1;
	assert(AdoptionHeld(true));
	VATSCameraData::Get()->mode = 0;
	pc->parentCell = &mojaveOut;
	assert(AdoptionHeld(true));
	pc->parentCell = &capitalOut;
	s_grace = 0;
	s_sleeping = true;
	assert(Is(Why(), "sleeping"));
	s_sleeping = false;
	VATSCameraData::Get()->mode = 1;
	assert(Is(Why(), "vats"));
	VATSCameraData::Get()->mode = 0;
	s_unlocked = true;
	pc->parentCell = &mojaveOut;
	assert(Is(Why(), nullptr));
	assert(!AdoptionHeld(false) && !AdoptionHeld(true));
	return 0;
}
'''
with tempfile.TemporaryDirectory(prefix="drivables-gates-") as directory:
    work = Path(directory)
    cpp = work / "gates.cpp"
    cpp.write_text(stub + held + exercise)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined", str(cpp), "-o", str(work / "gates")], check=True)
    subprocess.run([str(work / "gates")], check=True)

ini = configparser.ConfigParser(strict=False, interpolation=None, comment_prefixes=(";",), inline_comment_prefixes=None)
ini.optionxform = str
ini.read(ROOT / "config/DrivablesTraffic.ini", encoding="utf-8")
worlds = [w.strip() for w in ini["Traffic"]["sWorldspaces"].split(",")]
assert "WastelandNV" in worlds and "Wasteland" in worlds, worlds
traffic = (ROOT / "drivables/Traffic.cpp").read_text()
default = re.search(r'GetPrivateProfileStringA\("Traffic", "sWorldspaces", "([^"]*)"', traffic).group(1)
assert [w.strip() for w in default.split(",")] == worlds, "the code default must match the shipped list"
for key in ("bDebugSpawners", "bDebugCensus"):
    assert ini["Traffic"][key].strip() == "0", f"{key} ships off, a fresh install keeps the corner and the log quiet"
    assert re.search(r'GetPrivateProfileIntA\("Traffic", "' + key + r'", 0, path\)', traffic), f"{key} defaults off in code"
print("PASS traffic gates: the start latch holds the Mojave and interiors only, the Capital Wasteland spawns at once, squads that arrive with the player skip only the arrival grace, the arrival hold names its remaining grace, the shipped and default worldspace lists match, debug notices and census ship off")
