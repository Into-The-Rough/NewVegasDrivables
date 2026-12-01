#include "drivables/HorseTravelPolicy.h"
#include "drivables/HorseObstacle.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <thread>

using namespace Drivables;

static HorseTravel::Snapshot Sample(float x = 0, float dt = 0.05f)
{
	HorseTravel::Snapshot sample;
	sample.refID = 7;
	sample.controller = 11;
	sample.proxy = 12;
	sample.cell = 13;
	sample.position = {x, 0, 0};
	sample.commandDelta = {5, 0, 0};
	sample.normal = {0, 0, 1};
	sample.support = 2;
	sample.supported = true;
	sample.valid = true;
	sample.dt = dt;
	sample.forwardSpeed = 100;
	return sample;
}

static void Move(HorseTravel::Stream& stream, HorseTravel::Snapshot sample, bool success = true)
{
	auto ticket = stream.BeginStep(sample);
	stream.CompleteStep(ticket, success);
}

static void Travel()
{
	HorseTravel::Stream stream;
	HorseTravel::Observation observation;
	auto generation = stream.Bind(7);
	assert(stream.Bind(7) == generation);
	assert(stream.CurrentBinding(7, generation));
	assert(!stream.CurrentBinding(8, generation));
	assert(!stream.CurrentBinding(7, generation + 1));
	Move(stream, Sample(0, 0.02f));
	assert(!stream.TakeObservation(observation));
	Move(stream, Sample(4, 0.08f));
	assert(stream.TakeObservation(observation));
	assert(observation.before.dt == 0.02f && observation.after.position.x == 4);
	assert(observation.before.commandDelta.x == 5 && observation.generation == generation);
	assert(!stream.TakeObservation(observation));

	stream.Invalidate();
	assert(!stream.CurrentBinding(7, generation));
	Move(stream, Sample(0));
	Move(stream, Sample(0));
	assert(stream.TakeObservation(observation));
	auto progress = HorseTravel::Measure(observation);
	assert(progress.valid && progress.achieved == 0 && progress.commanded == 5);
	assert(stream.Bind(0) != generation);
	auto unbound = stream.Generation();
	assert(stream.Bind(0) == unbound);
	assert(!stream.CurrentBinding(0, unbound));
}

static void Discontinuities()
{
	HorseTravel::Stream stream;
	stream.Bind(7);
	HorseTravel::Observation observation;
	Move(stream, Sample());
	Move(stream, Sample(4), false);
	Move(stream, Sample(8));
	assert(!stream.TakeObservation(observation));
	Move(stream, Sample(12));
	assert(stream.TakeObservation(observation));

	auto generation = stream.Invalidate();
	auto ticket = stream.BeginStep(Sample());
	stream.Invalidate();
	stream.CompleteStep(ticket, true);
	Move(stream, Sample());
	assert(!stream.TakeObservation(observation));
	Move(stream, Sample(5));
	assert(stream.TakeObservation(observation) && observation.generation != generation);

	stream.Invalidate();
	auto first = stream.BeginStep(Sample());
	auto overlapping = stream.BeginStep(Sample(2));
	stream.CompleteStep(overlapping, true);
	stream.CompleteStep(first, true);
	Move(stream, Sample(5));
	assert(!stream.TakeObservation(observation));
	Move(stream, Sample(10));
	assert(stream.TakeObservation(observation));

	for (unsigned variant = 0; variant < 9; ++variant) {
		stream.Invalidate();
		Move(stream, Sample());
		auto sample = Sample(5);
		if (variant == 0) sample.cell++;
		if (variant == 1) sample.controller++;
		if (variant == 2) sample.proxy++;
		if (variant == 3) sample.position.x = 10000;
		if (variant == 4) sample.position.x = std::numeric_limits<float>::quiet_NaN();
		if (variant == 5) sample.dt = 0;
		if (variant == 6) sample.dt = 0.11f;
		if (variant == 7) sample.commandDelta.y = std::numeric_limits<float>::infinity();
		if (variant == 8) sample.position.y = std::numeric_limits<float>::infinity();
		Move(stream, sample);
		assert(!stream.TakeObservation(observation));
	}
	stream.Invalidate();
	Move(stream, Sample());
	Move(stream, Sample(5));
	stream.Tick(0.06f);
	stream.Tick(0.06f);
	assert(!stream.TakeObservation(observation));
}

static void QueueAndFlight()
{
	HorseTravel::Stream stream;
	stream.Bind(7);
	HorseTravel::Observation observation;
	Move(stream, Sample());
	for (unsigned i = 1; i <= HorseTravel::kCapacity; ++i) Move(stream, Sample(float(i)));
	unsigned count = 0;
	while (stream.TakeObservation(observation)) {
		assert(observation.serial == ++count);
	}
	assert(count == HorseTravel::kCapacity);
	for (unsigned i = 0; i <= HorseTravel::kCapacity; ++i) Move(stream, Sample(float(i)));
	assert(!stream.TakeObservation(observation));
	Move(stream, Sample(35));
	assert(stream.TakeObservation(observation));

	stream.Invalidate();
	Move(stream, Sample());
	auto air = Sample(5);
	air.state = HorseTravel::InAir;
	air.supported = false;
	Move(stream, air);
	assert(stream.TakeObservation(observation));
	assert(observation.before.supported && !observation.after.supported);
	assert(!HorseTravel::Measure(observation).valid);
	auto water = Sample(10);
	water.state = HorseTravel::Swimming;
	water.swimming = true;
	Move(stream, water);
	assert(stream.TakeObservation(observation));
	assert(observation.after.swimming && observation.before.state == HorseTravel::InAir);
}

static void Projections()
{
	HorseTravel::Observation observation;
	observation.before = Sample();
	observation.after = Sample();
	const float diagonal = std::sqrt(0.5f);
	observation.before.normal = {0, -diagonal, diagonal};
	observation.before.commandDelta = {0, 4, 0};
	observation.after.position = {0, 2, 2};
	auto progress = HorseTravel::Measure(observation);
	assert(progress.valid && std::abs(progress.achieved - progress.commanded) < 0.00001f);
	observation.after.position = {0, -2, -2};
	assert(HorseTravel::Measure(observation).achieved < 0);
	observation.after.movingSupport = true;
	assert(!HorseTravel::Measure(observation).valid);
	observation.after.movingSupport = false;
	observation.before.normal = {};
	assert(!HorseTravel::Measure(observation).valid);
	observation.before.normal = {0, 0, 1};
	observation.before.commandDelta = {};
	assert(HorseTravel::Measure(observation).valid);
}

static HorseTravel::Observation Observed(uint32_t serial, float distance = 0)
{
	HorseTravel::Observation observation;
	observation.before = Sample();
	observation.after = Sample(distance);
	observation.generation = 1;
	observation.continuity = 1;
	observation.serial = serial;
	return observation;
}

static HorseObstacle::Input Input()
{
	HorseObstacle::Input input;
	input.dt = 0.05f;
	input.walkSpeed = 100;
	input.enabled = input.forward = input.supported = true;
	input.generation = input.continuity = 1;
	return input;
}

static void Obstacle()
{
	HorseObstacle::State state;
	auto input = Input();
	HorseObstacle::Decision result;
	for (uint32_t i = 1; i <= 5; ++i) {
		auto observation = Observed(i);
		result = HorseObstacle::Step(state, input, &observation);
		assert(result.notify == (i == 5));
		assert(result.presentationStopped == (i == 5));
	}
	assert(state.phase == HorseObstacle::Phase::Blocked);
	for (uint32_t i = 6; i <= 100; ++i) {
		auto observation = Observed(i);
		result = HorseObstacle::Step(state, input, &observation);
		assert(result.presentationStopped && !result.notify);
	}
	auto moving = Observed(101, 5);
	result = HorseObstacle::Step(state, input, &moving);
	assert(!result.presentationStopped && state.phase == HorseObstacle::Phase::Clear);
	for (uint32_t i = 102; i <= 106; ++i) {
		auto observation = Observed(i);
		result = HorseObstacle::Step(state, input, &observation);
	}
	assert(result.presentationStopped && result.notify);
	input.reverse = true;
	result = HorseObstacle::Step(state, input, nullptr);
	assert(!result.presentationStopped && state.phase == HorseObstacle::Phase::Clear);
	input.reverse = false;
	for (uint32_t i = 107; i <= 111; ++i) {
		auto observation = Observed(i);
		result = HorseObstacle::Step(state, input, &observation);
		assert(!result.notify);
	}
	assert(result.presentationStopped);
	input.forward = false;
	assert(!HorseObstacle::Step(state, input, nullptr).presentationStopped);
}

static void TerrainProgress()
{
	for (unsigned variant = 0; variant < 4; ++variant) {
		HorseObstacle::State state;
		auto input = Input();
		for (uint32_t i = 1; i <= 100; ++i) {
			auto observation = Observed(i);
			if (variant == 0) observation.after.position.z = 1;
			if (variant == 1) observation.after.position.y = 1;
			if (variant == 2) observation.after.position.x = .75f;
			if (variant == 3 && i % 4 == 0) observation.after.position.z = 4;
			auto result = HorseObstacle::Step(state, input, &observation);
			assert(!result.presentationStopped && !result.notify);
		}
	}
}

static void ObstacleExclusions()
{
	for (unsigned variant = 0; variant < 9; ++variant) {
		HorseObstacle::State state;
		auto input = Input();
		for (uint32_t i = 1; i < 5; ++i) {
			auto observation = Observed(i);
			HorseObstacle::Step(state, input, &observation);
		}
		auto observation = Observed(5);
		if (variant == 0) input.swimming = true;
		if (variant == 1) input.action = true;
		if (variant == 2) input.excluded = true;
		if (variant == 3) input.continuity++;
		if (variant == 4) input.forward = false;
		if (variant == 5) observation.after.movingSupport = true;
		if (variant == 6) observation.after.position.x = 5;
		if (variant == 7) observation.serial = 19;
		if (variant == 8) observation.before.forwardSpeed = -100;
		auto result = HorseObstacle::Step(state, input, &observation);
		assert(!result.notify && !result.presentationStopped);
	}
	HorseObstacle::State state;
	auto input = Input();
	auto observation = Observed(1);
	HorseObstacle::Step(state, input, &observation);
	for (unsigned i = 0; i < 20; ++i)
		assert(!HorseObstacle::Step(state, input, &observation).notify);
	assert(state.lowProgress < input.blockedSeconds);
	HorseObstacle::Step(state, input, nullptr);
	HorseObstacle::Step(state, input, nullptr);
	HorseObstacle::Step(state, input, nullptr);
	assert(state.phase == HorseObstacle::Phase::Clear);
}

static void ConcurrentReset()
{
	HorseTravel::Stream stream;
	stream.Bind(7);
	std::atomic<unsigned> ready{0};
	std::atomic<bool> start{false};
	auto worker = [&] {
		auto first = stream.BeginStep(Sample());
		ready.fetch_add(1);
		while (!start.load()) std::this_thread::yield();
		stream.CompleteStep(first, true);
		for (unsigned i = 0; i < 20000; ++i) Move(stream, Sample());
	};
	std::thread a(worker), b(worker);
	while (ready.load() != 2) std::this_thread::yield();
	start.store(true);
	HorseTravel::Observation observation;
	for (unsigned i = 0; i < 20000; ++i) {
		stream.Invalidate();
		while (stream.TakeObservation(observation))
			assert(observation.generation == stream.Generation());
	}
	a.join();
	b.join();
	assert(stream.Rejected() > 0);
	stream.Invalidate();
	while (stream.TakeObservation(observation)) {}
	Move(stream, Sample());
	assert(!stream.TakeObservation(observation));
	Move(stream, Sample(5));
	assert(stream.TakeObservation(observation));
}

int main()
{
	Travel();
	Discontinuities();
	QueueAndFlight();
	Projections();
	Obstacle();
	TerrainProgress();
	ObstacleExclusions();
	ConcurrentReset();
	std::puts("HorseTravel: interval, queue, reset, overlap, age, flight, slope and obstacle contracts passed");
}
