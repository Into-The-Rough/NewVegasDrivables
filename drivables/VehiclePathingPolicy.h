#pragma once
#include <cmath>

namespace Drivables::VehiclePathing
{
	constexpr unsigned kBatchCapacity = 64, kRefreshBudget = 8;
	constexpr float kPositionTolerance = 0.5f, kBasisTolerance = 0.0001f;

	struct Geometry {
		float position[3];
		float basis[9];
		float localMin[3], localMax[3];
		float worldMin[3], worldMax[3];
	};

	template<unsigned N> inline bool Finite(const float (&values)[N])
	{
		for (float value : values) if (!std::isfinite(value)) return false;
		return true;
	}
	inline bool ValidGeometry(const Geometry& value)
	{
		if (!Finite(value.position) || !Finite(value.basis) || !Finite(value.localMin)
			|| !Finite(value.localMax) || !Finite(value.worldMin) || !Finite(value.worldMax)) return false;
		for (unsigned i = 0; i < 3; ++i)
			if (value.localMin[i] > value.localMax[i] || value.worldMin[i] > value.worldMax[i]) return false;
		return true;
	}
	template<unsigned N> inline bool Different(const float (&a)[N], const float (&b)[N], float tolerance)
	{
		for (unsigned i = 0; i < N; ++i) if (std::fabs(a[i] - b[i]) > tolerance) return true;
		return false;
	}
	enum class GeometryChange { Invalid, Same, Changed };
	inline GeometryChange CompareGeometry(const Geometry* previous, const Geometry* current)
	{
		if (!previous || !current || !ValidGeometry(*previous) || !ValidGeometry(*current)) return GeometryChange::Invalid;
		return Different(previous->position, current->position, kPositionTolerance)
			|| Different(previous->basis, current->basis, kBasisTolerance)
			|| Different(previous->localMin, current->localMin, kPositionTolerance)
			|| Different(previous->localMax, current->localMax, kPositionTolerance)
			|| Different(previous->worldMin, current->worldMin, kPositionTolerance)
			|| Different(previous->worldMax, current->worldMax, kPositionTolerance)
			? GeometryChange::Changed : GeometryChange::Same;
	}
	struct BatchProgress {
		unsigned processed = 0, refreshed = 0;
		bool CanProcess(unsigned count) const { return processed < count && refreshed < kRefreshBudget; }
		void Processed(bool refresh) { ++processed; if (refresh) ++refreshed; }
		unsigned NextCursor(unsigned start, unsigned total) const
		{
			return start >= total || processed >= total - start ? 0 : start + processed;
		}
	};
}
