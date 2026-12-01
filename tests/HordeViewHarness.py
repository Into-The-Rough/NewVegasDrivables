"""Compile HordeView policy and replay its two PC culling primitives in Unicorn."""
import ctypes as ct
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_FPTAG

root = Path(__file__).resolve().parents[1]
exports = Path(sys.argv[1]) if len(sys.argv) > 1 else root.parent / '_specs/DrivablesNVSE/horde-performance-20261031/view-native-bytes.json'
blocks = json.loads(exports.read_text())
u = Uc(UC_ARCH_X86, UC_MODE_32)
pages = set()
for address, data in blocks.items():
    address, data = int(address, 16), bytes.fromhex(data)
    for page in range(address & ~4095, (address + len(data) + 4095) & ~4095, 4096):
        if page not in pages:
            u.mem_map(page, 4096)
            pages.add(page)
    u.mem_write(address, data)
#the CRT sqrt helper consumes/returns ST0, its OS/error machinery is outside this replay
u.mem_write(0xEC6040, bytes.fromhex('d9fac3'))
u.mem_map(0x20000000, 0x40000)
u.mem_map(0x30000000, 4096)
frustum_at, transform_at, planes_at, bound_at = 0x20000000, 0x20000100, 0x20000200, 0x20000300


def native(address, this, *args):
    stack = 0x2003FF00
    u.mem_write(stack, struct.pack('<' + 'I' * (len(args) + 1), 0x30000000, *args))
    u.reg_write(UC_X86_REG_ESP, stack)
    u.reg_write(UC_X86_REG_ECX, this)
    u.reg_write(UC_X86_REG_FPCW, 0x37F)
    u.reg_write(UC_X86_REG_FPTAG, 0xFFFF)
    u.emu_start(address, 0x30000000, count=100000)
    assert u.reg_read(UC_X86_REG_ESP) == stack + 4 * (len(args) + 1), hex(address)
    return bool(u.reg_read(UC_X86_REG_EAX) & 255)


stub = r'''
#pragma once
#include <cstdint>
#include <cstring>
#include <immintrin.h>
#include <type_traits>
struct NiVector3 { float x, y, z; };
struct NiMatrix33 { float cr[3][3]; };
struct NiTransform {
    NiMatrix33 rotate;
    NiVector3 translate;
    float scale;
    NiTransform() : scale(0) {}
    NiTransform(const NiTransform& rhs) : scale(rhs.scale) { *this = rhs; }
    void operator=(const NiTransform& rhs) { std::memcpy(this, &rhs, 48); }
};
struct NiViewport {
    float l, r, t, b;
    NiViewport() {}
    NiViewport(float left, float right, float top, float bottom) : l(left), r(right), t(top), b(bottom) {}
    void operator=(NiViewport&& rhs) { l=rhs.l; r=rhs.r; t=rhs.t; b=rhs.b; }
    NiViewport& SetPS(__m128 rhs) { _mm_storeu_ps(&l, rhs); return *this; }
    __m128 PS() const { return _mm_loadu_ps(&l); }
};
struct NiFrustum { NiViewport viewPort; float dNear, dFar; bool ortho; uint8_t padding[3]; };
static_assert(!std::is_copy_constructible_v<NiViewport> && !std::is_copy_assignable_v<NiViewport>);
static_assert(!std::is_copy_constructible_v<NiFrustum> && !std::is_copy_assignable_v<NiFrustum>);
static_assert(std::is_move_assignable_v<NiViewport> && !std::is_trivially_copyable_v<NiViewport>);
static_assert(sizeof(NiViewport)==16 && sizeof(NiFrustum)==28);
static_assert(offsetof(NiFrustum,dNear)==16 && offsetof(NiFrustum,dFar)==20 && offsetof(NiFrustum,ortho)==24);
struct NiPlane { NiVector3 nrm; float offset; };
struct NiFrustumPlanes { NiPlane cullingPlanes[6]; uint32_t activePlanes; };
struct NiBound { NiVector3 center; float radius; };
struct NiCamera { NiTransform m_transformWorld; NiFrustum frustum; };
struct SceneGraph { NiCamera* camera; };
static SceneGraph* g_scene;
static void (*SetPlanes)(NiFrustumPlanes*, const NiFrustum*, const NiTransform*);
static bool (*TestBound)(const NiBound*, NiFrustumPlanes*);
'''
wrappers = r'''
extern "C" {
void callbacks(decltype(SetPlanes) make, decltype(TestBound) test) { SetPlanes = make; TestBound = test; }
void camera(const float* transform, const float* frustum, bool ortho, int present) {
    static NiCamera camera;
    static SceneGraph scene;
    std::memcpy(&camera.m_transformWorld, transform, sizeof(NiTransform));
    camera.frustum.viewPort.SetPS(_mm_loadu_ps(frustum));
    camera.frustum.dNear = frustum[4];
    camera.frustum.dFar = frustum[5];
    camera.frustum.ortho = ortho;
    scene.camera = present == 2 ? nullptr : &camera;
    g_scene = present ? &scene : nullptr;
}
void capture() { Drivables::HordeView::Capture(); }
void reset() { Drivables::HordeView::Reset(); }
const void* camera_frustum() { return &g_scene->camera->frustum; }
const void* camera_transform() { return &g_scene->camera->m_transformWorld; }
bool visible(const NiBound* bound, float margin) { return Drivables::HordeView::Visible(*bound, margin); }
}
'''
source = (root / 'drivables/HordeView.cpp').read_text()
source, n = re.subn(r'\*reinterpret_cast<SceneGraph\*\*>\(0x11DEB7C\)', 'g_scene', source)
assert n == 1
source, n = re.subn(r'reinterpret_cast<void\(__thiscall\*\)\(NiFrustumPlanes\*, const NiFrustum\*, const NiTransform\*\)>\(0xA74E10\)', 'SetPlanes', source)
assert n == 1
source, n = re.subn(r'reinterpret_cast<bool\(__stdcall\*\)\(const NiBound\*, NiFrustumPlanes\*\)>\(0xC4A6E0\)', 'TestBound', source)
assert n == 1

failures = []
native_calls = [0, 0]
bad_plane = False
mutate_camera = False


@ct.CFUNCTYPE(None, ct.c_void_p, ct.c_void_p, ct.c_void_p)
def make_planes(out, frustum, transform):
    try:
        native_calls[0] += 1
        assert frustum != lib.camera_frustum() and transform != lib.camera_transform()
        snapshot = ct.string_at(frustum, 28), ct.string_at(transform, 52)
        if mutate_camera:
            camera(transform=[math.nan, *identity[1:]], frustum=[math.nan, *view[1:]])
            assert snapshot == (ct.string_at(frustum, 28), ct.string_at(transform, 52))
        u.mem_write(frustum_at, ct.string_at(frustum, 28))
        u.mem_write(transform_at, ct.string_at(transform, 52))
        u.mem_write(planes_at, struct.pack('<24fI', *([0] * 24), 0x12345678))
        native(0xA74E10, planes_at, frustum_at, transform_at)
        assert struct.unpack('<I', u.mem_read(planes_at + 96, 4))[0] == 0x12345678
        data = bytes(u.mem_read(planes_at, 96))
        if bad_plane:
            data = struct.pack('<f', math.nan) + data[4:]
        ct.memmove(out, data, len(data))
    except Exception as exc:
        failures.append(exc)


@ct.CFUNCTYPE(ct.c_bool, ct.c_void_p, ct.c_void_p)
def test_bound(bound, planes):
    try:
        native_calls[1] += 1
        data = ct.string_at(planes, 100)
        assert struct.unpack_from('<I', data, 96)[0] == 0x3F
        u.mem_write(planes_at, data)
        u.mem_write(bound_at, ct.string_at(bound, 16))
        result = native(0xC4A6E0, 0xDEADBEEF, bound_at, planes_at)
        ct.memmove(planes, bytes(u.mem_read(planes_at, 100)), 100)
        return result
    except Exception as exc:
        failures.append(exc)
        return True


identity = [1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1]
view = [-1, 1, 1, -1, 1, 1000]
with tempfile.TemporaryDirectory(prefix='horde-view-') as directory:
    temp = Path(directory)
    (temp / 'nvse').mkdir()
    (temp / 'internal').mkdir()
    (temp / 'nvse/GameAPI.h').write_text('')
    (temp / 'internal/netimmerse.h').write_text(stub)
    (temp / 'HordeView.h').write_text((root / 'drivables/HordeView.h').read_text())
    (temp / 'HordeView.cpp').write_text(source + wrappers)
    subprocess.run(['g++', '-std=c++17', '-shared', '-fPIC', '-Wall', '-Wextra', '-Werror',
                    '-Wno-class-memaccess', '-I', str(temp), str(temp / 'HordeView.cpp'), '-o', str(temp / 'view.so')], check=True)
    lib = ct.CDLL(str(temp / 'view.so'))
    lib.callbacks.argtypes = [type(make_planes), type(test_bound)]
    lib.callbacks(make_planes, test_bound)
    lib.camera.argtypes = [ct.POINTER(ct.c_float), ct.POINTER(ct.c_float), ct.c_bool, ct.c_int]
    lib.camera_frustum.restype = ct.c_void_p
    lib.camera_transform.restype = ct.c_void_p
    lib.visible.argtypes = [ct.POINTER(ct.c_float), ct.c_float]
    lib.visible.restype = ct.c_bool

    def camera(transform=identity, frustum=view, ortho=False, present=1):
        lib.camera((ct.c_float * 13)(*transform), (ct.c_float * 6)(*frustum), ortho, present)

    def visible(center, radius=1, margin=0):
        result = lib.visible((ct.c_float * 4)(*center, radius), margin)
        assert not failures, failures
        return result

    def stable(transform=identity, frustum=view, ortho=False):
        lib.reset()
        camera(transform, frustum, ortho)
        lib.capture()
        assert visible((-100, 0, 0)), 'first frame must fail open'
        lib.capture()

    stable()
    assert visible((100, 0, 0))
    assert not visible((-100, 0, 0))
    assert not visible((1100, 0, 0))
    for center in ((100, 130, 0), (100, -130, 0), (100, 0, 130), (100, 0, -130)):
        assert not visible(center), center
        assert visible(center, margin=30), center
    for _ in range(4):
        assert visible((100, 0, 0))
        assert not visible((-100, 0, 0)), 'native plane mask leaked between bounds'
    assert visible((0, 0, 0)), 'touching near plane must remain visible'
    assert visible((1001, 0, 0)), 'touching far plane must remain visible'
    assert visible((100, 100 + math.sqrt(2), 0)), 'touching side plane must remain visible'
    assert not visible((100, 104, 0))

    for radius in (0, -1, math.nan, math.inf):
        assert visible((-100, 0, 0), radius)
    for margin in (-1, math.nan, math.inf):
        assert visible((-100, 0, 0), margin=margin)
    assert visible((math.nan, 0, 0))
    assert visible((-100, 0, 0), 3e38, 3e38), 'expanded radius overflow must fail open'
    for missing in (0, 2):
        camera(present=missing)
        lib.capture()
        assert visible((-100, 0, 0))

    turned = [0, -1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1]
    stable()
    camera(turned)
    lib.capture()
    assert visible((100, 0, 0)), 'turn transition must fail open'
    lib.capture()
    assert visible((0, 100, 0)) and not visible((100, 0, 0))
    stable()
    angle = math.radians(2)
    camera([math.cos(angle), -math.sin(angle), 0, math.sin(angle), math.cos(angle), 0, 0, 0, 1, 0, 0, 0, 1])
    lib.capture()
    assert not visible((-100, 0, 0)), 'ordinary small turns should keep culling'
    stable(identity, [-0.25, 0.25, 0.25, -0.25, 1, 1000])
    assert visible((100, 20, 0)) and not visible((100, 40, 0))
    camera(frustum=view)
    lib.capture()
    assert visible((-100, 0, 0)), 'projection change must fail open'
    lib.capture()
    assert not visible((-100, 0, 0))
    stable()
    camera(frustum=[-1.05, 1.05, 1.05, -1.05, 1, 1000])
    before = native_calls[0]
    lib.capture()
    assert not visible((-100, 0, 0)), 'gradual driving FOV changes must keep off-camera filtering active'
    assert native_calls[0] == before + 1, 'a changed projection needs fresh native planes'
    for center in ((500, 512, 0), (500, -512, 0), (500, 0, 512), (500, 0, -512)):
        assert visible(center), 'widened FOV must include its newly visible fringe'
    camera()
    lib.capture()
    for center in ((500, 512, 0), (500, -512, 0), (500, 0, 512), (500, 0, -512)):
        assert not visible(center), 'narrowed FOV must use the current planes'
    sampled = [(1.4261, .8022), (1.4128, .7947), (1.4349, .8072),
               (1.4467, .8137), (1.4534, .8175), (1.4378, .8088), (1.4056, .7907), (1.3877, .7806)]
    stable(identity, [-sampled[0][0], sampled[0][0], sampled[0][1], -sampled[0][1], 5, 353840])
    for horizontal, vertical in sampled[1:]:
        camera(frustum=[-horizontal, horizontal, vertical, -vertical, 5, 353840])
        lib.capture()
        assert not visible((-100, 0, 0)) and visible((100, 0, 0)), 'logged driving projections must keep culling'
    for fps in (20, 30, 60, 120):
        stable()
        for frame in range(fps):
            half_angle = math.radians(45 + 6 * math.sin(2 * math.pi * frame / fps))
            extent = math.tan(half_angle)
            camera(frustum=[-extent, extent, extent, -extent, 1, 1000])
            lib.capture()
            assert not visible((-100, 0, 0)) and visible((100, 0, 0)), (fps, frame)
    for side in range(4):
        stable()
        abrupt = view[:]
        abrupt[side] *= 1.5
        camera(frustum=abrupt)
        lib.capture()
        assert visible((-100, 0, 0)), 'an abrupt change to any side must fail open'
        lib.capture()
        assert not visible((-100, 0, 0)), 'a settled projection must resume culling'
    for clip in (4, 5):
        stable()
        changed = view[:]
        changed[clip] *= 1.1
        camera(frustum=changed)
        lib.capture()
        assert visible((-100, 0, 0)), 'clip plane transitions must retain their fallback'
    stable(identity, [-10, 10, 10, -10, 1, 1000], True)
    camera(frustum=[-10.1, 10.1, 10.1, -10.1, 1, 1000], ortho=True)
    lib.capture()
    assert visible((-100, 0, 0)), 'orthographic extents are distances rather than perspective slopes'
    stable()
    camera(ortho=True)
    lib.capture()
    assert visible((-100, 0, 0)), 'projection type changes must fail open'
    shifted = identity[:]
    shifted[9:12] = [500, 800, 100]
    camera(shifted)
    lib.capture()
    assert visible((-100, 0, 0)), 'teleport must fail open'
    lib.capture()
    assert visible((600, 800, 100)) and not visible((400, 800, 100))
    stable(identity, [-10, 10, 10, -10, 1, 1000], True)
    assert visible((500, 9, 0)) and not visible((500, 15, 0))

    for frustum in ([0, 0, 1, -1, 1, 1000], [-1, 1, -1, 1, 1, 1000],
                    [-1, 1, 1, -1, 0, 1000], [-1, 1, 1, -1, 1000, 1],
                    [-1, math.nan, 1, -1, 1, 1000]):
        stable(identity, frustum)
        assert visible((-100, 0, 0)), frustum
    for index, value in ((0, math.nan), (0, 0), (9, math.inf), (12, 0)):
        broken = identity[:]
        broken[index] = value
        stable(broken)
        assert visible((-100, 0, 0))
    bad_plane = True
    stable()
    assert visible((-100, 0, 0))
    bad_plane = False
    stable()
    mutate_camera = True
    lib.capture()
    mutate_camera = False
    assert visible((100, 0, 0)) and not visible((-100, 0, 0)), 'native inputs must be independent camera snapshots'
    lib.capture()
    assert visible((-100, 0, 0)), 'next capture must observe the now-invalid source camera'
    stable()
    lib.reset()
    assert visible((-100, 0, 0)), 'reset must invalidate prior snapshot'
    assert not failures, failures
print(f'PASS HordeView: native geometry, ABI, mutable masks, camera transitions, invalid bounds/data ({native_calls} native calls)')
