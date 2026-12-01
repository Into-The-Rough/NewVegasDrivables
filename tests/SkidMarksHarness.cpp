#include "../dynamics/SkidMarks.h"
#include <cassert>
#include <cmath>
#include <cstdio>

int main()
{
	SkidMarks::Track track;
	SkidMarks::Segment segment;
	assert(SkidMarks::SelectMarkKind(false, false, false, 0) == SkidMarks::kNoMark);
	assert(SkidMarks::SelectMarkKind(true, true, false, 0) == SkidMarks::kNoMark);
	assert(SkidMarks::SelectMarkKind(true, false, true, 0) == SkidMarks::kChurn);
	assert(SkidMarks::SelectMarkKind(true, false, false, 1) == SkidMarks::kRubber);
	assert(SkidMarks::SelectMarkKind(true, false, false, 2) == SkidMarks::kRubber);
	assert(SkidMarks::SelectMarkKind(true, false, false, 0) == SkidMarks::kNoMark);

	assert(!SkidMarks::Advance(track, { 0, 0, 10 }, true,
		SkidMarks::kRubber, true, 30, 900, 0.5f, 0.016f, 0.4f, segment));
	assert(track.active);
	assert(track.kind == SkidMarks::kRubber);
	assert(!SkidMarks::Advance(track, { 0, 29, 10 }, true,
		SkidMarks::kRubber, true, 30, 900, 0.5f, 0.016f, 0.4f, segment));
	assert(!SkidMarks::Advance(track, { 0, 40, 10 }, true,
		SkidMarks::kRubber, false, 30, 900, 0.5f, 0.016f, 0.4f, segment));
	assert(SkidMarks::Advance(track, { 0, 40, 10 }, true,
		SkidMarks::kRubber, true, 30, 900, 0.5f, 0.016f, 0.4f, segment));
	assert(std::fabs(segment.length - 40.0f) < 0.001f);
	assert(std::fabs(SkidMarks::Rotation(segment) - 1.5707963f) < 0.001f);

	assert(SkidMarks::Advance(track, { 40, 40, 10 }, true,
		SkidMarks::kRubber, true, 30, 900, 0.5f, 0.016f, 0.4f, segment));
	assert(std::fabs(SkidMarks::Rotation(segment)) < 0.001f);

	segment.start = { 0, 0, 10 };
	segment.end = { 40, 40, 10 };
	assert(std::fabs(SkidMarks::Rotation(segment) - 0.7853982f) < 0.001f);
	segment.end = { -40, 40, 10 };
	assert(std::fabs(SkidMarks::Rotation(segment) - 2.3561945f) < 0.001f);
	assert(std::fabs(SkidMarks::RotationInFrame(0.0f, -40.0f)) < 0.001f);
	assert(std::fabs(SkidMarks::RotationInFrame(40.0f, 0.0f) - 1.5707963f) < 0.001f);
	assert(SkidMarks::SelectVariant(false, false, 0.8f, 0.02f, 0) == SkidMarks::kSharp);
	assert(SkidMarks::SelectVariant(false, false, 0.8f, 0.02f, 1) == SkidMarks::kBroken);
	assert(SkidMarks::SelectVariant(false, false, 0.1f, 0.3f, 0) == SkidMarks::kSmear);
	assert(SkidMarks::SelectVariant(true, false, 0.1f, 0.3f, 0) == SkidMarks::kLight);
	assert(SkidMarks::SelectVariant(true, true, 0.1f, 0.3f, 0) == SkidMarks::kSmear);
	assert(!SkidMarks::Advance(track, { 40, 40, 10 }, false,
		SkidMarks::kRubber, true, 30, 900, 0.5f, 0.016f, 0.4f, segment));
	assert(!track.active);

	assert(!SkidMarks::Advance(track, { 0, 0, 0 }, true,
		SkidMarks::kRubber, true, 30, 900, 0.5f, 0.016f, 0.4f, segment));
	assert(!SkidMarks::Advance(track, { 0, 901, 0 }, true,
		SkidMarks::kRubber, true, 30, 900, 0.5f, 0.016f, 0.4f, segment));
	assert(track.last.y == 901);
	assert(!SkidMarks::Advance(track, { 0, 940, 0 }, true,
		SkidMarks::kChurn, true, 30, 900, 0.5f, 0.016f, 0.4f, segment));
	assert(track.kind == SkidMarks::kChurn);
	assert(SkidMarks::Intensity(0, 1000, 6) == 0);
	assert(SkidMarks::Intensity(3000, 1000, 6) == 0.5f);
	assert(SkidMarks::Intensity(90000, 1000, 6) == 1.0f);
	assert(SkidMarks::Intensity(3000, 0, 6) == 0);
	assert(std::fabs(SkidMarks::Shade(0.55f, 0.10f, 1.0f) - 0.10f) < 0.001f);
	assert(std::fabs(SkidMarks::Shade(0.55f, 0.10f, 0.0f) - 0.55f) < 0.001f);

	track = SkidMarks::Track();
	assert(!SkidMarks::Advance(track, { 0, 0, 0 }, true,
		SkidMarks::kRubber, true, 30, 900, 1.0f, 0.1f, 0.4f, segment));
	for (int i = 0; i < 3; i++)
		assert(!SkidMarks::Advance(track, { 1, 0, 0 }, true,
			SkidMarks::kRubber, true, 30, 900, 1.0f, 0.1f, 0.4f, segment));
	assert(SkidMarks::Advance(track, { 1, 0, 0 }, true,
		SkidMarks::kRubber, true, 30, 900, 1.0f, 0.1f, 0.4f, segment));
	assert(segment.stamp);
	assert(segment.length == 0);
	assert(segment.intensity == 1.0f);
	assert(track.laid == 0);
	assert(track.last.x == 0);
	assert(!SkidMarks::Advance(track, { 1, 0, 0 }, true,
		SkidMarks::kRubber, true, 30, 900, 0.2f, 0.1f, 0.4f, segment));
	assert(SkidMarks::Advance(track, { 40, 0, 0 }, true,
		SkidMarks::kRubber, true, 30, 900, 0.9f, 0.1f, 0.4f, segment));
	assert(!segment.stamp);
	assert(segment.intensity == 1.0f);
	assert(std::fabs(track.peak - 0.9f) < 0.001f);
	assert(!SkidMarks::Advance(track, { 41, 0, 0 }, true,
		SkidMarks::kRubber, true, 30, 900, 1.0f, 10.0f, 0.0f, segment));
	std::puts("skid mark state passed");
}
