#include "drivables/HorseImpactPolicy.h"
#include "drivables/HorseImpactLaunchQueue.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>

using namespace Drivables;
using namespace Drivables::HorseImpactAudio;

static HorseTravel::Snapshot Snapshot(uint32_t state, float x = 0)
{
	HorseTravel::Snapshot sample;
	sample.refID = 7;
	sample.controller = 11;
	sample.proxy = 12;
	sample.cell = 13;
	sample.position = {x, 0, 0};
	sample.normal = {0, 0, 1};
	sample.state = state;
	sample.supported = state == HorseTravel::OnGround;
	sample.swimming = state == HorseTravel::Swimming;
	sample.valid = true;
	sample.dt = 0.05f;
	return sample;
}

static HorseTravel::Observation Observation(uint32_t serial, uint32_t before, uint32_t after)
{
	return {Snapshot(before), Snapshot(after), 1, 1, serial, 0};
}

static HorseHoofContact::Surface Surface(uint32_t serial = 1)
{
	HorseHoofContact::Surface surface;
	surface.refID = 7;
	surface.generation = 1;
	surface.serial = serial;
	surface.cell = 13;
	surface.known = true;
	surface.material = 2;
	return surface;
}

static void TakeoffAndOwnership()
{
	Policy policy;
	policy.Bind(7, 1, true);
	auto surface = Surface();
	assert(policy.Update(0.01f, {}, 13, &surface).kind == Kind::None);
	policy.Launch();
	policy.Launch();
	auto cue = policy.Update(0.01f, {}, 13, &surface);
	assert(cue.kind == Kind::Takeoff && cue.material == 2 && cue.flightSerial == 1);
	assert(policy.Update(0.01f, {}, 13, &surface).kind == Kind::None);
	policy.Launch();
	assert(policy.Update(0.01f, {}, 13, &surface).kind == Kind::None);
	policy.Bind(7, 1, false);
	policy.Launch();
	assert(policy.Update(0.01f, {}, 13, &surface).kind == Kind::None);
	policy.Observe(Observation(1, HorseTravel::OnGround, HorseTravel::InAir));
	policy.Observe(Observation(2, HorseTravel::InAir, HorseTravel::OnGround));
	surface.serial++;
	assert(policy.Update(0.01f, {}, 13, &surface).kind == Kind::Landing);
}

static void LandingAndFall()
{
	Policy policy;
	auto surface = Surface();
	policy.Bind(7, 1, true);
	policy.Update(0.01f, {}, 13, &surface);
	policy.Observe(Observation(1, HorseTravel::OnGround, HorseTravel::InAir));
	assert(policy.Update(0.05f, {}, 13, &surface).kind == Kind::None);
	auto landing = Observation(2, HorseTravel::InAir, HorseTravel::OnGround);
	policy.Observe(landing);
	policy.Observe(landing);
	assert(policy.Update(0.05f, {}, 13, &surface).kind == Kind::None);
	auto cue = policy.Update(0.05f, {}, 13, &surface);
	assert(cue.kind == Kind::Landing && cue.material == -1);
	policy.Observe(landing);
	assert(policy.Update(0.05f, {}, 13, &surface).kind == Kind::None);

	policy.Bind(7, 1, true);
	policy.Update(0.01f, {}, 13, &surface);
	policy.Launch();
	policy.Update(0.01f, {}, 13, &surface);
	policy.Observe(Observation(1, HorseTravel::OnGround, HorseTravel::InAir));
	policy.Update(0.05f, {}, 13, &surface);
	policy.Observe(landing);
	surface.serial++;
	cue = policy.Update(0.01f, {}, 13, &surface);
	assert(cue.kind == Kind::Landing && cue.material == 2);
	assert(policy.Update(0.1f, {}, 13, &surface).kind == Kind::None);

	policy.Observe(Observation(3, HorseTravel::OnGround, HorseTravel::InAir));
	auto shortFall = Observation(4, HorseTravel::InAir, HorseTravel::OnGround);
	shortFall.before.dt = 0.01f;
	policy.Observe(shortFall);
	surface.serial++;
	assert(policy.Update(0.1f, {}, 13, &surface).kind == Kind::None);
	policy.Launch();
	assert(policy.Update(0.01f, {}, 13, &surface).kind == Kind::Takeoff);
}

static void SurfaceRejections()
{
	for (unsigned invalid = 0; invalid < 7; ++invalid) {
		Policy policy;
		auto surface = Surface();
		policy.Bind(7, 1, true);
		policy.Update(0.01f, {}, 13, &surface);
		policy.Launch();
		if (invalid == 0) surface.age = 0.3f;
		if (invalid == 1) surface.cell++;
		if (invalid == 2) surface.refID++;
		if (invalid == 3) surface.generation++;
		if (invalid == 4) surface.x = 65;
		if (invalid == 5) surface.known = false;
		if (invalid == 6) surface.nz = 0;
		auto cue = policy.Update(0.01f, {}, 13, &surface);
		assert(cue.kind == Kind::Takeoff && cue.material == -1);
	}
	Policy policy;
	auto surface = Surface();
	policy.Bind(7, 1, true);
	policy.Update(0.01f, {}, 13, &surface);
	policy.Launch();
	policy.Observe(Observation(1, HorseTravel::OnGround, HorseTravel::InAir));
	auto cue = policy.Update(0.01f, {}, 13, nullptr);
	assert(cue.kind == Kind::Takeoff && cue.material == 2);
	policy.Observe(Observation(2, HorseTravel::InAir, HorseTravel::OnGround));
	assert(policy.Update(0.05f, {}, 13, nullptr).kind == Kind::None);
	cue = policy.Update(0.05f, {}, 13, nullptr);
	assert(cue.kind == Kind::Landing && cue.material == -1);
	policy.Bind(7, 1, true);
	policy.Update(0.01f, {}, 13, &surface);
	policy.Update(0.1f, {}, 13, nullptr);
	policy.Update(0.1f, {}, 13, nullptr);
	policy.Update(0.1f, {}, 13, nullptr);
	policy.Launch();
	cue = policy.Update(0.01f, {}, 13, nullptr);
	assert(cue.kind == Kind::Takeoff && cue.material == -1);
}

static void WaterAndReset()
{
	Policy policy;
	auto surface = Surface();
	policy.Bind(7, 1, true);
	policy.Launch();
	policy.Update(0.01f, {}, 13, &surface);
	policy.Observe(Observation(1, HorseTravel::OnGround, HorseTravel::InAir));
	policy.Observe(Observation(2, HorseTravel::InAir, HorseTravel::OnGround));
	policy.Observe(Observation(3, HorseTravel::OnGround, HorseTravel::Swimming));
	assert(policy.Update(0.01f, {}, 13, &surface).kind == Kind::Water);
	assert(policy.Update(0.1f, {}, 13, &surface).kind == Kind::None);
	policy.Observe(Observation(4, HorseTravel::Swimming, HorseTravel::OnGround));
	assert(policy.Update(0.1f, {}, 13, &surface).kind == Kind::None);

	policy.Launch();
	policy.Bind(7, 2, true);
	policy.Observe(Observation(5, HorseTravel::InAir, HorseTravel::OnGround));
	assert(policy.Update(0.1f, {}, 13, &surface).kind == Kind::None);
	policy.Launch();
	assert(policy.Update(0.11f, {}, 13, &surface).kind == Kind::None);
	assert(policy.Update(0.01f, {}, 13, &surface).kind == Kind::None);
	policy.Bind(7, 1, true);
	policy.Launch();
	policy.Observe(Observation(1, HorseTravel::OnGround, HorseTravel::Swimming));
	assert(policy.Update(0.01f, {}, 13, &surface).kind == Kind::Water);
	policy.Bind(7, 1, true);
	policy.Observe(Observation(1, HorseTravel::OnGround, HorseTravel::Swimming));
	assert(policy.Update(0.01f, {}, 13, &surface).kind == Kind::None);
}

static void Queue()
{
	LaunchQueue queue;
	queue.Bind((uint64_t{1} << 32) | 7);
	queue.Push(8, 1);
	queue.Push(7, 2);
	assert(queue.Consume() == 0);
	for (unsigned i = 0; i < 40; ++i) queue.Push(7, 1);
	assert(queue.Consume() == 32);
	assert(queue.Consume() == 0);
	queue.Push(7, 1);
	queue.Bind((uint64_t{1} << 32) | 7);
	assert(queue.Consume() == 0);
	queue.Push(7, 1);
	queue.Tick(0.06f);
	queue.Tick(0.06f);
	assert(queue.Consume() == 0);
	queue.Push(7, 1);
	assert(queue.Consume() == 1);

	std::atomic<bool> start{false};
	auto worker = [&] {
		while (!start.load()) std::this_thread::yield();
		for (unsigned i = 0; i < 20000; ++i) queue.Push(7, 1);
	};
	std::thread a(worker), b(worker);
	start.store(true);
	for (unsigned i = 0; i < 20000; ++i) {
		queue.Bind((uint64_t{1} << 32) | 7);
		assert(queue.Consume() <= 32);
	}
	a.join();
	b.join();
	queue.Bind((uint64_t{2} << 32) | 7);
	assert(queue.Consume() == 0);
	queue.Push(7, 2);
	assert(queue.Consume() == 1);
}

static void CrashOwnership()
{
	Policy policy;
	auto surface = Surface();
	policy.Bind(7, 1, true);
	policy.Update(0.01f, {}, 13, &surface);
	policy.Launch();
	policy.Observe(Observation(1, HorseTravel::OnGround, HorseTravel::InAir));
	policy.Observe(Observation(2, HorseTravel::InAir, HorseTravel::OnGround));
	assert(policy.Crash(8, 1, {}, 13, &surface).kind == Kind::None);
	assert(policy.Crash(7, 2, {}, 13, &surface).kind == Kind::None);
	surface.serial++;
	auto cue = policy.Crash(7, 1, {}, 13, &surface);
	assert(cue.kind == Kind::Landing && cue.material == 2 && cue.flightSerial == 1);
	assert(policy.Crash(7, 1, {}, 13, &surface).kind == Kind::None);
	policy.Observe(Observation(3, HorseTravel::InAir, HorseTravel::OnGround));
	policy.Launch();
	assert(policy.Update(0.1f, {}, 13, &surface).kind == Kind::None);

	policy.Bind(7, 1, true);
	policy.Update(0.01f, {}, 13, &surface);
	policy.Launch();
	cue = policy.Crash(7, 1, {}, 13, &surface);
	assert(cue.kind == Kind::Landing && cue.material == -1);
	policy.Bind(7, 1, true);
	policy.Launch();
	policy.Observe(Observation(1, HorseTravel::OnGround, HorseTravel::Swimming));
	assert(policy.Crash(7, 1, {}, 13, &surface).kind == Kind::Water);
	assert(policy.Update(0.1f, {}, 13, &surface).kind == Kind::None);

	policy.Bind(7, 1, true);
	policy.Launch();
	policy.Observe(Observation(1, HorseTravel::OnGround, HorseTravel::InAir));
	policy.Observe(Observation(2, HorseTravel::InAir, HorseTravel::OnGround));
	assert(policy.Update(0.1f, {}, 13, nullptr).kind == Kind::Landing);
	assert(policy.Crash(7, 1, {}, 13, nullptr).kind == Kind::None);
}

int main()
{
	TakeoffAndOwnership();
	LandingAndFall();
	SurfaceRejections();
	WaterAndReset();
	CrashOwnership();
	Queue();
	std::puts("HorseImpactAudio: launch ownership, flight, contact, water, reset and concurrent queue contracts passed");
}
