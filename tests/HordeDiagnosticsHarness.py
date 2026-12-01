"""Exercise production horde logging and its central logger with current formats."""

import json
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PRODUCERS = {
    "drivables/HavokPhysics.cpp": {
        "sweep: actor ": 0,
        "sweep: cleared ": 0
    },
    "drivables/VehicleCombat.cpp": {
        "%s %08X (%s) dmg ": 1,
        "combat proxy: actor %08X reason %02X group swap ": 7,
        "car target: ": 7,
        "car stored: actor %08X no current ": 7,
        "car stored: actor %08X record target %08X locA ": 7
    },
    "drivables/PedestrianImpact.cpp": {
        "pedestrian: contact ": 2,
        "pedestrian: catch ": 2,
        "pedestrian: tracking ": 2
    },
    "audio/SoundPlayback.cpp": {
        "sim: oneshot ": 3,
        "sim: vehicle sound": 3
    },
    "audio/StartupTrace.cpp": {
        "audio-start: +%ums gain": 3,
        "audio-start: +%ums acquire": 3,
        "audio-start: +%ums %s key %08X observed": 3,
        "audio-start: +%ums %s key %08X age": 3,
        "audio-start: +%ums context": 3
    },
    "drivables/SpawnRetirement.cpp": {
        "spawn retirement: queued ": 4,
        "spawn retirement: %08X process ": 4,
        "spawn retirement: submitted ": 4
    },
    "Drivables.cpp": {
        "organic hits: ": 1,
        "sim: spd": 5,
        "fsim:": 5
    },
    "drivables/SupportEnergyDiagnostics.cpp": {
        "support wheel energy: ": 5,
        "support energy gain:": 5
    },
    "drivables/RoadsideDestruction.cpp": {
        "prop probe: ": 5
    },
    "camera/FovProbe.cpp": {
        "fov probe [%s] ": 6,
        "fov probe rig: ": 6,
        "fov probe render: ": 6,
        "fov probe offset: ": 6,
        "fov probe animation: %s ": 6,
        "fov probe animation: arms ": 6
    },
    "drivables/WheelGuardDiagnostics.cpp": {
        "wheelguardsample:": 5,
        "%s: session P frame": 5,
        "wheelguardchain:": 5,
        "wheelguardFL:": 5
    },
    "drivables/SupportRide.cpp": {
        "support: %08X %s mask": 5
    },
    "drivables/SupportImpulseDiagnostics.cpp": {
        "support impulse:": 5
    },
    "drivables/BodyDeformation.cpp": {
        "body dent: applied": 5,
        "body dent: %s ref": 5,
        "body dent: %s hit": 5,
        "body dent: limited vertex": 5,
        "body dent: limited triangle": 5,
        "body dent: rejected": 5,
        "body dent: refused": 5,
        "body dent: displacement limit": 5
    },
    "drivables/CarAnim.cpp": {
        "carhandoff: ref": 6,
        "carhandoff: frame": 6
    },
    "drivables/RefDeleteWatch.cpp": {
        "ref delete: %s %08X at %p base": 4,
        "ref delete: %s %08X at %p template": 4,
        "ref delete: cleared retired link": 4
    },
    "drivables/BumperContacts.cpp": {
        "hk contact owner:": 5,
        "hk impact:": 5
    },
    "drivables/MountLineOfSight.cpp": {
        "car sight:": 7
    },
    "audio/FnvImpactBackend.cpp": {
        "impact: %s %s mat": 3,
        "impact: vehicle crash layer": 3,
        "impact: vehicle knock layer": 3
    },
    "audio/VehicleAudioFrame.cpp": {
        "sim: audio rpm": 3
    }
}
allowed = []
retained = set()
for path, prefixes in PRODUCERS.items():
    source = (ROOT / path).read_text()
    formats = {
        "".join(json.loads(part) for part in re.findall(r'"(?:\\.|[^"\\])*"', match))
        for match in re.findall(r'\bLog\(\s*((?:"(?:\\.|[^"\\])*"\s*)+)[,)]', source)
    }
    for prefix, category in prefixes.items():
        matches = [fmt for fmt in formats if fmt.startswith(prefix)]
        assert len(matches) == 1, (path, prefix, matches)
        allowed.append((matches[0], category))
    retained.update(fmt for fmt in formats if not any(fmt.startswith(prefix) for prefix in prefixes))

logger = (ROOT / "main.cpp").read_text()
logger = logger[logger.index("void Log("):logger.index("\nvoid LogRaw(")]
logger_fixture = r'''
#include "drivables/HordeDiagnostics.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <string>
namespace Diagnostics = Drivables::HordeDiagnostics;
static FILE* g_log = nullptr;
static FILE* g_logFile = nullptr;
static unsigned g_logHolds = 0;
'''
logger_tests = r'''
static std::string ReadLog()
{
	long length = ftell(g_log);
	assert(length >= 0 && fseek(g_log, 0, SEEK_SET) == 0);
	std::string text(length, '\0');
	assert(fread(text.data(), 1, text.size(), g_log) == text.size());
	assert(fseek(g_log, 0, SEEK_END) == 0);
	return text;
}

int main()
{
	Diagnostics::SetActive(true);
	Log("sim: oneshot %s vol %.2f", "no-file", 0.5);
	g_log = tmpfile();
	assert(g_log);
	Diagnostics::Update(5);
	assert(ftell(g_log) == 0);
	Log("sim: oneshot %s vol %.2f", "impact", 0.5);
	Log("sweep: cleared %08X ahead at %.0f", 42u, 500.0);
	Log("%s %08X (%s) dmg %.1f speed %.0f launch %.1f m/s %s", "ran over", 42u, "ghoul", 25.0, 500.0, 2.0, "forward");
	Log("spawn retirement: queued %08X ptr %p base %08X world %u fuse %.1f", 42u, (void*)nullptr, 99u, 1u, 1.5);
	Log("spawn retirement: %08X process %p anim %p node %p controller %p phantom %p",
		42u, (void*)nullptr, (void*)nullptr, (void*)nullptr, (void*)nullptr, (void*)nullptr);
	Log("spawn retirement: submitted %08X ptr %p base %08X world %u", 42u, (void*)nullptr, 99u, 1u);
	assert(ftell(g_log) == 0);
	Log("ordinary: value %u", 7u);
	Log("spawn retirement: %08X held, save/load window open", 42u);
	Log("spawn retirement: failed %08X", 43u);
	std::string expected = "ordinary: value 7\nspawn retirement: 0000002A held, save/load window open\nspawn retirement: failed 0000002B\n";
	assert(ReadLog() == expected);
	Diagnostics::Update(4);
	assert(ReadLog() == expected);
	Diagnostics::Update(1);
	expected += "horde diagnostics: suppressed lines sweep 1 runover 1 pedestrian 0 audio 1 retirement 3 physics 0 camera 0 combat 0\n";
	assert(ReadLog() == expected);
	Diagnostics::Update(5);
	assert(ReadLog() == expected);
	Log("sim: oneshot %s vol %.2f", "final", 0.75);
	assert(ReadLog() == expected);
	Diagnostics::Reset();
	expected += "horde diagnostics: suppressed lines sweep 0 runover 0 pedestrian 0 audio 1 retirement 0 physics 0 camera 0 combat 0\n";
	assert(ReadLog() == expected);
	Log("sim: oneshot %s vol %.2f", "inactive", 0.25);
	expected += "sim: oneshot inactive vol 0.25\n";
	assert(ReadLog() == expected);
	Diagnostics::SetActive(true);
	long before = ftell(g_log);
	SELECTED_CALLS
	assert(ftell(g_log) == before);
	Diagnostics::Update(5);
	expected += SELECTED_SUMMARY;
	assert(ReadLog() == expected);
	Diagnostics::Reset();
	assert(ReadLog() == expected);
	fclose(g_log);
	g_log = nullptr;
	puts("horde diagnostics central logger wiring passed");
}
'''

category_names = ["sweep", "runover", "pedestrian", "audio", "retirement", "physics", "camera", "combat"]
counts = [0] * len(category_names)
calls = []
values = {"s": '"trace"', "p": "(void*)nullptr", "d": "1", "c": "65", "i": "1", "u": "1u", "X": "1u", "f": "1.0"}
for fmt, category in allowed:
    conversions = re.findall(r"%(?:[-+0 #]*)(?:\d+)?(?:\.\d+)?([a-zA-Z%])", fmt)
    args = [values[conversion] for conversion in conversions if conversion != "%"]
    calls.append("Log(" + json.dumps(fmt) + (", " + ", ".join(args) if args else "") + ");")
    counts[category] += 1
summary = "horde diagnostics: suppressed lines " + " ".join(f"{name} {count}" for name, count in zip(category_names, counts)) + "\n"
logger_tests = logger_tests.replace("SELECTED_CALLS", "\n\t".join(calls)).replace("SELECTED_SUMMARY", json.dumps(summary))

with tempfile.TemporaryDirectory(prefix="horde-diagnostics-") as temporary:
    temp = Path(temporary)
    fixture = f"static constexpr unsigned kCategories = {max(category for _, category in allowed) + 1};\n"
    fixture += "struct Message { const char* format; unsigned category; };\n"
    fixture += "static constexpr Message kAllowed[] = {\n"
    fixture += "".join("{" + json.dumps(fmt) + ", " + str(category) + "},\n" for fmt, category in allowed)
    fixture += "};\nstatic constexpr const char* kRetained[] = {\n"
    fixture += "".join(json.dumps(fmt) + ",\n" for fmt in sorted(retained)) + "};\n"
    (temp / "HordeDiagnosticFormats.h").write_text(fixture)
    common = [
        os.environ.get("CXX", "g++"), "-std=c++20", "-O1", "-g", "-pthread",
        "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer", "-no-pie", "-I", str(ROOT), "-I", str(temp),
        str(ROOT / "drivables/HordeDiagnostics.cpp"),
    ]
    binary = temp / "horde-diagnostics"
    subprocess.run(common + [
        str(ROOT / "tests/HordeDiagnosticsHarness.cpp"), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
    wiring = temp / "logger.cpp"
    wiring.write_text(logger_fixture + logger + logger_tests)
    binary = temp / "logger"
    subprocess.run(common + [str(wiring), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

print(f"HordeDiagnostics: {len(allowed)} allowed and {len(retained)} retained formats, cadence, concurrent drain and logger wiring passed")
