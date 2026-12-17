"""Verify detached-cell guards across AI driving, readiness, dismount, OneBody, and coasting."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
core = (ROOT / 'Drivables.cpp').read_text()
readiness = (ROOT / 'drivables/RideReadiness.cpp').read_text()
ride_end = (ROOT / 'drivables/AiRideEnd.cpp').read_text()
onebody = (ROOT / 'drivables/OneBody.cpp').read_text()
parked = (ROOT / 'drivables/ParkedVehicles.cpp').read_text()


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


prepare_fn = block(core, '\tstatic bool PrepareDrivingFrame(DrivingFrame& frame)')
assert 'veh->parentCell->IsAttached()' in prepare_fn, 'PrepareDrivingFrame must check cell attachment'
assert 'AiVehiclePolicy::LiveSessionValid(' in prepare_fn, 'PrepareDrivingFrame must use LiveSessionValid'

stop_fn = block(core, '\tstatic void StopDriving(bool placeAtVehicle, bool audioFade,')
assert 'vehicle->parentCell->IsAttached()' in stop_fn, 'StopDriving must check cell attachment'
assert 'if (cellAttached) {' in stop_fn, 'StopDriving must skip fresh parked pose capture when detached'

alive_fn = block(readiness, '\tbool AiVehicleAlive(TESObjectREFR* veh)')
assert 'IsAttached' not in alive_fn, 'AiVehicleAlive must not classify detached cells as dead/wrecked'

ready_fn = block(readiness, '\tbool AiVehicleReady(TESObjectREFR* veh)')
assert 'veh->parentCell->IsAttached()' in ready_fn, 'AiVehicleReady must require an attached cell'

unready_fn = block(readiness, '\tconst char* AiVehicleUnready(TESObjectREFR* veh)')
assert 'veh->parentCell->IsAttached()' in unready_fn, 'AiVehicleUnready must report detached cells'

driver_ready_fn = block(readiness, '\tbool AiDriverReady(UInt32 driverID)')
assert 'driver->parentCell->IsAttached()' in driver_ready_fn, 'AiDriverReady must require an attached cell'

for fn_sig in (
    '\t\tstatic bool ConfigureParked(TESObjectREFR* hull, bool ground, bool released)',
    '\t\tstatic bool Promote(UInt32 hullRefID, float speed, bool policyGate)',
    '\t\tstatic bool SettleNow(UInt32 hullRefID)',
    '\t\tvoid SettleAfterRide(UInt32 hullRefID, const float (&linear)[3], const float (&angular)[3])',
):
    body = block(onebody, fn_sig)
    assert 'hull->parentCell->IsAttached()' in body, f'{fn_sig.strip()} must require an attached cell'

coast_fn = block(parked, '\tvoid UpdateUnoccupiedCoast(float dt)')
assert '!veh->parentCell->IsAttached()' in coast_fn, 'UpdateUnoccupiedCoast must stop when vehicle cell detaches'

stand_height_fn = block(ride_end, '\tfloat StandHeight(Actor* rider, TESObjectREFR* vehicle, float x, float y, float z)')

driver = f'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "{(ROOT / 'drivables/AiVehiclePolicy.h').as_posix()}"
#include "{(ROOT / 'drivables/AiRideEnd.h').as_posix()}"

using UInt32 = unsigned;
constexpr UInt32 LAYER_CAMERAPICK = 35;
struct NiVector3 {{ float x = 0, y = 0, z = 0; }};
struct TESObjectCELL {{
\tbool attached = false;
\tbool IsAttached() const {{ return attached; }}
}};
struct TESObjectREFR {{ TESObjectCELL* parentCell = nullptr; }};
struct Actor : TESObjectREFR {{}};
struct GroundProbePolicy {{ bool ignoreWater = false; }};
static int g_groundCalls = 0, g_waterCalls = 0;
static bool g_groundHit = true, g_waterHit = false;
static float g_groundZ = 100.0f, g_waterZ = 0.0f;

UInt32 VehicleFilterInfo(TESObjectREFR*, UInt32) {{ return 0; }}
namespace RideNavigationAccess {{ int GroundContext() {{ return 0; }} }}
namespace SceneQueries {{
\tstruct Request {{ NiVector3 at; UInt32 filter; TESObjectREFR* veh; Actor* rider; const GroundProbePolicy* policy; }};
\tstruct Result {{ float* ground; }};
\tbool ProbeGroundSelected(int, const Request&, Result out) {{
\t\t++g_groundCalls;
\t\tif (g_groundHit && out.ground) *out.ground = g_groundZ;
\t\treturn g_groundHit;
\t}}
\tbool ProbeWaterHeight(const NiVector3&, TESObjectCELL*, float& outWater) {{
\t\t++g_waterCalls;
\t\toutWater = g_waterZ;
\t\treturn g_waterHit;
\t}}
}}

namespace Drivables::AiRideEnd {{
{stand_height_fn}
}}

int main()
{{
\tusing namespace Drivables::AiVehiclePolicy;
\tassert(!LiveSessionValid(true, true, false, true, false, false, false));
\tassert(LiveSessionValid(true, true, false, true, true, true, true));
\tassert(LiveSessionValid(true, true, false, false, false, false, false));
\tassert(LiveSessionValid(true, true, true, true, false, false, false));

\tTESObjectCELL detached{{false}}, attached{{true}};
\tTESObjectREFR veh{{&detached}};
\tActor rider;
\trider.parentCell = &detached;

\tg_groundCalls = g_waterCalls = 0;
\tfloat detachedZ = Drivables::AiRideEnd::StandHeight(&rider, &veh, 10.0f, 20.0f, 5303.7f);
\tassert(std::fabs(detachedZ - 5303.7f) < 0.001f);
\tassert(g_groundCalls == 0 && g_waterCalls == 0);

\tveh.parentCell = &attached;
\tg_groundHit = true;
\tg_groundZ = 5280.0f;
\tfloat attachedZ = Drivables::AiRideEnd::StandHeight(&rider, &veh, 10.0f, 20.0f, 5303.7f);
\tassert(std::fabs(attachedZ - 5285.0f) < 0.001f);
\tassert(g_groundCalls == 1 && g_waterCalls == 1);

\tstd::puts("ai detached cell harness passed");
\treturn 0;
}}
'''

with TemporaryDirectory() as tmp:
    src = Path(tmp) / 'harness.cpp'
    exe = Path(tmp) / 'harness'
    src.write_text(driver)
    subprocess.run(['g++', '-std=c++17', '-O2', str(src), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
