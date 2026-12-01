"""Exercise fleet cue selection, reentrant playback and serialized two-beep timing."""
import configparser
import json
from pathlib import Path
import re
import subprocess

import numpy as np
from scipy.io import wavfile

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "build/boarding_delivery_fix_20261002/delivery-harness"
WORK.mkdir(parents=True, exist_ok=True)
config = configparser.ConfigParser(strict=False)
config.read(ROOT / "config/NewVegasDrivables.ini")
expected = {
    1: "buggy", 2: "hotrod", 3: "bicycle", 4: "motorcycle", 6: "skateboard",
    7: "rustycar", 8: "bicycle", 9: "buggy736", 10: "corvega", 11: "truck",
    12: "wheelchair", 13: "highwayman", 14: "rustycar", 15: "golfcart", 16: "rustycar",
    17: "hopper", 18: "pogo", 19: "motorcycle", 20: "rotor",
    **{n: "horse" for n in range(21, 33)}, 33: "motorcycle", 34: "hotrod",
    35: "hovercraft", 36: "plane", 37: "b29", 39: "pershing", 40: "alien",
}
fields = {"sSndHorn": "sndHorn", "sSndHornLoop": "sndHornLoop", "sAudioProfile": "audioProfile",
    "sSndIgnition": "sndIgnition", "sSndJump": "sndJump", "bLivingMount": "livingMount",
    "bFixedWing": "fixedWing", "bRotorcraftPresentation": "rotorcraftPresentation",
    "bHoverBike": "hoverBike", "bHoverRigidFlight": "hoverRigidFlight", "bHopper": "hopper",
    "bHumanPowered": "humanPowered", "bBicycle": "bicycle", "bMotorcycle": "motorcycle"}
cases = []
for number, cue in expected.items():
    section = config[f"Vehicle{number}"]
    assignments = []
    for key, field in fields.items():
        if key not in section:
            continue
        value = section[key]
        assignments.append(f'std::strcpy(p.{field}, {json.dumps(value)});' if key.startswith("s")
            else f'p.{field} = {int(value)};')
    wanted = "Data\\Sound\\fx\\drivables\\delivery\\" + cue + ".wav"
    cases.append('{ Drivables::Config p; ' + " ".join(assignments)
        + f' assert(!std::strcmp(Drivables::DeliveryCue::Select(p), {json.dumps(wanted)})); }}')

source = "\n".join(line for line in (ROOT / "audio/DeliveryCue.cpp").read_text().splitlines()
    if not line.startswith("#include"))
harness = r'''
#include <cassert>
#include <cstring>
#include <strings.h>
#include "drivables/Config.h"
#include "audio/SoundPlayback.h"
#include "audio/DeliveryCue.h"
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
struct NiVector3 { float x,y,z; };
static void Log(const char*, ...) {}
static unsigned calls = 0;
namespace Drivables::SoundPlayback {
void PlayOneShotVol(const Source& source, const char* path, float volume, const NiVector3* at) {
    assert(source.bankGain == 1 && source.loadGain == 1 && !source.playerBank);
    assert(!source.driving && !source.passive && source.ai && volume == 1);
    unsigned owner = source.vehicleID; NiVector3 point = *at;
    ++calls;
    if (calls == 1) {
        assert(owner == 123 && point.x == 10);
        Drivables::DeliveryCue::Play(path, 456, NiVector3{40,50,60});
        assert(source.vehicleID == owner && at->x == point.x && at->y == point.y);
    } else assert(owner == 456 && point.x == 40);
}
}
'''
harness += source + "\nint main() {\n" + "\n".join(cases) + r'''
    Drivables::Config p;
    const char* cue = Drivables::DeliveryCue::Select(p);
    std::strcpy(p.sndHorn, "changed during delivery");
    Drivables::DeliveryCue::Play(cue, 123, NiVector3{10,20,30});
    assert(calls == 2);
}
'''
(WORK / "test.cpp").write_text(harness)
subprocess.run(["g++", "-std=c++17", "-I", str(ROOT), str(WORK / "test.cpp"),
    "-o", str(WORK / "test")], check=True)
subprocess.run([str(WORK / "test")], check=True)

sounds = ROOT / "mod/sound/fx/drivables/delivery"
cue_source = (ROOT / "audio/DeliveryCue.cpp").read_text()
referenced = set(re.findall(r'delivery\\\\(\w+)\.wav', cue_source))
horns = re.findall(r'"(\w+)"', cue_source[cue_source.index("kHornFolders[]"):cue_source.index("kHornCues[]")])
assert {path.stem for path in sounds.glob("*.wav")} == referenced and set(horns) <= referenced
for path in sounds.glob("*.wav"):
    rate, pcm = wavfile.read(path)
    assert rate == 44100 and pcm.ndim == 1 and pcm.dtype == np.int16, path
    assert .5 < len(pcm) / rate < 3.3 and 0 < np.max(np.abs(pcm.astype(float))) <= 27853, path
    if path.stem in horns:
        pulse = .35 if path.stem in ("bicycle", "pershing") else .20
        start = int(.12 * rate); count = int(pulse * rate); gap = int(.14 * rate)
        a = pcm[start:start+count]; b = pcm[start+count+gap:start+2*count+gap]
        assert np.array_equal(a, b) and np.max(np.abs(a.astype(float))) > 100, path
        assert not np.any(pcm[start+count:start+count+gap]), path
print(f"PASS {len(expected)} fleet selections, reentrant value-only playback and {len(referenced)} serialized cues, {len(horns)} horn pulses")
