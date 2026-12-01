#include "../dynamics/RiderAlignment.h"
#include <cmath>
#include <cstdio>
#include <limits>
#include <initializer_list>

struct Item { void* interpolator; float normalizedWeight; };
struct Blend {
	Item* interpArray;
	unsigned arraySize, interpCount;
	void* singleInterp;
};
struct Block { void* interpolator; Blend* blendInterpolator; unsigned blendIdx; };
struct Vec { float x, y, z; };
static int failures;
static void Check(bool ok, const char* text)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", text);
	if (!ok) ++failures;
}
static bool Near(float a, float b) { return std::fabs(a - b) < 0.02f; }

int main()
{
	int clip, other;
	Item items[] = { { &clip, 0 }, { &other, 1 } };
	Blend blend = { items, 2, 2, nullptr };
	Block block = { &clip, &blend, 0 };
	Check(RiderAlignment::Contribution(block) == 0, "zero normalized influence leaves the standing alignment alone");
	items[0].normalizedWeight = 0.2f;
	Check(Near(RiderAlignment::Contribution(block), 0.2f), "ease-in uses the engine's normalized influence");
	items[0].normalizedWeight = 1;
	Check(RiderAlignment::Contribution(block) == 1, "full influence preserves the calibrated anchor");
	blend.interpCount = 1;
	blend.singleInterp = &clip;
	items[0].normalizedWeight = 0;
	Check(RiderAlignment::Contribution(block) == 1, "single-interpolator engine path ignores stale normalized weight");
	blend.interpCount = 2;
	blend.singleInterp = nullptr;
	items[0].interpolator = &other;
	Check(RiderAlignment::Contribution(block) == 0, "a recycled blend slot cannot own the alignment");
	items[0].interpolator = &clip;
	block.blendIdx = 255;
	Check(RiderAlignment::Contribution(block) == 0, "detached sequence index is rejected");
	block.blendIdx = 0;
	items[0].normalizedWeight = std::numeric_limits<float>::quiet_NaN();
	Check(RiderAlignment::Contribution(block) == 0, "invalid weight cannot poison the scene transform");
	items[0].normalizedWeight = -0.1f;
	Check(RiderAlignment::Contribution(block) == 0, "negative weight does not extrapolate");
	items[0].normalizedWeight = 1.1f;
	Check(RiderAlignment::Contribution(block) == 1, "weight above one does not overshoot");
	block.blendInterpolator = nullptr;
	Check(RiderAlignment::Contribution(block) == 0, "absent blend is inactive");
	block.blendInterpolator = &blend;

	const Vec anchor = { 57049.05f, 154392.59f, 4344.07f };
	const Vec elevated = { 57079.93f, 154377.91f, 4705.95f };
	const Vec standing = { 57002.89f, 154443.08f, 4345.95f };
	Vec oldDelta = RiderAlignment::WeightedDelta(anchor, elevated, 1);
	Vec newDelta = RiderAlignment::WeightedDelta(anchor, standing, 1);
	Check(Near(elevated.x + oldDelta.x, standing.x + newDelta.x)
		&& Near(elevated.y + oldDelta.y, standing.y + newDelta.y)
		&& Near(elevated.z + oldDelta.z, standing.z + newDelta.z),
		"capsule relocation rebases the pivot without moving its world anchor");
	float last = 0;
	bool entryContinuous = true;
	for (float w : { 0.0f, 0.01f, 0.1f, 0.3f, 0.6f, 0.9f, 1.0f }) {
		items[0].normalizedWeight = w;
		Vec delta = RiderAlignment::WeightedDelta(anchor, standing, RiderAlignment::Contribution(block));
		entryContinuous &= Near(delta.x, (anchor.x - standing.x) * w) && delta.x >= last;
		last = delta.x;
	}
	Check(entryContinuous, "entry applies every blend sample instead of switching alignment on at Animating");
	bool exitContinuous = true;
	unsigned frame = 0;
	for (float w : { 1.0f, 0.99f, 0.96f, 0.91f, 0.8f, 0.6f, 0.4f, 0.1f, 0.0f }) {
		items[0].normalizedWeight = w;
		float contribution = RiderAlignment::Contribution(block);
		Vec delta = RiderAlignment::WeightedDelta(anchor, standing, contribution);
		exitContinuous &= delta.x <= last && Near(delta.x, (anchor.x - standing.x) * w);
		if (++frame == 4) Check(contribution > 0.9f && delta.x != 0,
			"the fourth exit frame retains alignment while the retired clip contributes");
		last = delta.x;
	}
	Check(exitContinuous && last == 0, "exit reaches identity at zero influence with no three-frame release");

	const Vec rest = { 0, 0, 0 };
	const Vec full = { -21.39f, 68.68f, 32.27f };
	//22:01 capture, df945..959. the idle slot was already empty at df945
	const Vec sampled[] = {
		{ -21.29f, 68.34f, 32.11f }, { -20.87f, 67.01f, 31.49f },
		{ -20.35f, 65.32f, 30.69f }, { -19.52f, 62.65f, 29.44f },
		{ -18.38f, 59.01f, 27.72f }, { -16.91f, 54.29f, 25.51f },
		{ -15.14f, 48.59f, 22.83f }, { -13.21f, 42.41f, 19.93f },
		{ -11.02f, 35.37f, 16.62f }, { -9.03f, 28.98f, 13.62f },
		{ -6.88f, 22.09f, 10.38f }, { -4.96f, 15.91f, 7.48f },
		{ -3.01f, 9.68f, 4.55f }, { -1.34f, 4.30f, 2.02f }, { 0, 0, 0 }
	};
	float poseWeight = RiderAlignment::PoseWeight(full, rest, full, 0);
	Check(poseWeight == 1, "exit anchor begins at full weight before capsule relocation");
	block.blendInterpolator = nullptr;
	Check(RiderAlignment::Contribution(block) == 0
		&& RiderAlignment::PoseWeight(sampled[0], rest, full, poseWeight) > 0.99f,
		"missing sequence cannot drop the alignment of the still-displaced sampled pose");
	bool capturedFade = true;
	float largestStep = 0;
	for (unsigned i = 0; i < sizeof sampled / sizeof sampled[0]; ++i) {
		float w = RiderAlignment::PoseWeight(sampled[i], rest, full, poseWeight);
		capturedFade &= w <= poseWeight && (i == 14 ? w == 0 : w > 0);
		Vec before = RiderAlignment::WeightedDelta(anchor, standing, poseWeight);
		Vec after = RiderAlignment::WeightedDelta(anchor, standing, w);
		float step = std::hypot(after.x - before.x, after.y - before.y);
		if (step > largestStep) largestStep = step;
		if (i == 0) Check(step < 0.5f, "captured handoff keeps the anchor instead of making the 66-unit jump");
		poseWeight = w;
	}
	Check(capturedFade && largestStep < 8,
		"captured fourteen-frame remainder fades continuously and releases only at the neutral sample");
	Check(RiderAlignment::PoseWeight(full, rest, full, 0.5f) == 1,
		"a pose reasserted before completion regains its matching compensation");
	Vec bad = full;
	bad.x = std::numeric_limits<float>::quiet_NaN();
	Check(RiderAlignment::PoseWeight(bad, rest, full, 0.75f) == 0.75f,
		"unreadable sampled displacement keeps the last alignment instead of reporting zero");
	bad.x = std::numeric_limits<float>::infinity();
	Check(RiderAlignment::PoseWeight(full, rest, bad, 0.75f) == 0.75f,
		"invalid baseline cannot poison the pivot");
	Check(RiderAlignment::PoseWeight(rest, rest, rest, 1) == 0,
		"a neutral clip with no displacement needs no residual compensation");
	const Vec shiftedRest = { 8, -3, 12 };
	const Vec shiftedFull = { 8 + full.x * 2, -3 + full.y * 2, 12 + full.z * 2 };
	const Vec shiftedHalf = { 8 + full.x, -3 + full.y, 12 + full.z };
	Check(Near(RiderAlignment::PoseWeight(shiftedHalf, shiftedRest, shiftedFull, 0), 0.5f),
		"pose measurement uses the captured baseline and is independent of rig scale");
	const Vec overshoot = { full.x * 2, full.y * 2, full.z * 2 };
	const Vec opposite = { -full.x, -full.y, -full.z };
	Check(RiderAlignment::PoseWeight(overshoot, rest, full, 0) == 1
		&& RiderAlignment::PoseWeight(opposite, rest, full, 1) == 0,
		"pose measurement is bounded to the handoff endpoints");
	return failures ? 1 : 0;
}
