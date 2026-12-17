"""Ride calibration on a level road after travel and a normal remount."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
runtime = (root / "drivables/RoadSupportRuntime.cpp").read_text()
source = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
struct NiVector3 {
	float x, y, z;
	NiVector3(float x=0, float y=0, float z=0) : x(x), y(y), z(z) {}
};
class TESObjectREFR { public: NiVector3 position; };
#include "RoadSupportRuntime.h"
#include "SuspensionSpringState.h"
#include "MountSuspension.h"
#include "ChassisPresentation.h"
#include "ContactSampling.h"
#include "../dynamics/HavokBody.h"

void Log(const char*, ...) {}

using namespace Drivables;
bool SceneQueries::ProbeGroundSelected(const Context&, const GroundRequest&, const GroundOutputs& out)
{
	*out.height = 0;
	return true;
}

float MountSuspension::RestHover(State&, TESObjectREFR* vehicle, const Config&, const float*)
{
	return vehicle->position.z + 9.08f;
}

''' + runtime[runtime.index("namespace Drivables::RoadSupportRuntime"):] + r'''

int main()
{
	Config c{};
	c.havokDrive = c.motorcycle = c.bicycle = c.supportRide = 1;
	c.restLenF = c.restLenR = 40;
	c.wheelRadF = c.wheelRadR = 23.5f;
	c.travelF = 10;
	c.travelR = 7.5f;
	TESObjectREFR vehicle;
	RoadSupportRuntime::Geometry geometry{50, 50, 1, 100, 2};
	RoadSupportRuntime::ProbeInput input{&vehicle, nullptr, geometry, 0, 1.f / 75, 0};
	RoadSupportRuntime::Services services{[] { return SceneQueries::Context{}; }};
	RoadSupportRuntime::State road{};
	MountSuspension::State mount{};
	ChassisPresentation::State chassis{};
	SuspensionSprings::State springs{};
	ContactSampling::State contacts{};
	auto prepare = [&](float height, float expected) {
		vehicle.position.z = height;
		auto result = RoadSupportRuntime::Prepare(road, springs, mount, chassis, contacts, c, input, services);
		assert(result.calibrated && std::fabs(result.rideF - expected) < .001f);
		assert(std::fabs(springs.fAnchorF - (63.5f - expected)) < .001f);
		assert(springs.fAnchorR == springs.fAnchorF);
		assert(std::fabs(mount.hkRigDrop - (9.08f + expected)) < .001f);
		RoadSupportRuntime::Commit(springs, mount, result);
	};
	RoadSupportRuntime::DiscardDatum(road, springs);
	prepare(24, 0);
	assert(!road.datum.settled && road.rideRawF == 24);
	assert(springs.fAnchorF - c.restLenF - .7f > 0);
	for (bool& hit : contacts.fPhHit) hit = true;
	vehicle.position.z = -.7f;
	for (unsigned i = 0; i < RideDatumSettle::kRestFrames; ++i)
		assert(!RoadSupportRuntime::Prepare(road, springs, mount, chassis, contacts, c, input, services).calibrated);
	prepare(-.7f, -.7f);
	assert(road.datum.settled);
	for (float gap : {-4.2f, 3.f, 10.f, 24.f}) {
		RoadSupportRuntime::DiscardDatum(road, springs);
		mount = {};
		c.supportRide = gap != 24;
		prepare(gap, gap);
	}
}
'''
with TemporaryDirectory() as temp:
    binary = Path(temp) / "mount"
    subprocess.run(["g++", "-std=c++17", "-O2", "-Idrivables", "-include", "tests/msvc_compat.h",
                    "-x", "c++", "-", "-o", binary], cwd=root, input=source, text=True, check=True)
    subprocess.run([binary], check=True)
print("PASS motorcycle arrival, settled ride height, ordinary and legacy mounts")
