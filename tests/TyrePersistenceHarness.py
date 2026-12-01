"""Verify tyre flat/leak save overlay for active rides and cross-world map clears."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
tyres = (ROOT / "drivables/Tyres.cpp").read_text()
core = (ROOT / "Drivables.cpp").read_text()


def block(source, marker):
    start = source.index(marker)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


save_fn = block(tyres, "void SaveTyres(")
load_fn = block(tyres, "void LoadTyres(")

stub = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
using UInt8 = uint8_t;
using UInt16 = uint16_t;
using UInt32 = uint32_t;
struct NVSESerializationInterface {
	bool (*OpenRecord)(UInt32, UInt32);
	void (*WriteRecord32)(UInt32);
	UInt32 (*ReadRecord32)();
	bool (*ResolveRefID)(UInt32, UInt32*);
};
static std::vector<UInt32> s_words;
static size_t s_cursor = 0;
static UInt32 s_lastType = 0, s_lastVer = 0;
static bool OpenRec(UInt32 t, UInt32 v) { s_words.clear(); s_lastType = t; s_lastVer = v; return true; }
static void Write32(UInt32 v) { s_words.push_back(v); }
static UInt32 Read32() { return s_cursor < s_words.size() ? s_words[s_cursor++] : 0; }
static bool Resolve(UInt32 in, UInt32* out) { *out = in; return in != 0; }
static void Log(const char*, ...) {}
namespace Drivables {
	constexpr UInt32 kMaxAiSessions = 4;
	struct Config { int livingMount = 0; };
	struct VehicleSessionState {
		bool driving = false;
		UInt32 vehRefID = 0;
		Config cfg;
		UInt8 tyrePopped = 0;
		UInt8 tyreLeak = 0;
	};
	static VehicleSessionState s_playerSession;
	static VehicleSessionState s_aiSessions[kMaxAiSessions];
	static std::map<UInt32, UInt8> s_tyreStateMap;
	static std::map<UInt32, UInt8> s_tyreLeakMap;
	namespace OneBody { static UInt32 MigratedHullFor(UInt32) { return 0; } }
'''

tests = r'''
}
int main() {
	using namespace Drivables;
	NVSESerializationInterface ser{OpenRec, Write32, Read32, Resolve};
	//parked vehicle keeps both flat and leak; driven player upgrades leak->flat; driven AI repaired clears stale bits; living mount ignored
	s_tyreStateMap[0x100] = 0x01;
	s_tyreLeakMap[0x100] = 0x04;
	s_tyreStateMap[0x200] = 0x00;
	s_tyreLeakMap[0x200] = 0x02;
	s_tyreStateMap[0x300] = 0x08;
	s_tyreLeakMap[0x300] = 0x01;
	s_tyreStateMap[0x400] = 0x02;

	s_playerSession.driving = true;
	s_playerSession.vehRefID = 0x200;
	s_playerSession.tyrePopped = 0x02; //leak became flat
	s_playerSession.tyreLeak = 0x08;   //new leak on another wheel

	s_aiSessions[0].driving = true;
	s_aiSessions[0].vehRefID = 0x300;
	s_aiSessions[0].tyrePopped = 0;    //repaired mid-ride
	s_aiSessions[0].tyreLeak = 0;

	s_aiSessions[1].driving = true;
	s_aiSessions[1].vehRefID = 0x500;
	s_aiSessions[1].tyrePopped = 0;
	s_aiSessions[1].tyreLeak = 0x04;   //new leak on an AI car

	s_aiSessions[2].driving = true;
	s_aiSessions[2].vehRefID = 0x400;
	s_aiSessions[2].cfg.livingMount = 1; //mounts do not overwrite tyre entries

	SaveTyres(&ser);
	assert(s_lastType == 'DRTY' && s_lastVer == 1);

	s_tyreStateMap.clear();
	s_tyreLeakMap.clear();
	s_cursor = 0;
	LoadTyres(&ser, 1, (unsigned)(s_words.size() * 4));
	assert(s_tyreStateMap[0x100] == 0x01 && s_tyreLeakMap[0x100] == 0x04);
	assert(s_tyreStateMap[0x200] == 0x02 && s_tyreLeakMap[0x200] == 0x08);
	assert(s_tyreStateMap.find(0x300) == s_tyreStateMap.end() && s_tyreLeakMap.find(0x300) == s_tyreLeakMap.end());
	assert(s_tyreStateMap[0x400] == 0x02);
	assert(s_tyreStateMap.find(0x500) == s_tyreStateMap.end() && s_tyreLeakMap[0x500] == 0x04);
	std::puts("PASS tyre persistence: active player/AI overlay, cleared bits, leak map round-trip");
	return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="tyre-persist-") as td:
    cpp = Path(td) / "test.cpp"
    exe = Path(td) / "test"
    cpp.write_text(stub + save_fn + "\n" + load_fn + tests)
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        subprocess.run(["g++", "-std=c++17", "-Wno-multichar", "-no-pie", *flags, str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

stop = block(core, "static void StopDriving(bool placeAtVehicle, bool audioFade,")
assert "s_tyreLeakMap[s_vehRefID] = s_tyreLeak;" in stop
for fn in ("void OnWorldReset(", "void SerLoad(", "void ClearPersist("):
    body = block(core, fn)
    assert "s_tyreStateMap.clear();" in body and "s_tyreLeakMap.clear();" in body, fn
print("PASS tyre persistence wiring: StopDriving, OnWorldReset, SerLoad, ClearPersist")
