#include <cassert>
#include <cmath>
#include <cstdio>
#include "drivables/ScrapyardCrusherPolicy.h"

using namespace Drivables::ScrapyardCrusherPolicy;

static bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }

int main()
{
	Quote corvega = Price(1500);
	assert(corvega.caps == 75 && corvega.scrap == 5);
	Quote bike = Price(120);
	assert(bike.caps == 6 && bike.scrap == 1);
	assert(Price(90000).scrap == kMaxScrap);
	assert(Price(0).caps == 0 && Price(0).scrap == 0 && Price(NAN).caps == 0);

	//a car lined up along the bed and a long one hanging off the open end both count as on it
	float x[4] = {-100, 100, 100, -100}, y[4] = {-260, -260, 260, 260};
	assert(OnBed(x, y));
	float end[4] = {-560, -560, 20, 20};
	assert(OnBed(x, end));
	float away[4] = {400, 600, 600, 400};
	assert(!OnBed(away, y));

	//a car across the bed pokes out of its side, one inside it is left alone
	float across[4] = {-157, 293, 293, -149}, lane[4] = {-286, -267, -91, -111};
	assert(OnBed(across, lane) && Protrudes(across, lane) && !Protrudes(x, y));
	assert(Near(Seated(68, 88, kBedHalfWidth), 68) && Near(Seated(150, 88, kBedHalfWidth), 112));
	assert(Near(Seated(-189, 221, kBedHalfLength), -79) && Near(Seated(40, 400, kBedHalfLength), 0));

	assert(Near(CrushedScale(kCrushedLength), 1));
	assert(Near(CrushedScale(100), kMinCrushedScale) && Near(CrushedScale(5000), kMaxCrushedScale));

	//the head starts at rest, ends on the crushed car and keeps the car's roof until it touches it
	assert(Near(Lowered(0, 100), kHeadRest) && Near(Lowered(kLowerSeconds, 100), 100) && Near(Lowered(99, 100), 100));
	assert(Near(Raised(0, 100), 100) && Near(Raised(kRaiseSeconds, 100), kHeadRest));
	assert(Near(Squash(300, 150, 100), 1) && Near(Squash(120, 150, 100), 0.8f) && Near(Squash(10, 150, 100), 100.0f / 150));
	assert(Near(Squash(50, 0, 100), 1));
	assert(Near(Strain(300, 150, 100), kFreeStrain) && Near(Strain(100, 150, 100), 1) && Near(Strain(50, 0, 100), kFreeStrain));
	assert(Strain(125, 150, 100) > kFreeStrain && Strain(125, 150, 100) < 1);
	std::puts("ScrapyardCrusherPolicyHarness passed");
	return 0;
}
