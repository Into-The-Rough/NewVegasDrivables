#include "../dynamics/LooseBody.h"

#include <cstdio>
#include <limits>

using namespace LooseBody;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	//nif masses: TumbleweedNV 2.5, the interceptor's hull taken as 1700 at the shipped 0.05 share
	float limit = Limit(1.0f / 1700.0f, 0.05f);
	Check(limit > 84.9f && limit < 85.1f, "limit is the share of the hull's havok mass");
	Check(Limit(0, 0.05f) == 0 && Limit(1.0f / 1700.0f, 0) == 0, "no hull mass or a zero share disables the rule");
	Check(Limit(std::numeric_limits<float>::quiet_NaN(), 0.05f) == 0, "a broken hull mass disables the rule");

	Check(Light(RealMass(kSphere, 1 / 2.5f, false, 0, 0), limit), "awake tumbleweed is light");
	Check(Light(RealMass(kBox, 1 / 15.0f, false, 0, 0), limit), "loose tyre is light");
	Check(!Light(RealMass(kBox, 1 / 400.0f, false, 0, 0), limit), "car wreck stays solid");
	Check(!Light(RealMass(kBox, 1 / 1700.0f, false, 0, 0), limit), "another car stays solid");
	Check(!Light(RealMass(kBox, 1 / 90.0f, false, 0, 0), limit), "a body just over the limit is solid");

	Check(Light(RealMass(kFixed, 0, true, kSphere, 1 / 2.5f), limit), "settled fixed tumbleweed reads its saved mass");
	Check(Light(RealMass(kKeyframed, 0, true, kBox, 1 / 2.5f), limit), "settled keyframed body reads its saved mass");
	Check(!Light(RealMass(kFixed, 0, false, 0, 0), limit), "fixed body without saved motion is immovable");
	Check(!Light(RealMass(kFixed, 0, true, kFixed, 0), limit), "a saved fixed motion carries no mass");
	Check(!Light(RealMass(kKeyframed, 0, true, kBox, 1 / 900.0f), limit), "parked heavy hull stays solid");
	Check(!Light(RealMass(7, 1 / 2.5f, false, 0, 0), limit), "character motion is never loose");
	Check(!Light(RealMass(kBox, -1.0f, false, 0, 0), limit), "negative inverse mass is rejected");

	Check(Settled(kFixed) && Settled(kKeyframed) && !Settled(kSphere) && !Settled(kDynamic), "settled motions");
	Check(!Eligible(8) && !Eligible(29) && !Eligible(30), "actor skeleton and capsule layers belong to pedestrians");
	Check(Eligible(4) && Eligible(10) && Eligible(1), "clutter, props and statics are judged by mass");

	if (failures) printf("%d FAILED\n", failures);
	return failures ? 1 : 0;
}
