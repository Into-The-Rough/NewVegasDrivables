"""Replay parking offsets through production code using shipped bike transforms."""
from pathlib import Path
import math
import re
import subprocess
import tempfile

import numpy as np
from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/OneBody.cpp').read_text()
start = source.index('void ResetBaseRest(')
end = source.index('{', start) + 1
depth = 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
reset = source[start:end]
start = source.index('void RequestParkedDatum(')
reset += source[start:source.index('void ReleaseParked(', start)]


def matrix(node):
    return np.array(node.rotation.as_list()).T


def literal(values):
    return '{' + ','.join(repr(float(v)) + 'f' for v in np.asarray(values).flat) + '}'


fixtures = []
#retain the authored-rotation contract after the shipped control frames become neutral
fixtures.append('{"authored quarter-turn", {0,1,0,-1,0,0,0,0,1}, '
                '{0,-1,0,1,0,0,0,0,1}, {1,0,0}, {1,0,0}}')
for name in ('scrambler', 'shuriken', 'motorcycle', 'bicycle'):
    path = ROOT / f'mod/meshes/drivables/{name}/{name}_onebody.nif'
    data = NifFormat.Data()
    with path.open('rb') as stream:
        data.read(stream)
    nodes, rotations, positions = {}, {}, {}

    def visit(node, rotation, position, scale):
        if not isinstance(node, NifFormat.NiAVObject):
            return
        key = node.name.decode()
        local = matrix(node)
        at = np.array(node.translation.as_list())
        nodes[key] = node
        rotations[key] = rotation @ local
        positions[key] = position + scale * (rotation @ at)
        for child in getattr(node, 'children', []):
            if child:
                visit(child, rotations[key], positions[key], scale * node.scale)

    for root in data.roots:
        visit(root, np.eye(3), np.zeros(3), 1)
    base = nodes['Base']
    assert base.controller is None and base.collision_object is None, name
    base_rotation = matrix(base)
    parent = rotations['Base'] @ base_rotation.T
    forward = positions['WheelFL'] - positions['WheelRL']
    forward /= np.linalg.norm(forward)
    local_forward = rotations['Base'].T @ forward
    identity_forward = parent @ local_forward
    error = math.degrees(math.acos(np.clip(np.dot(forward, identity_forward), -1, 1)))
    print(f'{name}: replacing Base rotation with identity turns wheel axis {error:.3f} degrees', flush=True)
    fixtures.append('{' + ','.join((f'"{name}"', literal(base_rotation), literal(parent),
                                   literal(local_forward), literal(forward))) + '}')

prefix = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstddef>
#define __cdecl
#define __thiscall
#include <unordered_map>
using UInt32 = unsigned;
struct State { bool datumPending = false; float datumRetryWait = 0; };
std::unordered_map<unsigned, State> s_hulls;
using UInt8 = unsigned char;
struct NiMatrix33 { float m[9]; };
struct Vector { float x, y, z; };
struct Transform { NiMatrix33 rotate; Vector translate; float scale; };
struct NiAVObject { unsigned char pad[0x34]; Transform m_transformLocal; };
static_assert(offsetof(NiAVObject, m_transformLocal) == 0x34);
static_assert(offsetof(Transform, translate) == 0x24);
struct TESObjectREFR { unsigned refID; } ref{0xFF00223A};
NiAVObject base{};
bool hasRoot = true, hasBase = true;
unsigned updates = 0, logs = 0;
UInt8* GetVehicleNode(TESObjectREFR* r) { return r && hasRoot ? (UInt8*)&base : nullptr; }
UInt8* Lookup(UInt8* root, const char* name) { assert(root && !strcmp(name, "Base")); return hasBase ? (UInt8*)&base : nullptr; }
void MakeZ(NiMatrix33* m, float angle) { assert(angle == 0); *m = {{1,0,0,0,1,0,0,0,1}}; }
auto kAddr_GetObjectByName = Lookup;
auto kAddr_MakeZRotation = MakeZ;
void Log(const char*, ...) { ++logs; }
void UpdateSceneObject(UInt8* n) { assert(n == (UInt8*)&base); ++updates; }
'''
checks = r'''
struct Fixture { const char* name; NiMatrix33 rotation, parent; float local[3], forward[3]; };
Fixture fixtures[] = {FIXTURES};
void Multiply(const NiMatrix33& m, const float* v, float* out) {
    for (int r=0; r<3; ++r) out[r] = m.m[r*3]*v[0] + m.m[r*3+1]*v[1] + m.m[r*3+2]*v[2];
}
int main() {
    RequestParkedDatum(1);
    assert(s_hulls.empty());
    auto& state = s_hulls[1];
    RequestParkedDatum(1);
    assert(state.datumPending && state.datumRetryWait == 0);
    state.datumRetryWait = 8;
    for (int i=0;i<320;++i) RequestParkedDatum(1);
    assert(state.datumRetryWait == 8);
    ResetBaseRest(nullptr); assert(!updates && !logs);
    hasRoot=false; ResetBaseRest(&ref); assert(!updates && !logs); hasRoot=true;
    hasBase=false; ResetBaseRest(&ref); assert(!updates && !logs); hasBase=true;
    for (const auto& f : fixtures) {
        base.m_transformLocal = {f.rotation, {0,0,0}, 1.25f};
        for (int cycle=0; cycle<20; ++cycle) {
            for (Vector offset : {Vector{0,0,4}, Vector{0,0,5.4f}, Vector{0,0,8.5f}, Vector{2,-3,-4}}) {
                base.m_transformLocal.translate = offset;
                unsigned before = updates;
                ResetBaseRest(&ref);
                assert(updates == before+1 && logs == updates);
                const auto& t = base.m_transformLocal;
                assert(t.translate.x == 0 && t.translate.y == 0 && t.translate.z == 0 && t.scale == 1.25f);
                float intermediate[3], actual[3];
                Multiply(t.rotate, f.local, intermediate); Multiply(f.parent, intermediate, actual);
                float dot=0;
                for (int i=0; i<3; ++i) dot += actual[i]*f.forward[i];
                if (dot < .99999f || memcmp(&t.rotate, &f.rotation, sizeof(t.rotate))) {
                    printf("FAIL %s cycle %d: wheel-axis agreement %.6f\n", f.name, cycle, dot);
                    return 1;
                }
                ResetBaseRest(&ref); assert(updates == before+1);
            }
        }
        base.m_transformLocal.translate = {.01f,-.02f,.03f};
        auto unchanged = base.m_transformLocal;
        unsigned before = updates;
        ResetBaseRest(&ref);
        assert(updates == before && !memcmp(&base.m_transformLocal, &unchanged, sizeof(unchanged)));
    }
    printf("PASS: %zu repeated park/remount resets preserve wheel headings, rotations and scale; offset clearing and guards retained\n",
        80 * sizeof(fixtures) / sizeof(Fixture));
}
'''.replace('FIXTURES', ',\n'.join(fixtures))
prefix = '#include <initializer_list>\n' + prefix

with tempfile.TemporaryDirectory() as directory:
    temp = Path(directory)
    cpp, executable = temp / 'test.cpp', temp / 'test'
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        cpp.write_text(prefix + reset + checks)
        subprocess.run(['g++', '-std=c++17', *flags, str(cpp), '-o', str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
    mutation = re.sub(r'base->m_transformLocal\.translate\s*=\s*\{\s*0,\s*0,\s*0\s*\};',
                      r'\g<0> MakeZ(&base->m_transformLocal.rotate, 0);', reset)
    assert mutation != reset
    cpp.write_text(prefix + mutation + checks)
    subprocess.run(['g++', '-std=c++17', '-O2', str(cpp), '-o', str(executable)], check=True)
    result = subprocess.run([str(executable)], capture_output=True, text=True)
    assert result.returncode != 0 and 'FAIL authored quarter-turn' in result.stdout, result.stdout
    print('PASS: identity-reset regression rejected')
