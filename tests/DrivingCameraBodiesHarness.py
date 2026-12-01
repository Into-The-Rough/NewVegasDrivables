"""Check the production camera passes Havok bodies across the wrapper boundary."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def function(source, marker):
    start = source.index(marker)
    brace = source.index('{', start)
    depth = 1
    for end in range(brace + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1]
    raise AssertionError(marker)


camera = (ROOT / 'drivables/DriveCamera.cpp').read_text()
physics = (ROOT / 'drivables/HavokPhysics.cpp').read_text()
start = camera.index('const hkpWorldObject* own[2]')
end = camera.index('DrivingCameraClearance::Apply(', start)
source = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
using UInt8 = uint8_t;
using UInt32 = uint32_t;
struct hkpWorldObject { unsigned collisionType = 1; };
struct bhkWorldObject { hkpWorldObject* refObject; };
struct bhkNiCollisionObject { bhkWorldObject* worldObj; };
struct NiAVObject { bhkNiCollisionObject* m_collisionObject; };
struct TESForm {
 bool reference = true;
 bool GetIsReference() const { return reference; }
};
struct TESObjectREFR : TESForm {
 NiAVObject* root = nullptr;
 NiAVObject* GetRefNiNode() const { return root; }
};
static TESObjectREFR refs[3];
static unsigned lookups;
TESForm* LookupForm(unsigned id) { ++lookups; return id < 3 ? &refs[id] : nullptr; }
UInt8* HkResolveBodyByID(UInt32, UInt8**, NiAVObject**, TESObjectREFR** = nullptr);
static struct { unsigned vehRefID = 1; } s_playerSession;
namespace PlaneGearCollision {
 static unsigned proxy = 2;
 unsigned ProxyID(unsigned id) { assert(id == s_playerSession.vehRefID); return proxy; }
}
'''
source += function(physics, '\tUInt8* HkResolveBody(') + '\n'
source += function(physics, '\tUInt8* HkResolveBodyByID(') + '\n'
source += 'void CameraBodies(const hkpWorldObject* hull, const hkpWorldObject* gear) {\n'
source += camera[start:end]
source += r'''
 unsigned expected = 0;
 if (hull) assert(own[expected++] == hull);
 if (gear) assert(own[expected++] == gear);
 assert(ownCount == expected);
 assert(lookups <= 2);
 lookups = 0;
}
int main() {
 hkpWorldObject bodies[2];
 bhkWorldObject wrappers[] = {{&bodies[0]}, {&bodies[1]}};
 bhkNiCollisionObject collisions[] = {{&wrappers[0]}, {&wrappers[1]}};
 NiAVObject roots[] = {{&collisions[0]}, {&collisions[1]}};
 for (unsigned mask = 0; mask < 4; ++mask) {
  refs[1].root = mask & 1 ? &roots[0] : nullptr;
  refs[2].root = mask & 2 ? &roots[1] : nullptr;
  CameraBodies(mask & 1 ? &bodies[0] : nullptr, mask & 2 ? &bodies[1] : nullptr);
 }
 for (unsigned side : {0u, 1u}) {
  roots[side].m_collisionObject = nullptr;
  CameraBodies(side ? &bodies[0] : nullptr, side ? nullptr : &bodies[1]);
  roots[side].m_collisionObject = &collisions[side];
  collisions[side].worldObj = nullptr;
  CameraBodies(side ? &bodies[0] : nullptr, side ? nullptr : &bodies[1]);
  collisions[side].worldObj = &wrappers[side];
  wrappers[side].refObject = nullptr;
  CameraBodies(side ? &bodies[0] : nullptr, side ? nullptr : &bodies[1]);
  wrappers[side].refObject = &bodies[side];
  bodies[side].collisionType = 2;
  CameraBodies(side ? &bodies[0] : nullptr, side ? nullptr : &bodies[1]);
  bodies[side].collisionType = 1;
  refs[side + 1].reference = false;
  CameraBodies(side ? &bodies[0] : nullptr, side ? nullptr : &bodies[1]);
  refs[side + 1].reference = true;
 }
 PlaneGearCollision::proxy = 0;
 CameraBodies(&bodies[0], nullptr);
 PlaneGearCollision::proxy = 99;
 CameraBodies(&bodies[0], nullptr);
 s_playerSession.vehRefID = 99;
 CameraBodies(nullptr, nullptr);
 puts("PASS production camera bodies: underlying Havok objects, hull/gear, missing 3D and invalid references");
}
'''
with tempfile.TemporaryDirectory(prefix='camera-bodies-') as directory:
    cpp = Path(directory) / 'camera.cpp'
    cpp.write_text(source)
    for label, flags in [('release', ['-O2']),
                         ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-pie', '-no-pie'])]:
        exe = Path(directory) / label
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags,
                        str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
