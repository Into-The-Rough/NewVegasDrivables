"""Run the production driver-seat resolver with original, prize and foreign bases."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/RiderAnim.cpp').read_text()
start = source.index('\tbool ResolveDriverBodySeat(')
end = source.index('\tvoid HolsterCarDriverWeapon(', start)
constants = '\n'.join(re.findall(r'constexpr UInt32 k\w*BaseLow = [^;]+;', source))
fixture = r'''
#include "drivables/Config.h"
#include "dynamics/VehiclePresentation.h"
#include "dynamics/WheelchairPose.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#define __thiscall
using Drivables::Config;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct NiMatrix33 { float cr[3][3]; };
struct Form { UInt32 refID; };
struct TESObjectREFR { UInt32 refID; Form* baseForm; };
Config s_cfg, custom;
Config* ProfileForForm(UInt32 id) { return id == 0x4224BA75 ? &custom : nullptr; }
UInt32 BuiltinVehicleLow(UInt32 form) { return (form >> 24) == 1 ? form & 0xFFFFFF : 0; }
namespace OneBody {
 bool IsHull(UInt32) { return false; }
 UInt32 ProfileFormForHull(UInt32) { return 0; }
}
void UnusedRotation(NiMatrix33*, float) { assert(false); }
const auto kAddr_MakeZRotation = reinterpret_cast<uintptr_t>(&UnusedRotation);
'''
checks = r'''
int main() {
 NiVector3 original, prize;
 Form rusty{0x01000B03}, charged{0x0124BA75}, foreign{0x4224BA75};
 TESObjectREFR first{1, &rusty}, second{2, &charged}, other{3, &foreign};
 assert(ResolveDriverBodySeat(&first, original) && ResolveDriverBodySeat(&second, prize));
 assert(original.x == 0 && original.y == 38 && original.z == 10);
 assert(prize.x == original.x && prize.y == original.y && prize.z == original.z);
 assert(!ResolveDriverBodySeat(&other, prize));
 custom.driverSeatSet = true;
 custom.driverSeatFwd = 3; custom.driverSeatSide = 4; custom.driverSeatZ = 5;
 assert(ResolveDriverBodySeat(&other, prize) && prize.x == 3 && prize.y == 4 && prize.z == 5);
 assert(!ResolveDriverBodySeat(nullptr, prize));
 assert(charged.refID == 0x0124BA75);
 puts("Highwayman seat: original cabin fit, distinct prize identity, foreign form exclusion and authored overrides passed");
}
'''
with tempfile.TemporaryDirectory(prefix='highwayman-seat-') as temporary:
    path = Path(temporary) / 'seat.cpp'
    path.write_text(fixture + constants + '\n' + source[start:end] + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        executable = Path(temporary) / 'seat'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(path), '-o', str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
