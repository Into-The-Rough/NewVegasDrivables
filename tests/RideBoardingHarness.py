"""Compile the production driver boarding spot against stubs and check every spawn path uses it."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def block(source, marker):
    start = source.index(marker)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


boarding = (root / 'drivables/RideBoarding.cpp').read_text()
body = boarding[boarding.index('namespace Drivables::RideBoarding'):]

fixture = r'''
#include "drivables/RideBoardingPolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct NiTransform { NiVector3 translate; };
struct NiNode { NiTransform m_transformWorld; };
class TESObjectREFR {
public:
    NiVector3 position, rotation;
    bool actor = true;
    NiNode* node = nullptr;
    bool IsActor() const { return actor; }
    NiNode* GetRefNiNode() const { return node; }
};
class Actor : public TESObjectREFR {};
namespace Drivables {
    struct Config { bool livingMount = false; };
    Config horseProfile{ true }, carProfile{ false };
    Config* profileFor = nullptr;
    Config* ProfileForVehicle(TESObjectREFR*) { return profileFor; }
    struct Move { TESObjectREFR* ref; TESObjectREFR* target; float x, y, z; };
    std::vector<Move> moves;
    std::vector<float> angles;
    void MoveToRef(TESObjectREFR* ref, TESObjectREFR* target, float x, float y, float z)
    {
        moves.push_back({ ref, target, x, y, z });
    }
    unsigned SetAngleZImpl(TESObjectREFR*, float, float, float z) { angles.push_back(z); return 1; }
    unsigned (*SetAngleZ)(TESObjectREFR*, float, float, float) = SetAngleZImpl;
}
//a hillside falling away to the horse's left, the release probe reads it under any spot
namespace Drivables::AiRideEnd {
    bool groundFound = true;
    std::vector<Actor*> probedFor;
    float Hill(float x) { return 0.7f * (x - 1000); }
    float StandHeight(Actor* rider, TESObjectREFR*, float x, float, float z)
    {
        probedFor.push_back(rider);
        return groundFound ? Hill(x) + 5 : z;
    }
}
namespace HorseMount {
    bool groundValid = true;
    NiVector3 ground = { 1000 - 37, 2000, 5 };
    float groundYaw = 1.0f;
    bool MountGroundPoint(TESObjectREFR* horse, const Drivables::Config&, bool fromRight,
        NiVector3& feet, float& yaw)
    {
        assert(!fromRight);
        if (!groundValid || !horse->GetRefNiNode()) return false;
        feet = ground;
        yaw = groundYaw;
        return true;
    }
}
using namespace Drivables;
''' + body + r'''
static bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }
int main()
{
    TESObjectREFR horse;
    horse.position = { 1000, 2000, 0 };
    horse.rotation.z = 0;
    Actor driver;

    //a car or a hull has no mount point, the driver stays where he spawned
    profileFor = &carProfile;
    assert(!RideBoarding::DriverSpot(&horse, &driver).valid);
    assert(!RideBoarding::PlaceDriver(&driver, &horse) && moves.empty() && angles.empty());
    RideBoarding::MoveLateDriver(&driver, &horse);
    assert(moves.size() == 1 && moves[0].x == 0 && moves[0].y == 0 && moves[0].z == 60.0f);
    moves.clear();
    profileFor = nullptr;
    assert(!RideBoarding::PlaceDriver(&driver, &horse) && moves.empty());

    //a settled horse is boarded from the saddle's mount point
    profileFor = &horseProfile;
    NiNode settled;
    settled.m_transformWorld.translate = horse.position;
    horse.node = &settled;
    assert(RideBoarding::PlaceDriver(&driver, &horse));
    assert(moves.size() == 1 && moves[0].ref == &driver && moves[0].target == &horse);
    assert(Near(moves[0].x, -37) && Near(moves[0].y, 0) && Near(moves[0].z, 5));
    assert(angles.size() == 1 && Near(angles[0], 1.0f));
    //the saddle's mount point already follows the horse's slope, no probe
    assert(AiRideEnd::probedFor.empty());
    moves.clear(); angles.clear();

    //a horse just moved still shows its old scene, the stand falls beside the flank
    NiNode stale;
    stale.m_transformWorld.translate = { 0, 0, 0 };
    horse.node = &stale;
    for (float heading : { 0.0f, 1.2f, -2.5f }) {
        horse.rotation.z = heading;
        assert(RideBoarding::PlaceDriver(&driver, &horse));
        float x = moves.back().x, y = moves.back().y;
        assert(Near(std::sqrt(x * x + y * y), RideBoardingPolicy::kStandAside));
        //the flank stand sits on the ground under it, not at the horse's height
        assert(Near(moves.back().z, AiRideEnd::Hill(horse.position.x + x) + 5));
        assert(AiRideEnd::probedFor.back() == &driver);
        //left of the heading: forward cross offset is negative in the clockwise frame
        float fx = std::sin(heading), fy = std::cos(heading);
        assert(fx * y - fy * x > 0 && Near(fx * x + fy * y, 0));
        //facing the flank, toward the horse
        float yaw = angles.back();
        assert(Near(std::sin(yaw) * -x + std::cos(yaw) * -y, RideBoardingPolicy::kStandAside));
    }
    moves.clear(); angles.clear();

    //no 3d yet, the late driver is engine-moved beside the flank rather than into the body
    horse.node = nullptr;
    horse.rotation.z = 0;
    RideBoarding::MoveLateDriver(&driver, &horse);
    assert(moves.size() == 1 && Near(moves[0].x, -90) && Near(moves[0].y, 0));
    assert(Near(moves[0].z, AiRideEnd::Hill(910) + 5) && moves[0].z < -50);
    //nothing found under the spot keeps the horse's own height
    moves.clear(); AiRideEnd::groundFound = false;
    RideBoarding::MoveLateDriver(&driver, &horse);
    assert(moves.size() == 1 && moves[0].z == 0);
    std::puts("PASS driver boarding spot: mount point when settled, beside the flank on the ground otherwise, cars untouched");
}
'''

with tempfile.TemporaryDirectory(prefix='ride-boarding-') as directory:
    path = Path(directory)
    (path / 'boarding.cpp').write_text(fixture)
    for mode, flags in (('release', ['-O2']),
                        ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])):
        exe = path / mode
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', *flags,
                        '-I', str(root), str(path / 'boarding.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

traffic = (root / 'drivables/Traffic.cpp').read_text()
spawn = block(traffic, 'bool SpawnRide(')
created = spawn.index('driverID = spawned->refID;')
assert created < spawn.index('RideBoarding::PlaceDriver(driver, veh);', created) \
    < spawn.index('StartRide(request, &error)')
late = block((root / 'drivables/RideRequests.cpp').read_text(), 'void RideRequests::Update(')
assert 'RideBoarding::MoveLateDriver(driver, veh);' in late and 'MoveToRef(driver, veh, 0, 0, 60.0f)' not in late
core = (root / 'Drivables.cpp').read_text()
seat = block(core, 'static void AiNpcSeat(Actor* npc, TESObjectREFR* veh)\n')
assert seat.index('RideBoarding::MoveLateDriver(npc, veh);') < seat.index('StartSeatedRider(npc, veh);')
assert 'MoveToRef(npc, veh, 0, 0, 60.0f)' not in seat
api = core[core.index('"The driver did not spawn."'):]
assert api.index('RideBoarding::PlaceDriver(driver, vehicle);') < api.index('StartRide(request, outError)')
print('PASS traffic, script and late drivers board from the ride stand')
