#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include "FlightShellTypes.h"

namespace HoverBikeSweepBounds
{
	using FlightShell::Vec3;
	constexpr double kPi = 3.14159265358979323846;
	struct Bounds
	{
		Vec3 min, max;
		bool valid = false;
	};
	struct Interval
	{
		double first, last;
		double cosFirst, sinFirst, cosLast, sinLast;
		explicit Interval(double begin, double end) : first(begin), last(end),
			cosFirst(std::cos(begin)), sinFirst(std::sin(begin)),
			cosLast(std::cos(end)), sinLast(std::sin(end)) {}
	};
	struct Range { double min, max; };

	inline Range TrigRange(double cosine, double sine, const Interval& interval)
	{
		double first = cosine * interval.cosFirst + sine * interval.sinFirst;
		double last = cosine * interval.cosLast + sine * interval.sinLast;
		Range result = { (std::min)(first, last), (std::max)(first, last) };
		double phase = std::atan2(sine, cosine), radius = std::hypot(cosine, sine);
		int firstCritical = int(std::ceil((interval.first - phase) / kPi));
		int lastCritical = int(std::floor((interval.last - phase) / kPi));
		for (int critical = firstCritical; critical <= lastCritical; ++critical) {
			double value = critical % 2 ? -radius : radius;
			result.min = (std::min)(result.min, value);
			result.max = (std::max)(result.max, value);
		}
		return result;
	}

	inline bool Finite(Vec3 value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}

	inline Bounds Build(Vec3 minimum, Vec3 maximum, float yawCentre,
		float yawHalfRange, float combinedTiltLimit)
	{
		if (!Finite(minimum) || !Finite(maximum) || !std::isfinite(yawCentre)
			|| !std::isfinite(yawHalfRange) || !std::isfinite(combinedTiltLimit)
			|| minimum.x > maximum.x || minimum.y > maximum.y || minimum.z > maximum.z
			|| yawHalfRange < 0 || yawHalfRange > float(kPi)
			|| combinedTiltLimit < 0 || combinedTiltLimit > float(kPi / 2)) return {};
		double centre = std::atan2(std::sin(double(yawCentre)), std::cos(double(yawCentre)));
		double halfRange = (std::min)(double(yawHalfRange), kPi);
		double tilt = (std::min)(double(combinedTiltLimit), kPi / 2);
		Interval yaw(centre - halfRange, centre + halfRange), swing(0, tilt);
		double low[3] = { std::numeric_limits<double>::infinity(),
			std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity() };
		double high[3] = { -low[0], -low[1], -low[2] };
		for (unsigned corner = 0; corner < 8; ++corner) {
			double x = corner & 1 ? maximum.x : minimum.x;
			double y = corner & 2 ? maximum.y : minimum.y;
			double z = corner & 4 ? maximum.z : minimum.z;
			double radius = std::hypot(x, y);
			//r = rz(twist) * swing; yaw preserves this bound on horizontal swing error
			double error = radius * (1 - swing.cosLast) + std::fabs(z) * swing.sinLast;
			Range horizontalX = TrigRange(x, -y, yaw);
			Range horizontalY = TrigRange(y, x, yaw);
			Range verticalLow = TrigRange(z, -radius, swing);
			Range verticalHigh = TrigRange(z, radius, swing);
			low[0] = (std::min)(low[0], horizontalX.min - error);
			low[1] = (std::min)(low[1], horizontalY.min - error);
			low[2] = (std::min)(low[2], verticalLow.min);
			high[0] = (std::max)(high[0], horizontalX.max + error);
			high[1] = (std::max)(high[1], horizontalY.max + error);
			high[2] = (std::max)(high[2], verticalHigh.max);
		}
		float lower[3], upper[3];
		for (unsigned axis = 0; axis < 3; ++axis) {
			//outward conversion covers float rounding as well as analytic extrema
			lower[axis] = std::nextafter(float(low[axis] - 0.01), -std::numeric_limits<float>::infinity());
			upper[axis] = std::nextafter(float(high[axis] + 0.01), std::numeric_limits<float>::infinity());
			if (!std::isfinite(lower[axis]) || !std::isfinite(upper[axis])) return {};
		}
		return { {lower[0], lower[1], lower[2]}, {upper[0], upper[1], upper[2]}, true };
	}
}
