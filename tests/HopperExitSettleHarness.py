"""Verify production CaptureBailout, StopDriving, and HkDespawnProxy hopper exit settle behavior."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
core = (ROOT / 'Drivables.cpp').read_text()
physics = (ROOT / 'drivables/HavokPhysics.cpp').read_text()
onebody = (ROOT / 'drivables/OneBody.cpp').read_text()


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


gap_fn = block(core, 'static bool HopperHighestGroundGap(')
bail_fn = block(core, 'static BailoutSnapshot CaptureBailout(')
stop_fn = block(core, 'static void StopDriving(bool placeAtVehicle, bool audioFade,')
settle_start = stop_fn.index('\t\tbool settlePlayerHopper = false;')
settle_end = stop_fn.index('\n\t\tPlayerPresentation::CancelTransition(', settle_start)
settle_snippet = stop_fn[settle_start:settle_end]

despawn_fn = block(physics, '\tvoid HkDespawnProxy(bool settlePlayerHull)')
hull_start = despawn_fn.index('\t\tif (s_hkProxyID) {')
hull_end = despawn_fn.index('\n\t\ts_hkProxyID = 0;', hull_start)
despawn_hull_snippet = despawn_fn[hull_start:hull_end]

death_idx = core.index('TESObjectREFR* deadVeh = ResolveVehicleRef()')
death_block = core[death_idx:death_idx + 1000]
assert 'HkDespawnProxy(s_cur == &s_playerSession && s_cfg.hopper && s_hkLive);' in death_block, \
    'player-death despawn must delegate hopper settle to HkDespawnProxy without reading cached s_hkBody'

reset_fn = block(onebody, '\t\tvoid Reset()\n')
assert 'ResetRideEnds();' in reset_fn and 'ResetAparts();' in reset_fn, \
    'OneBody::Reset must clear s_rideEnds and s_aparts'

driver = f'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "{(ROOT / 'drivables/VehicleBailout.h').as_posix()}"
#include "{(ROOT / 'dynamics/HopperDynamics.h').as_posix()}"
#include "{(ROOT / 'dynamics/HavokBody.h').as_posix()}"

using UInt8 = unsigned char;
using UInt32 = unsigned;
struct NiVector3 {{ float x = 0, y = 0, z = 0; }};
struct NiAVObject {{}};
constexpr UInt32 kFormType_TESObjectREFR = 0x3A;
struct TESForm {{ UInt32 typeID = kFormType_TESObjectREFR; }};
struct TESObjectREFR : TESForm {{ UInt32 refID = 0; NiVector3 position; }};
struct hkVector4 {{ float x = 0, y = 0, z = 0, w = 0; }};
struct hkpMotion {{ hkVector4 linVelocity, angVelocity; }};
struct hkpRigidBody {{ hkpMotion motion; }};

struct BailoutSnapshot {{
\tVehicleBailout::Outcome outcome;
\tVehicleBailout::Vector3 velocity, outward;
\tNiVector3 exitPosition;
\tbool exitPositionValid = false, retainVehicleMotion = false;
}};

struct Session {{
\tstruct {{ float fvWX = 0, fvWY = 0; }} planarMotion;
\tstruct {{ bool supportEverSeen = false; float supportGap = 0; }} flight;
\tstruct {{
\t\tbool fPhHit[4] = {{ true, true, true, true }};
\t\tfloat fGndZ[4] = {{}};
\t}} springs;
}} s_playerSession, s_aiSession, *s_cur = &s_playerSession;
#define s_fPhHit (s_cur->springs.fPhHit)

struct Config {{
\tbool hopper = true, hoverBike = false, boat = false, fixedWing = false, hangGlider = false;
\tfloat exitSideOffset = 80.0f;
}} s_cfg;
bool UsesRotorcraftPresentation(const Config&) {{ return false; }}
bool IsVtolAircraft(const Config&) {{ return false; }}

struct {{ bool flight = false; }} s_landingGate;
struct {{ bool active = false; }} s_hkRollover;
struct {{ float rollRate = 0, pitchRate = 0, yawRate = 0; }} s_tumble;
HopperDynamics::State s_hopperBounce;
float s_hopperLaunchMS = 0, s_jumpGrace = 0, s_heading = 0;
float s_fVertVel = 0, s_trueWX = 0, s_trueWY = 0, s_trueVzMS = 0;
bool s_airborne = false, s_rollover = false, s_hkLive = true, s_rolled = false;
bool s_gateActive = false;
hkpRigidBody s_cachedBody, s_liveBody;
void* s_hkBody = &s_cachedBody;
UInt8* g_resolvedBody = nullptr;
UInt32 s_hkProxyID = 0xFF0021DCu;
bool HkActive() {{ return s_hkLive && s_hkBody != nullptr; }}
bool HkRolled() {{ return s_rolled; }}

int g_despawns = 0, g_releases = 0, g_settles = 0, g_resolves = 0;
UInt32 g_settledHull = 0;
float g_settledLin[3] = {{}}, g_settledAng[3] = {{}};

UInt8* HkResolveBodyByID(UInt32, UInt8** outWorldObj, NiAVObject** outRoot) {{
\tassert(outWorldObj && outRoot);
\t*outWorldObj = nullptr;
\t*outRoot = nullptr;
\t++g_resolves;
\treturn g_resolvedBody;
}}
TESForm* LookupForm(UInt32) {{ return nullptr; }}
void DeleteTemporaryReference(TESObjectREFR*) {{}}
void Log(const char*, ...) {{}}

namespace HopperGateTransit {{ bool Active() {{ return s_gateActive; }} }}
namespace OneBody {{
\tbool IsHull(UInt32 id) {{ return id == 0xFF0021DCu; }}
\tvoid ReleaseParked() {{ ++g_releases; }}
\tvoid SettleAfterRide(UInt32 hull, const float (&lin)[3], const float (&ang)[3]) {{
\t\tassert(g_releases > 0);
\t\t++g_settles;
\t\tg_settledHull = hull;
\t\tstd::memcpy(g_settledLin, lin, sizeof(lin));
\t\tstd::memcpy(g_settledAng, ang, sizeof(ang));
\t}}
}}

static void HkDespawnProxy(bool settlePlayerHull = false)
{{
\t++g_despawns;
{despawn_hull_snippet}
\ts_hkProxyID = 0;
\ts_hkLive = false;
\ts_hkBody = nullptr;
}}

{gap_fn}
{bail_fn}

static void RunStopExit(TESObjectREFR* vehicle, bool keepVehicleMoving, bool playerSession,
\tbool placeAtVehicle, bool directHull)
{{
{settle_snippet}
}}

static void Seed(const float (&gnd)[4], float vx, float vy, float vz, bool flightAct)
{{
\tg_despawns = g_releases = g_settles = g_resolves = 0;
\tg_settledHull = 0;
\tstd::memset(g_settledLin, 0, sizeof(g_settledLin));
\tstd::memset(g_settledAng, 0, sizeof(g_settledAng));
\ts_cur = &s_playerSession;
\ts_cur->planarMotion = {{}};
\tfor (int i = 0; i < 4; ++i) {{ s_cur->springs.fPhHit[i] = true; s_cur->springs.fGndZ[i] = gnd[i]; }}
\ts_cachedBody.motion.linVelocity = {{ vx, vy, vz, 0 }};
\ts_cachedBody.motion.angVelocity = {{ 0, 0, 0, 0 }};
\ts_liveBody.motion.linVelocity = {{ vx, vy, vz, 0 }};
\ts_liveBody.motion.angVelocity = {{ 0, 0, 0, 0 }};
\ts_hkBody = &s_cachedBody;
\tg_resolvedBody = (UInt8*)&s_liveBody;
\ts_hkProxyID = 0xFF0021DCu;
\ts_hkLive = true;
\ts_cfg = Config();
\ts_airborne = s_landingGate.flight = s_rollover = s_hkRollover.active = s_rolled = false;
\ts_gateActive = false;
\ts_hopperLaunchMS = s_jumpGrace = s_fVertVel = 0;
\ts_hopperBounce = HopperDynamics::State();
\ts_hopperBounce.flightActive = flightAct;
}}

int main()
{{
\tTESObjectREFR hopper;
\thopper.refID = 0xFF0021DCu;
\thopper.position = {{ -70961.0f, 2315.0f, 8402.1f }};

\t//1. CaptureBailout: 199u airborne hop -> kSafe; 200u / 350u / no-ground -> kFreefall
\tSeed({{ 8000.0f, 8000.0f, 8000.0f, 8000.0f }}, 0, 0, 0, true);
\ts_airborne = true;
\thopper.position.z = 8199.0f;
\tassert(CaptureBailout(&hopper).outcome.kind == VehicleBailout::kSafe);
\thopper.position.z = 8200.0f;
\tassert(CaptureBailout(&hopper).outcome.kind == VehicleBailout::kFreefall);
\thopper.position.z = 8350.0f;
\tassert(CaptureBailout(&hopper).outcome.kind == VehicleBailout::kFreefall);
\thopper.position.z = 8050.0f;
\tfor (int i = 0; i < 4; ++i) s_cur->springs.fPhHit[i] = false;
\tassert(CaptureBailout(&hopper).outcome.kind == VehicleBailout::kFreefall);

\t//2. Exact FF0021DC mid-hop exit settles through HkDespawnProxy using freshly resolved body
\thopper.position.z = 8402.1f;
\tSeed({{ 8368.6f, 8369.3f, 8371.1f, 8371.8f }}, -1.0f, 0.0f, -0.83f, true);
\tRunStopExit(&hopper, false, true, true, true);
\tassert(g_despawns == 1 && g_releases == 1 && g_settles == 1 && g_resolves == 1 && g_settledHull == 0xFF0021DCu);
\tassert(std::fabs(g_settledLin[0] + 1.0f) < 1e-4f && std::fabs(g_settledLin[2] + 0.83f) < 1e-4f);

\t//3. Death/despawn path resolves live body, ignoring stale s_hkBody and handling detached body safely
\tSeed({{ 8368.6f, 8369.3f, 8371.1f, 8371.8f }}, 99.0f, 99.0f, 99.0f, true);
\ts_liveBody.motion.linVelocity = {{ 2.5f, -1.5f, -3.0f, 0 }};
\ts_hkBody = (void*)0xDEAD0000; //must never be dereferenced by HkDespawnProxy
\tHkDespawnProxy(true);
\tassert(g_resolves == 1 && g_settles == 1);
\tassert(std::fabs(g_settledLin[0] - 2.5f) < 1e-4f && std::fabs(g_settledLin[2] + 3.0f) < 1e-4f);

\tSeed({{ 8368.6f, 8369.3f, 8371.1f, 8371.8f }}, 99.0f, 99.0f, 99.0f, true);
\ts_hkBody = (void*)0xDEAD0000;
\tg_resolvedBody = nullptr; //detached/rebuilt body returns null; velocity stays 0, no crash
\tHkDespawnProxy(true);
\tassert(g_resolves == 1 && g_settles == 1 && g_settledLin[0] == 0.0f && g_settledLin[2] == 0.0f);

\t//4. Exact hop apex (zero velocity, still 30.3u above ground) settles
\thopper.position.z = 8402.1f;
\tSeed({{ 8368.6f, 8369.3f, 8371.1f, 8371.8f }}, 0, 0, 0, false);
\tRunStopExit(&hopper, false, true, true, true);
\tassert(g_despawns == 1 && g_settles == 1);

\t//5. Resting flat or on hillside stays parked without waking
\thopper.position.z = 8370.1f;
\tSeed({{ 8364.6f, 8365.0f, 8365.5f, 8365.2f }}, 0, 0, 0, false);
\tRunStopExit(&hopper, false, true, true, true);
\tassert(g_despawns == 1 && g_settles == 0);

\thopper.position.z = 8673.7f;
\tSeed({{ 8663.3f, 8661.7f, 8673.9f, 8672.2f }}, 0, 0, 0, false);
\tRunStopExit(&hopper, false, true, true, true);
\tassert(g_despawns == 1 && g_settles == 0);

\t//6. Gate transit suspend and non-place exits do not settle; coast does not despawn
\thopper.position.z = 8402.1f;
\tSeed({{ 8368.6f, 8369.3f, 8371.1f, 8371.8f }}, 0, 0, -0.5f, true);
\ts_gateActive = true;
\tRunStopExit(&hopper, false, true, true, true);
\tassert(g_despawns == 1 && g_settles == 0);

\tSeed({{ 8368.6f, 8369.3f, 8371.1f, 8371.8f }}, 0, 0, -0.5f, true);
\tRunStopExit(&hopper, false, true, false, true);
\tassert(g_despawns == 1 && g_settles == 0);

\tSeed({{ 8368.6f, 8369.3f, 8371.1f, 8371.8f }}, 0, 0, -0.5f, true);
\tRunStopExit(&hopper, true, true, true, true);
\tassert(g_despawns == 0 && g_settles == 0);

\tstd::puts("PASS hopper exit settle");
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
