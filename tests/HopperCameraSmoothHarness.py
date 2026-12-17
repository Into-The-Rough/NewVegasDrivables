"""Verify hopper ChaseOrbit framing uses HopperRideHeight average without fighting anchor Z or affecting non-hoppers."""
from pathlib import Path
from tempfile import TemporaryDirectory
import configparser
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
orbit = (ROOT / 'camera/ChaseOrbit.cpp').read_text()
motion = (ROOT / 'camera/DrivingCameraMotion.cpp').read_text()
core = (ROOT / 'Drivables.cpp').read_text()

assert '!s_cfg.hopper' in core[core.index('DrivingCameraMotion::TrackFlight') - 120:
                               core.index('DrivingCameraMotion::TrackFlight')], \
    'TrackFlight must not fire on routine hopper hops'
assert 'config.hopper && framed ? -hopperOffset : 0' in motion, \
    'DrivingCameraMotion must pass -hopperOffset to ChaseOrbit::Arm for framed hoppers'
assert '(framed ? 0 : -hopperOffset)' in motion, \
    'DrivingCameraMotion must not double-apply hopperOffset to OverShoulderPosZ when framed'

ini = configparser.ConfigParser(interpolation=None)
ini.read(ROOT / 'config/NewVegasDrivables.ini')
for section in ('Vehicle17', 'Vehicle18'):
    profile = ini[section]
    for key in ('fCamAccelStretch', 'fCamBrakeDive', 'fCamRoadShake', 'fCamSpeedShake', 'fCamFrameSpeedGap'):
        assert float(profile[key]) == 0.0, f'{section} {key} must be 0'
    assert float(profile['fCamYawFollowRate']) <= 8.0, f'{section} fCamYawFollowRate should be eased'


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


eye_alpha = block(orbit, '\tstatic float EyeFollowAlpha(')
hull_frame = block(orbit, '\tstatic bool HullFrame(')
framed_pivot = block(orbit, '\tstatic bool FramedPivot(')
aim_point = block(orbit, '\tstatic bool AimPoint(')

driver = f'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "{(ROOT / 'camera/HopperRideHeight.h').as_posix()}"
#include "{(ROOT / 'camera/SteadyChasePolicy.h').as_posix()}"
#include "{(ROOT / 'dynamics/SteadyFrameCore.h').as_posix()}"

using UInt32 = unsigned;
struct NiVector3 {{
\tfloat x = 0, y = 0, z = 0;
\tNiVector3() = default;
\tNiVector3(float a, float b, float c) : x(a), y(b), z(c) {{}}
}};
struct NiMatrix33 {{
\tfloat cr[3][3] = {{ {{1,0,0}}, {{0,1,0}}, {{0,0,1}} }};
}};
struct NiTransform {{ NiMatrix33 rotate; NiVector3 translate; }};
struct NiAVObject {{ NiTransform m_transformWorld; }};
struct TESForm {{
\tUInt32 typeID = 0x3A;
\tbool GetIsReference() const {{ return true; }}
}};
struct TESObjectREFR : TESForm {{ NiVector3 position; }};
constexpr UInt32 kFormType_TESObjectREFR = 0x3A;
void Log(const char*, ...) {{}}

namespace SteadyFrame {{
\tbool Camera(unsigned, const NiVector3&, const NiMatrix33&, NiVector3&, NiMatrix33&) {{ return false; }}
}}

constexpr float kAnchorFollow = 0.1f;
constexpr float kEyeFollowRate = 1.2f;
struct Armed {{
\tUInt32 frame = 0, vehicle = 1, ride = 1;
\tbool valid = true, sighting = false, exposedRider = true, hopper = false;
\tbool steadyChase = false, livingMount = false, airborne = false, holdHorseEye = false;
\tfloat pivotAbove = 30.0f, aimHeight = 0.5f, heightOffset = 0, dt = 1.0f / 60.0f;
}} s_armed;
struct Bounds {{
\tfloat centreX = 0, centreY = 0, top = 73.0f, bottom = 0.0f, rear = 28.0f, side = 28.0f;
}} s_bounds;

static NiAVObject s_root;
static NiVector3 s_anchorLocal;
static NiVector3 s_steadyPivotPos(0, 0, 0), s_steadyRidePos(0, 0, 0);
static UInt32 s_steadyPivotRef = 0, s_steadyRideRef = 0;
static bool s_steadyPivotValid = false, s_steadyRideValid = false;
static float s_horseEyeOverFeet = 0;
static UInt32 s_horseEyeRide = 0, s_horseEyeFrame = 0;
static float s_headZ = 56.0f;
static bool s_headValid = true, s_pivotLogged = true;
static struct {{ float hull[3] = {{}}, frameZ = 0; }} s_plan;
static UInt32 s_anchorVehicle = 0;
static UInt32 DrivablesFrame() {{ return 1; }}
static NiAVObject* FramedRoot() {{ return &s_root; }}
static float FrameTop() {{ return s_bounds.top; }}
static float FrameSize(UInt32) {{ return 92.0f; }}
static bool HeadHeight(const NiMatrix33&, const NiVector3&, float& z) {{ z = 56.0f; return true; }}
static bool RiderEye(NiVector3&) {{ return false; }}
static TESForm* LookupForm(UInt32) {{ return nullptr; }}

constexpr float kRiderAnchorRadius = 512.f;
{block(orbit, 'static bool NearRider(')}
{eye_alpha}
{hull_frame}
{framed_pivot}
{aim_point}

int main()
{{
\t//1. Hopper bouncing 60u at 2 Hz with 10 deg pitch/roll tilt: pivot & aim stay steady on average Z, zero tilt sway
\ts_armed.hopper = true;
\tDrivables::HopperRideHeight::State ride;
\tfloat minPivotZ = 1e9f, maxPivotZ = -1e9f;
\tfloat minAimZ = 1e9f, maxAimZ = -1e9f;
\tfloat maxXY = 0;
\tfor (int f = 0; f < 360; ++f) {{
\t\tfloat t = f / 60.0f;
\t\tfloat hullZ = 1000.0f + 60.0f * std::fabs(std::sin(3.14159265f * 2.0f * t));
\t\tfloat tilt = 0.1745f * std::sin(3.14159265f * 4.0f * t); // +/-10 deg
\t\tfloat c = std::cos(tilt), s = std::sin(tilt);
\t\ts_root.m_transformWorld.translate = {{ 100.0f, 200.0f, hullZ }};
\t\ts_root.m_transformWorld.rotate.cr[0][0] = c; s_root.m_transformWorld.rotate.cr[0][1] = 0; s_root.m_transformWorld.rotate.cr[0][2] = s;
\t\ts_root.m_transformWorld.rotate.cr[1][0] = 0; s_root.m_transformWorld.rotate.cr[1][1] = 1; s_root.m_transformWorld.rotate.cr[1][2] = 0;
\t\ts_root.m_transformWorld.rotate.cr[2][0] = -s; s_root.m_transformWorld.rotate.cr[2][1] = 0; s_root.m_transformWorld.rotate.cr[2][2] = c;
\t\tfloat offset = Drivables::HopperRideHeight::Advance(ride, hullZ, 1.0f / 60.0f);
\t\ts_armed.heightOffset = -offset;
\t\t//Engine anchor rides rigidly with the bouncing player/hull
\t\tNiVector3 anchor(100.0f, 200.0f, hullZ + 80.0f);
\t\tNiVector3 pivot, aim;
\t\tfloat extent = 0;
\t\tassert(FramedPivot(anchor, {{ 0, -1, 0 }}, pivot, extent));
\t\tassert(AimPoint(aim));
\t\tif (f > 180) {{
\t\t\tif (pivot.z < minPivotZ) minPivotZ = pivot.z;
\t\t\tif (pivot.z > maxPivotZ) maxPivotZ = pivot.z;
\t\t\tif (aim.z < minAimZ) minAimZ = aim.z;
\t\t\tif (aim.z > maxAimZ) maxAimZ = aim.z;
\t\t\tfloat errX = std::fabs(pivot.x - 100.0f);
\t\t\tfloat errY = std::fabs(pivot.y - 200.0f);
\t\t\tif (errX > maxXY) maxXY = errX;
\t\t\tif (errY > maxXY) maxXY = errY;
\t\t\tassert(std::fabs((pivot.z - aim.z) - (s_bounds.top + s_armed.pivotAbove - s_bounds.top * s_armed.aimHeight)) < 1e-3f);
\t\t}}
\t}}
\tassert(maxPivotZ - minPivotZ < 16.0f);
\tassert(maxAimZ - minAimZ < 16.0f);
\tassert(maxXY < 1e-3f);

\t//2. Non-hopper vehicles are completely unchanged (HullFrame returns false and keeps raw transform)
\ts_armed.hopper = false;
\ts_armed.heightOffset = -25.0f;
\ts_root.m_transformWorld.translate = {{ 10.0f, 20.0f, 500.0f }};
\tNiVector3 outT; NiMatrix33 outM;
\tassert(!HullFrame(&s_root, outT, outM));
\tassert(std::fabs(outT.z - 500.0f) < 1e-4f);

\tstd::puts("PASS hopper camera smooth");
\treturn 0;
}}
'''

with TemporaryDirectory() as tmp:
    src = Path(tmp) / 'harness.cpp'
    exe = Path(tmp) / 'harness'
    src.write_text(driver)
    res = subprocess.run(['g++', '-std=c++17', '-O2', str(src), '-o', str(exe)],
                         capture_output=True, text=True)
    if res.returncode != 0:
        sys.stderr.write(res.stderr)
        sys.exit(res.returncode)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    sys.stderr.write(run.stderr)
    sys.exit(run.returncode)
