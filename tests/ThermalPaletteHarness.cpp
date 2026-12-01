#include <algorithm>
#include <cmath>
#include <cstdio>

using std::min;
using std::max;
#include "../mod/shaders/NewVegasDrivables/ThermalPalette.hlsl"

static int failures = 0;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	bool muted = true, distinct = true, finite = true, darkGlow = true, whiteHot = true;
	for (int i = 0; i <= 1000; i++) {
		float scene = i / 1000.0f;
		float cold = ThermalLevel(scene, 0, 0, true);
		muted &= cold >= 0.339f && cold <= 0.581f;
		distinct &= ThermalLevel(scene, 1, 0, true) < cold - 0.3f;
		whiteHot &= ThermalLevel(scene, 1, 0, false) >= 0.999f;
		for (int j = 0; j <= 100; j++) {
			float heat = j / 100.0f;
			float pixel = ThermalLevel(scene, heat, heat, true);
			finite &= std::isfinite(pixel) && pixel >= 0 && pixel <= 0.581f;
			darkGlow &= ThermalLevel(scene, 0, heat, true) <= cold;
		}
	}
	Check(muted, "unheated ground remains muted across the whole scene brightness range");
	Check(distinct, "black heat silhouettes remain darker than every background level");
	Check(finite, "partial heat coverage stays finite and cannot whiten terrain");
	Check(darkGlow, "black-hot halo darkens surroundings instead of brightening them");
	Check(whiteHot, "white-hot bodies keep their white endpoint");
	Check(ThermalLevel(0.2f, 0, 0, false) == 0.2f,
		"white-hot unheated scene retains its existing sensor response");
	Check(ThermalLevel(0, 0, 0, true) + 0.035f < 0.62f,
		"maximum tube grain still cannot turn a black-hot shadow white");
	Check(std::fabs(ThermalLevel(0, 1, 0, true) - ThermalLevel(1, 1, 0, true)) < 0.00001f,
		"target heat does not depend on terrain or lighting brightness");
	return failures ? 1 : 0;
}
