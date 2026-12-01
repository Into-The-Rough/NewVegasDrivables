#pragma once
#include <cmath>

namespace HeadingStrip
{
	//strip geometry in tile units, mirrors mod/menus/prefabs/Drivables/DrivablesHeadingStrip.xml
	constexpr float kWidth = 320.0f;
	constexpr float kSpanDegrees = 120.0f;
	constexpr float kTickDegrees = 15.0f;
	constexpr float kLabelDegrees = 45.0f;
	constexpr float kFadeDegrees = 15.0f;
	constexpr float kQuantum = 0.25f;
	constexpr int kTicksAround = (int)(360.0f / kTickDegrees);
	constexpr int kTicksPerLabel = (int)(kLabelDegrees / kTickDegrees);
	constexpr unsigned kTicks = (unsigned)(kSpanDegrees / kTickDegrees) + 1;
	constexpr unsigned kLabels = (unsigned)(kSpanDegrees / kLabelDegrees) + 1;
	constexpr float kPi = 3.14159265358979323846f;

	struct Mark
	{
		float x = 0, alpha = 0;
		bool major = false;
		unsigned label = 0;
	};

	struct View
	{
		Mark tick[kTicks];
		Mark label[kLabels];
	};

	inline const char* LabelText(unsigned index)
	{
		static const char* const kNames[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
		return kNames[index % 8];
	}

	//clockwise radians from north to compass degrees in [0, 360), snapped to the redraw quantum
	inline float Degrees(float clockwiseRadians)
	{
		if (!std::isfinite(clockwiseRadians)) return NAN;
		float degrees = std::fmod(clockwiseRadians * 180.0f / kPi, 360.0f);
		if (degrees < 0) degrees += 360.0f;
		degrees = std::round(degrees / kQuantum) * kQuantum;
		return degrees >= 360.0f ? degrees - 360.0f : degrees;
	}

	inline float EdgeAlpha(float offset)
	{
		float a = (kSpanDegrees * 0.5f - std::fabs(offset)) / kFadeDegrees;
		return a <= 0 ? 0 : a >= 1 ? 1 : a;
	}

	//marks right of centre lie clockwise of the heading
	inline View Layout(float degrees)
	{
		View view;
		if (!std::isfinite(degrees)) return view;
		float half = kSpanDegrees * 0.5f, scale = kWidth / kSpanDegrees;
		int step = (int)std::ceil((degrees - half) / kTickDegrees);
		unsigned ticks = 0, labels = 0;
		for (; ticks < kTicks; step++) {
			float offset = step * kTickDegrees - degrees;
			if (offset > half) break;
			int around = ((step % kTicksAround) + kTicksAround) % kTicksAround;
			Mark mark;
			mark.x = kWidth * 0.5f + offset * scale;
			mark.alpha = EdgeAlpha(offset);
			mark.major = around % kTicksPerLabel == 0;
			mark.label = (unsigned)(around / kTicksPerLabel);
			view.tick[ticks++] = mark;
			if (mark.major && labels < kLabels) view.label[labels++] = mark;
		}
		return view;
	}
}
