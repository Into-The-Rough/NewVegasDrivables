#include "drivables/VehiclePathingPolicy.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace Drivables::VehiclePathing;

static Geometry Box()
{
	Geometry value{};
	value.basis[0] = value.basis[4] = value.basis[8] = 1;
	for (unsigned i = 0; i < 3; ++i) {
		value.localMin[i] = value.worldMin[i] = -100;
		value.localMax[i] = value.worldMax[i] = 100;
	}
	return value;
}

static void GeometryContracts()
{
	auto old = Box(), current = old;
	assert(CompareGeometry(&old, &current) == GeometryChange::Same);
	current.position[0] += kPositionTolerance;
	current.worldMax[1] += kPositionTolerance;
	assert(CompareGeometry(&old, &current) == GeometryChange::Same);
	current.position[0] += 0.001f;
	assert(CompareGeometry(&old, &current) == GeometryChange::Changed);
	current = old;
	current.basis[1] = kBasisTolerance;
	assert(CompareGeometry(&old, &current) == GeometryChange::Same);
	current.basis[1] += 0.000001f;
	assert(CompareGeometry(&old, &current) == GeometryChange::Changed);

	current = old;
	current.basis[0] = current.basis[4] = 0;
	current.basis[1] = 1;
	current.basis[3] = -1;
	assert(CompareGeometry(&old, &current) == GeometryChange::Changed);

	struct Shape { Geometry bounds; } shape{old};
	Shape* sameShape = &shape;
	shape.bounds.localMax[0] += 16;
	assert(sameShape == &shape);
	assert(CompareGeometry(&old, &sameShape->bounds) == GeometryChange::Changed);
	shape.bounds = old;
	shape.bounds.worldMin[2] -= 4;
	assert(CompareGeometry(&old, &sameShape->bounds) == GeometryChange::Changed);

	assert(CompareGeometry(nullptr, &old) == GeometryChange::Invalid);
	assert(CompareGeometry(&old, nullptr) == GeometryChange::Invalid);
	current = old;
	current.basis[8] = std::numeric_limits<float>::quiet_NaN();
	assert(CompareGeometry(&old, &current) == GeometryChange::Invalid);
	current = old;
	current.worldMax[0] = std::numeric_limits<float>::infinity();
	assert(CompareGeometry(&old, &current) == GeometryChange::Invalid);
	current = old;
	current.localMin[1] = current.localMax[1] + 1;
	assert(CompareGeometry(&old, &current) == GeometryChange::Invalid);
	assert(CompareGeometry(&current, &old) == GeometryChange::Invalid);
}

static void BudgetContracts()
{
	constexpr unsigned population = 150;
	unsigned visits[population]{};
	unsigned cursor = 0;
	for (unsigned pass = 0; pass < 19; ++pass) {
		unsigned available = population - cursor;
		unsigned count = available < kBatchCapacity ? available : kBatchCapacity;
		BatchProgress progress;
		while (progress.CanProcess(count)) {
			++visits[cursor + progress.processed];
			progress.Processed(true);
		}
		assert(progress.refreshed <= kRefreshBudget);
		assert(progress.processed <= kBatchCapacity);
		if (pass == 0) assert(progress.NextCursor(cursor, population) == kRefreshBudget);
		cursor = progress.NextCursor(cursor, population);
	}
	for (unsigned count : visits) assert(count == 1);
	assert(cursor == 0);

	BatchProgress unchanged;
	while (unchanged.CanProcess(kBatchCapacity)) unchanged.Processed(false);
	assert(unchanged.processed == kBatchCapacity && unchanged.refreshed == 0);
	assert(unchanged.NextCursor(0, population) == kBatchCapacity);
	assert(unchanged.NextCursor(population, population) == 0);
	assert(unchanged.NextCursor(population + 10, 10) == 0);
	assert(BatchProgress{}.NextCursor(12, 0) == 0);

	BatchProgress mixed;
	while (mixed.CanProcess(kBatchCapacity)) mixed.Processed(mixed.processed % 3 == 2);
	assert(mixed.processed == 24 && mixed.refreshed == kRefreshBudget);
	assert(mixed.NextCursor(64, population) == 88);
	assert(mixed.NextCursor(140, population) == 0);
}

int main()
{
	GeometryContracts();
	BudgetContracts();
	std::puts("vehicle pathing geometry and budget contracts passed");
}
